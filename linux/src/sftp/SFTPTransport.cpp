#include "sftp/SFTPTransport.hpp"

#include "ssh/SSHCommandBuilder.hpp"

#include <QProcess>
#include <QString>
#include <QStringList>

namespace termix {

using Error = SFTPTransport::TransportError;

Error Error::unavailable() { return Error{Kind::Unavailable, {}}; }
Error Error::launchFailed(std::string reason) { return Error{Kind::LaunchFailed, std::move(reason)}; }
Error Error::closed() { return Error{Kind::Closed, {}}; }
Error Error::protocolError(std::string reason) { return Error{Kind::ProtocolError, std::move(reason)}; }

Error Error::fromStatus(SFTPWire::StatusCode code, std::string message) {
    return Error{Kind::Status, std::move(message), code};
}

std::string Error::message() const {
    switch (kind) {
        case Kind::Unavailable:
            return "aucune session ouverte vers cet hôte : le SFTP passe par la connexion du terminal";
        case Kind::LaunchFailed:
            return "ssh n'a pas pu être lancé : " + reason;
        case Kind::Closed:
            return "la connexion SFTP s'est fermée";
        case Kind::ProtocolError:
            return "réponse SFTP inattendue : " + reason;
        case Kind::Status:
            return reason.empty() ? SFTPWire::explanation(status) : reason;
    }
    return {};
}

SFTPTransport::SFTPTransport(ControlEndpoint endpoint, QObject* parent)
    : QObject(parent), executable_(SSHCommandBuilder::executable),
      arguments_(endpoint.subsystemArguments("sftp")) {}

SFTPTransport::SFTPTransport(std::string executable, std::vector<std::string> arguments, QObject* parent)
    : QObject(parent), executable_(std::move(executable)), arguments_(std::move(arguments)) {}

SFTPTransport::~SFTPTransport() { shutdown(); }

void SFTPTransport::open(Reply<void> completion) {
    if (isOpen_) {
        completion(Result<void, TransportError>::success());
        return;
    }

    process_ = new QProcess(this);
    process_->setProcessChannelMode(QProcess::ForwardedErrorChannel);

    connect(process_, &QProcess::readyReadStandardOutput, this, &SFTPTransport::ingest);
    connect(process_, &QProcess::finished, this, [this] {
        isOpen_ = false;
        failAll(TransportError::closed());
    });

    QStringList arguments;
    for (const auto& argument : arguments_) arguments << QString::fromStdString(argument);
    process_->start(QString::fromStdString(executable_), arguments);

    if (!process_->waitForStarted(5000)) {
        const auto reason = process_->errorString().toStdString();
        shutdown();
        completion(fail(TransportError::launchFailed(reason)));
        return;
    }

    isOpen_ = true;
    // `0` est le seul identifiant réservé : la réponse `VERSION` n'en porte pas.
    send(SFTPWire::initialize(), 0, [this, completion = std::move(completion)](auto result) {
        if (!result.ok()) {
            shutdown();
            completion(fail(result.error()));
            return;
        }
        const auto* version = std::get_if<SFTPWire::Response::Version>(&result.value());
        if (!version) {
            shutdown();
            completion(fail(TransportError::protocolError("le serveur n'a pas annoncé sa version")));
            return;
        }
        if (version->version < 3) {
            shutdown();
            completion(fail(TransportError::protocolError(
                "version SFTP " + std::to_string(version->version) + ", non prise en charge"
            )));
            return;
        }
        completion(Result<void, TransportError>::success());
    });
}

void SFTPTransport::shutdown() {
    isOpen_ = false;
    if (process_) {
        process_->disconnect(this);
        process_->closeWriteChannel();
        process_->terminate();
        if (!process_->waitForFinished(1000)) process_->kill();
        process_->deleteLater();
        process_ = nullptr;
    }
    buffer_.clear();
    failAll(TransportError::closed());
}

void SFTPTransport::send(const std::vector<std::uint8_t>& packet, std::uint32_t id, ResponseReply reply) {
    if (!isOpen_ || !process_) {
        reply(fail(TransportError::unavailable()));
        return;
    }
    pending_[id] = std::move(reply);
    process_->write(reinterpret_cast<const char*>(packet.data()), static_cast<qint64>(packet.size()));
}

void SFTPTransport::request(
    const std::function<std::vector<std::uint8_t>(std::uint32_t)>& make, ResponseReply reply
) {
    // Zéro est réservé à l'initialisation.
    if (++nextID_ == 0) nextID_ = 1;
    const std::uint32_t id = nextID_;

    send(make(id), id, [reply = std::move(reply)](auto result) {
        if (result.ok()) {
            if (const auto* status = std::get_if<SFTPWire::Response::Status>(&result.value())) {
                if (!SFTPWire::isSuccess(status->code) && status->code != SFTPWire::StatusCode::EndOfFile) {
                    reply(fail(TransportError::fromStatus(status->code, status->message)));
                    return;
                }
            }
        }
        reply(std::move(result));
    });
}

void SFTPTransport::ingest() {
    const QByteArray chunk = process_->readAllStandardOutput();
    buffer_.insert(
        buffer_.end(), reinterpret_cast<const std::uint8_t*>(chunk.constData()),
        reinterpret_cast<const std::uint8_t*>(chunk.constData()) + chunk.size()
    );

    while (true) {
        auto packet = SFTPWire::packet(buffer_);
        if (!packet.ok()) {
            // Le flux est désynchronisé : rien ne peut plus en être tiré de fiable.
            const auto reason = packet.error().message();
            failAll(TransportError::protocolError(reason));
            shutdown();
            return;
        }
        if (!packet.value()) return;

        auto response = SFTPWire::response(*packet.value());
        if (!response.ok()) {
            const auto reason = response.error().message();
            failAll(TransportError::protocolError(reason));
            shutdown();
            return;
        }
        deliver(response.value());
    }
}

void SFTPTransport::deliver(const SFTPWire::Response::Any& response) {
    const std::uint32_t id = std::visit(
        [](const auto& value) -> std::uint32_t {
            if constexpr (requires { value.id; }) {
                return value.id;
            } else {
                return 0;  // `VERSION`, la seule réponse sans identifiant.
            }
        },
        response
    );

    const auto it = pending_.find(id);
    if (it == pending_.end()) return;
    auto reply = std::move(it->second);
    pending_.erase(it);
    reply(response);
}

// MARK: - Opérations

void SFTPTransport::realPath(const std::string& path, Reply<std::string> completion) {
    request(
        [&path](std::uint32_t id) { return SFTPWire::path(SFTPWire::Kind::Realpath, id, path); },
        [path, completion = std::move(completion)](auto result) {
            if (!result.ok()) return completion(fail(result.error()));
            const auto* names = std::get_if<SFTPWire::Response::Names>(&result.value());
            if (!names || names->entries.empty()) {
                return completion(fail(TransportError::protocolError("chemin introuvable : " + path)));
            }
            completion(names->entries.front().filename);
        }
    );
}

void SFTPTransport::attributes(const std::string& path, Reply<SFTPWire::Attributes> completion) {
    request(
        [&path](std::uint32_t id) { return SFTPWire::path(SFTPWire::Kind::Stat, id, path); },
        [path, completion = std::move(completion)](auto result) {
            if (!result.ok()) return completion(fail(result.error()));
            const auto* attrs = std::get_if<SFTPWire::Response::Attrs>(&result.value());
            if (!attrs) return completion(fail(TransportError::protocolError("attributs attendus : " + path)));
            completion(attrs->attributes);
        }
    );
}

void SFTPTransport::listDirectory(const std::string& path, Reply<std::vector<SFTPWire::Name>> completion) {
    request(
        [&path](std::uint32_t id) { return SFTPWire::path(SFTPWire::Kind::Opendir, id, path); },
        [this, path, completion = std::move(completion)](auto opened) {
            if (!opened.ok()) return completion(fail(opened.error()));
            const auto* directory = std::get_if<SFTPWire::Response::Handle>(&opened.value());
            if (!directory) {
                return completion(fail(TransportError::protocolError("dossier illisible : " + path)));
            }

            const Handle handle = directory->handle;
            auto entries = std::make_shared<std::vector<SFTPWire::Name>>();

            // Le serveur rend le contenu par paquets jusqu'à un `EOF` : un seul READDIR ne suffit
            // pas. L'étape se tient elle-même par un `weak_ptr` — ce sont les rappels en attente
            // chez le transport qui la maintiennent en vie, et la chaîne se libère toute seule à la
            // fin. Une fermeture qui se détruirait depuis son propre corps emporterait ses captures
            // en plein usage.
            auto readPage = std::make_shared<std::function<void()>>();
            std::weak_ptr<std::function<void()>> step = readPage;
            *readPage = [this, handle, entries, step, completion] {
                // Le rappel qui suit retient la chaîne : sans lui, `readPage` mourrait avec la
                // portée d'appel et la pagination s'arrêterait sans rien dire.
                const auto self = step.lock();
                request(
                    [&handle](std::uint32_t id) { return SFTPWire::readdir(id, handle); },
                    [this, handle, entries, self, completion](auto page) {
                        if (!page.ok()) {
                            closeHandle(handle, [](auto) {});
                            return completion(fail(page.error()));
                        }
                        if (const auto* names = std::get_if<SFTPWire::Response::Names>(&page.value())) {
                            entries->insert(entries->end(), names->entries.begin(), names->entries.end());
                            if (self) (*self)();
                            return;
                        }
                        closeHandle(handle, [](auto) {});
                        completion(*entries);
                    }
                );
            };
            (*readPage)();
        }
    );
}

void SFTPTransport::makeDirectory(const std::string& path, Reply<void> completion) {
    request(
        [&path](std::uint32_t id) { return SFTPWire::mkdir(id, path, SFTPWire::Attributes{}); },
        [completion = std::move(completion)](auto result) {
            if (!result.ok()) return completion(fail(result.error()));
            completion(Result<void, TransportError>::success());
        }
    );
}

void SFTPTransport::remove(const std::string& path, bool isDirectory, Reply<void> completion) {
    const auto kind = isDirectory ? SFTPWire::Kind::Rmdir : SFTPWire::Kind::Remove;
    request(
        [kind, &path](std::uint32_t id) { return SFTPWire::path(kind, id, path); },
        [completion = std::move(completion)](auto result) {
            if (!result.ok()) return completion(fail(result.error()));
            completion(Result<void, TransportError>::success());
        }
    );
}

void SFTPTransport::rename(const std::string& from, const std::string& to, Reply<void> completion) {
    request(
        [&from, &to](std::uint32_t id) { return SFTPWire::rename(id, from, to); },
        [completion = std::move(completion)](auto result) {
            if (!result.ok()) return completion(fail(result.error()));
            completion(Result<void, TransportError>::success());
        }
    );
}

void SFTPTransport::setPermissions(std::uint32_t mode, const std::string& path, Reply<void> completion) {
    SFTPWire::Attributes attributes;
    attributes.permissions = mode;
    request(
        [&path, attributes](std::uint32_t id) { return SFTPWire::setstat(id, path, attributes); },
        [completion = std::move(completion)](auto result) {
            if (!result.ok()) return completion(fail(result.error()));
            completion(Result<void, TransportError>::success());
        }
    );
}

void SFTPTransport::openFile(
    const std::string& path, std::uint32_t flags, std::optional<std::uint32_t> mode, Reply<Handle> completion
) {
    SFTPWire::Attributes attributes;
    attributes.permissions = mode;
    request(
        [&path, flags, attributes](std::uint32_t id) { return SFTPWire::open(id, path, flags, attributes); },
        [path, completion = std::move(completion)](auto result) {
            if (!result.ok()) return completion(fail(result.error()));
            const auto* handle = std::get_if<SFTPWire::Response::Handle>(&result.value());
            if (!handle) return completion(fail(TransportError::protocolError("descripteur attendu : " + path)));
            completion(handle->handle);
        }
    );
}

void SFTPTransport::readChunk(
    const Handle& handle, std::uint64_t offset, Reply<std::optional<QByteArray>> completion
) {
    request(
        [&handle, offset](std::uint32_t id) {
            return SFTPWire::read(id, handle, offset, static_cast<std::uint32_t>(chunkSize));
        },
        [completion = std::move(completion)](auto result) {
            if (!result.ok()) return completion(fail(result.error()));
            if (const auto* data = std::get_if<SFTPWire::Response::Data>(&result.value())) {
                // Deux conversions d'affilée (`QByteArray` → `optional` → `Result`) ne se
                // déduisent pas : l'`optional` est construit explicitement.
                return completion(std::optional<QByteArray>(QByteArray(
                    reinterpret_cast<const char*>(data->bytes.data()),
                    static_cast<qsizetype>(data->bytes.size())
                )));
            }
            // Un statut `EOF` a traversé `request` sans être une erreur : c'est la fin du fichier.
            completion(std::optional<QByteArray>{std::nullopt});
        }
    );
}

void SFTPTransport::writeChunk(
    const Handle& handle, std::uint64_t offset, const QByteArray& bytes, Reply<void> completion
) {
    const std::vector<std::uint8_t> payload(
        reinterpret_cast<const std::uint8_t*>(bytes.constData()),
        reinterpret_cast<const std::uint8_t*>(bytes.constData()) + bytes.size()
    );
    request(
        [&handle, offset, &payload](std::uint32_t id) { return SFTPWire::write(id, handle, offset, payload); },
        [completion = std::move(completion)](auto result) {
            if (!result.ok()) return completion(fail(result.error()));
            completion(Result<void, TransportError>::success());
        }
    );
}

void SFTPTransport::closeHandle(const Handle& handle, Reply<void> completion) {
    request(
        [&handle](std::uint32_t id) { return SFTPWire::close(id, handle); },
        [completion = std::move(completion)](auto result) {
            if (!result.ok()) return completion(fail(result.error()));
            completion(Result<void, TransportError>::success());
        }
    );
}

void SFTPTransport::failAll(const TransportError& error) {
    auto waiting = std::move(pending_);
    pending_.clear();
    for (auto& [id, reply] : waiting) reply(fail(error));
}

}  // namespace termix
