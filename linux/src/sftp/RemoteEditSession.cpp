#include "sftp/RemoteEditSession.hpp"

#include "support/Paths.hpp"
#include "support/Sha256.hpp"

#include <cstdint>
#include <span>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QProcess>
#include <QStringList>

namespace termix {

namespace {

/// Découpe une commande d'éditeur en programme et arguments. `$VISUAL` peut valoir « code -w ».
QStringList split(const QString& command) {
    return command.split(' ', Qt::SkipEmptyParts);
}

}  // namespace

RemoteEditSession::RemoteEditSession(
    SFTPService::Entry entry, QString localPath, SFTPService* service, QObject* parent
)
    : QObject(parent), entry_(std::move(entry)), localPath_(std::move(localPath)), service_(service) {
    remote_ = Signature{entry_.size, entry_.modified};
    local_ = signatureOf(localPath_);
    watch();
}

QString RemoteEditSession::cacheDirectory(const Uuid& hostID, const std::string& remotePath) {
    // Un condensé du chemin plutôt que le chemin lui-même : il peut être long, contenir des
    // séparateurs, et n'a pas besoin d'être relu.
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(remotePath.data());
    const auto digest = sha256Hex({bytes, remotePath.size()}).substr(0, 16);
    const auto path = Paths::cacheDirectory() / "remote-edit" / hostID.string() / digest;
    return QString::fromStdString(path.string());
}

void RemoteEditSession::open(
    const SFTPService::Entry& entry,
    SFTPService* service,
    const Uuid& hostID,
    std::function<void(Result<RemoteEditSession*, SFTPService::ServiceError>)> completion,
    QObject* parent
) {
    const auto directory = cacheDirectory(hostID, entry.path);
    if (!QDir().mkpath(directory)) {
        completion(fail(SFTPService::ServiceError::operation(
            "dossier de travail impossible à créer : " + directory.toStdString()
        )));
        return;
    }
    const QString localPath = directory + "/" + QString::fromStdString(entry.name);

    service->read(entry.path, [entry, localPath, service, completion, parent](auto content) {
        if (!content.ok()) return completion(fail(content.error()));

        QFile file(localPath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return completion(fail(SFTPService::ServiceError::operation(
                "copie locale impossible à écrire : " + localPath.toStdString()
            )));
        }
        file.write(content.value());
        file.close();

        completion(new RemoteEditSession(entry, localPath, service, parent));
    });
}

bool RemoteEditSession::openInEditor(const QString& localPath) {
    for (const auto* variable : {"VISUAL", "EDITOR"}) {
        const QString command = qEnvironmentVariable(variable);
        if (command.isEmpty()) continue;
        QStringList parts = split(command);
        const QString program = parts.takeFirst();
        parts << localPath;
        if (QProcess::startDetached(program, parts)) return true;
    }
    return QProcess::startDetached("xdg-open", {localPath});
}

void RemoteEditSession::setState(State state, std::string reason) {
    state_ = state;
    error_ = std::move(reason);
    if (state == State::Saved) savedAt_ = QDateTime::currentDateTime();
    emit stateChanged();
}

std::optional<RemoteEditSession::Signature> RemoteEditSession::signatureOf(const QString& path) {
    const QFileInfo info(path);
    if (!info.exists()) return std::nullopt;
    return Signature{
        static_cast<std::uint64_t>(info.size()),
        static_cast<std::uint32_t>(info.lastModified().toSecsSinceEpoch())
    };
}

void RemoteEditSession::watch() {
    if (!watcher_) {
        watcher_ = new QFileSystemWatcher(this);
        connect(watcher_, &QFileSystemWatcher::fileChanged, this, &RemoteEditSession::localFileChanged);
    }
    if (!watcher_->files().isEmpty()) watcher_->removePaths(watcher_->files());
    watcher_->addPath(localPath_);
}

void RemoteEditSession::localFileChanged() {
    // Réarmement systématique : un enregistrement par renommage a fait disparaître le chemin surveillé.
    watch();

    if (state_ == State::Uploading) return;

    const auto current = signatureOf(localPath_);
    // Une sauvegarde sans changement — et il y en a, un éditeur peut toucher les dates seules — ne
    // mérite pas un aller-retour réseau.
    if (current == local_) return;
    local_ = current;

    save();
}

void RemoteEditSession::save() {
    if (!service_) return setState(State::Failed, "session SFTP fermée");
    setState(State::Uploading);

    service_->attributes(entry_.path, [this](auto found) {
        if (!found.ok()) return setState(State::Failed, found.error().message());

        const Signature remote{found.value().size, found.value().modified};
        if (!(remote == remote_)) {
            setState(State::Conflict);
            return;
        }
        push();
    });
}

void RemoteEditSession::overwrite() {
    setState(State::Uploading);
    push();
}

void RemoteEditSession::push() {
    if (!service_) return setState(State::Failed, "session SFTP fermée");

    QFile file(localPath_);
    if (!file.open(QIODevice::ReadOnly)) {
        return setState(State::Failed, "copie locale illisible : " + localPath_.toStdString());
    }
    const QByteArray content = file.readAll();
    file.close();

    service_->write(content, entry_.path, [this](auto written) {
        if (!written.ok()) return setState(State::Failed, written.error().message());

        // Relire les attributs après écriture, et non les déduire : c'est le serveur qui fixe la
        // date, et c'est elle qui servira à détecter le prochain conflit.
        service_->attributes(entry_.path, [this](auto found) {
            if (found.ok()) remote_ = Signature{found.value().size, found.value().modified};
            local_ = signatureOf(localPath_);
            setState(State::Saved);
        });
    });
}

void RemoteEditSession::reload() {
    if (!service_) return setState(State::Failed, "session SFTP fermée");

    service_->read(entry_.path, [this](auto content) {
        if (!content.ok()) return setState(State::Failed, content.error().message());

        QFile file(localPath_);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return setState(State::Failed, "copie locale impossible à écrire");
        }
        file.write(content.value());
        file.close();

        service_->attributes(entry_.path, [this](auto found) {
            if (found.ok()) remote_ = Signature{found.value().size, found.value().modified};
            local_ = signatureOf(localPath_);
            setState(State::Editing);
            watch();
        });
    });
}

void RemoteEditSession::saveAsCopy() {
    if (!service_) return setState(State::Failed, "session SFTP fermée");
    // `Uploading` comme les deux autres issues : la version macOS reste en « conflit » pendant
    // l'envoi, ce qui ment sur un gros fichier.
    setState(State::Uploading);

    QFile file(localPath_);
    if (!file.open(QIODevice::ReadOnly)) {
        return setState(State::Failed, "copie locale illisible");
    }
    const QByteArray content = file.readAll();
    file.close();

    const auto copy =
        entry_.path + ".termix-" + std::to_string(QDateTime::currentSecsSinceEpoch());
    service_->write(content, copy, [this](auto written) {
        if (!written.ok()) return setState(State::Failed, written.error().message());
        setState(State::Saved);
    });
}

void RemoteEditSession::stop() {
    if (!watcher_) return;
    if (!watcher_->files().isEmpty()) watcher_->removePaths(watcher_->files());
    watcher_->deleteLater();
    watcher_ = nullptr;
}

}  // namespace termix
