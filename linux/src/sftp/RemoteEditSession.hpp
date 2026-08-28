#pragma once

#include "sftp/SFTPService.hpp"
#include "support/Uuid.hpp"

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QString>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

class QFileSystemWatcher;

namespace termix {

/// Édition d'un fichier distant dans l'éditeur de l'utilisateur : copie locale, surveillance,
/// ré-envoi.
///
/// La surveillance se réarme après chaque événement, et ce n'est pas une précaution gratuite : un
/// éditeur qui enregistre « proprement » (vim avec `backupcopy=no`, VS Code) n'écrit pas dans le
/// fichier, il écrit à côté et renomme par-dessus. `QFileSystemWatcher` cesse alors de suivre le
/// chemin, exactement comme la source vnode de macOS pointait un inœud effacé.
class RemoteEditSession : public QObject {
    Q_OBJECT

public:
    enum class State {
        Editing,
        Uploading,
        /// Le fichier a changé côté serveur depuis qu'on l'a pris : à l'utilisateur de trancher.
        Conflict,
        Saved,
        Failed,
    };

    RemoteEditSession(
        SFTPService::Entry entry, QString localPath, SFTPService* service, QObject* parent = nullptr
    );

    /// Prépare la copie locale. N'ouvre pas l'éditeur : c'est à l'appelant de décider quand.
    static void open(
        const SFTPService::Entry& entry,
        SFTPService* service,
        const Uuid& hostID,
        std::function<void(Result<RemoteEditSession*, SFTPService::ServiceError>)> completion,
        QObject* parent = nullptr
    );

    /// `$VISUAL`, puis `$EDITOR`, puis `xdg-open`. Rend faux si rien n'a pu être lancé.
    static bool openInEditor(const QString& localPath);

    /// Un dossier par fichier distant : deux `config.yml` de deux serveurs ne doivent pas se
    /// recouvrir, et le nom d'origine doit rester intact pour que l'éditeur colore la syntaxe.
    [[nodiscard]] static QString cacheDirectory(const Uuid& hostID, const std::string& remotePath);

    [[nodiscard]] State state() const { return state_; }
    [[nodiscard]] const std::string& error() const { return error_; }
    [[nodiscard]] const SFTPService::Entry& entry() const { return entry_; }
    [[nodiscard]] const QString& localPath() const { return localPath_; }
    [[nodiscard]] std::optional<QDateTime> savedAt() const { return savedAt_; }

    /// Renvoie le fichier, sauf si le serveur a bougé depuis qu'on l'a pris.
    void save();
    /// Écrase la version du serveur, conflit ou pas.
    void overwrite();
    /// Abandonne la copie locale et reprend celle du serveur.
    void reload();
    /// Dépose la version locale à côté de celle du serveur, sans rien écraser.
    void saveAsCopy();

    void stop();

signals:
    void stateChanged();

private:
    struct Signature {
        std::uint64_t size = 0;
        std::optional<std::uint32_t> modified;

        friend bool operator==(const Signature&, const Signature&) = default;
    };

    void watch();
    void localFileChanged();
    void push();
    void setState(State state, std::string reason = {});
    [[nodiscard]] static std::optional<Signature> signatureOf(const QString& path);

    SFTPService::Entry entry_;
    QString localPath_;
    QPointer<SFTPService> service_;
    QFileSystemWatcher* watcher_ = nullptr;

    State state_ = State::Editing;
    std::string error_;
    std::optional<QDateTime> savedAt_;

    /// Ce que le serveur annonçait au téléchargement. Toute différence avant écriture est un
    /// conflit : quelqu'un d'autre a écrit entre-temps.
    Signature remote_;
    std::optional<Signature> local_;
};

}  // namespace termix
