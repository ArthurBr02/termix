#include "sftp/SFTPService.hpp"

#include "support/NaturalOrder.hpp"

#include <QFile>
#include <QDir>
#include <QFileInfo>

#include <sys/stat.h>

#include <algorithm>
#include <filesystem>
#include <memory>

namespace termix {

bool SFTPService::Entry::isDirectory() const {
    return (permissions & static_cast<std::uint32_t>(S_IFMT)) == static_cast<std::uint32_t>(S_IFDIR);
}

bool SFTPService::Entry::isSymlink() const {
    return (permissions & static_cast<std::uint32_t>(S_IFMT)) == static_cast<std::uint32_t>(S_IFLNK);
}

using ServiceError = SFTPService::ServiceError;

ServiceError ServiceError::noSession(std::string hostName) {
    return ServiceError{Kind::NoSession, std::move(hostName)};
}

ServiceError ServiceError::connection(std::string reason) {
    return ServiceError{Kind::Connection, std::move(reason)};
}

ServiceError ServiceError::operation(std::string reason) {
    return ServiceError{Kind::Operation, std::move(reason)};
}

std::string ServiceError::message() const {
    switch (kind) {
        case Kind::NoSession:
            return "aucune session ouverte vers « " + reason +
                   " » : le transfert de fichiers passe par la connexion du terminal. Ouvrez "
                   "d'abord cet hôte dans un pane.";
        case Kind::Connection:
            return "connexion SFTP impossible : " + reason;
        case Kind::Operation:
            return reason;
    }
    return {};
}

Result<std::unique_ptr<SFTPService>, SSHCommandBuilder::BuildError> SFTPService::create(
    const TermixHost& host, const std::string& controlPath, QObject* parent
) {
    auto endpoint = SSHCommandBuilder::controlEndpoint(host, controlPath);
    if (!endpoint.ok()) return fail(endpoint.error());
    return std::unique_ptr<SFTPService>(new SFTPService(host.name, endpoint.value(), parent));
}

std::unique_ptr<SFTPService> SFTPService::fromEndpoint(
    std::string hostName, ControlEndpoint endpoint, QObject* parent
) {
    return std::unique_ptr<SFTPService>(new SFTPService(std::move(hostName), std::move(endpoint), parent));
}

SFTPService::SFTPService(std::string hostName, ControlEndpoint endpoint, QObject* parent)
    : QObject(parent), hostName_(std::move(hostName)), endpoint_(std::move(endpoint)) {}

SFTPService::SFTPService(
    std::string hostName, std::string executable, std::vector<std::string> arguments, QObject* parent
)
    : QObject(parent), hostName_(std::move(hostName)), executable_(std::move(executable)),
      arguments_(std::move(arguments)) {}

void SFTPService::disconnect() {
    if (!transport_) return;
    transport_->shutdown();
    transport_->deleteLater();
    transport_ = nullptr;
}

ServiceError SFTPService::translate(const SFTPTransport::TransportError& error) {
    using Kind = SFTPTransport::TransportError::Kind;
    if (error.kind == Kind::Unavailable || error.kind == Kind::Closed) {
        // La session est tombée depuis : on oublie ce transport, le suivant réessaiera.
        disconnect();
        return ServiceError::noSession(hostName_);
    }
    return ServiceError::operation(error.message());
}

void SFTPService::withTransport(
    const std::function<void(QPointer<SFTPTransport>)>& body,
    const std::function<void(ServiceError)>& onError
) {
    if (transport_ && transport_->isActive()) {
        body(transport_);
        return;
    }

    disconnect();
    transport_ = endpoint_ ? new SFTPTransport(*endpoint_, this)
                           : new SFTPTransport(executable_, arguments_, this);

    transport_->open([this, body, onError](auto result) {
        if (!result.ok()) {
            using Kind = SFTPTransport::TransportError::Kind;
            const auto error = result.error();
            const bool gone = error.kind == Kind::Unavailable || error.kind == Kind::Closed;
            disconnect();
            onError(gone ? ServiceError::noSession(hostName_) : ServiceError::connection(error.message()));
            return;
        }
        body(transport_);
    });
}

void SFTPService::realPath(const std::string& path, Reply<std::string> completion) {
    withTransport(
        [this, path, completion](QPointer<SFTPTransport> transport) {
            transport->realPath(path, [this, completion](auto result) {
                if (!result.ok()) return completion(fail(translate(result.error())));
                completion(result.value());
            });
        },
        [completion](ServiceError error) { completion(fail(error)); }
    );
}

void SFTPService::listDirectory(const std::string& path, Reply<std::vector<Entry>> completion) {
    const std::string directory = path.ends_with("/") ? path.substr(0, path.size() - 1) : path;

    withTransport(
        [this, path, directory, completion](QPointer<SFTPTransport> transport) {
            transport->listDirectory(path, [this, directory, completion](auto result) {
                if (!result.ok()) return completion(fail(translate(result.error())));

                std::vector<Entry> entries;
                for (const auto& name : result.value()) {
                    if (name.filename == "." || name.filename == "..") continue;
                    entries.push_back(Entry{
                        name.filename, directory + "/" + name.filename, name.attributes.size.value_or(0),
                        name.attributes.permissions.value_or(0), name.attributes.modified
                    });
                }
                // Dossiers d'abord, puis l'ordre naturel : c'est ce qu'attend l'œil dans un
                // navigateur de fichiers.
                std::ranges::sort(entries, [](const Entry& left, const Entry& right) {
                    if (left.isDirectory() != right.isDirectory()) return left.isDirectory();
                    return NaturalOrder::less(left.name, right.name);
                });
                completion(entries);
            });
        },
        [completion](ServiceError error) { completion(fail(error)); }
    );
}

void SFTPService::attributes(const std::string& path, Reply<Entry> completion) {
    withTransport(
        [this, path, completion](QPointer<SFTPTransport> transport) {
            transport->attributes(path, [this, path, completion](auto result) {
                if (!result.ok()) return completion(fail(translate(result.error())));
                const auto& found = result.value();
                completion(Entry{
                    QFileInfo(QString::fromStdString(path)).fileName().toStdString(), path,
                    found.size.value_or(0), found.permissions.value_or(0), found.modified
                });
            });
        },
        [completion](ServiceError error) { completion(fail(error)); }
    );
}

void SFTPService::createDirectory(const std::string& path, Reply<void> completion) {
    withTransport(
        [this, path, completion](QPointer<SFTPTransport> transport) {
            transport->makeDirectory(path, [this, completion](auto result) {
                if (!result.ok()) return completion(fail(translate(result.error())));
                completion(Result<void, ServiceError>::success());
            });
        },
        [completion](ServiceError error) { completion(fail(error)); }
    );
}

void SFTPService::rename(const std::string& from, const std::string& to, Reply<void> completion) {
    withTransport(
        [this, from, to, completion](QPointer<SFTPTransport> transport) {
            transport->rename(from, to, [this, completion](auto result) {
                if (!result.ok()) return completion(fail(translate(result.error())));
                completion(Result<void, ServiceError>::success());
            });
        },
        [completion](ServiceError error) { completion(fail(error)); }
    );
}

void SFTPService::remove(const Entry& entry, Reply<void> completion) {
    withTransport(
        [this, entry, completion](QPointer<SFTPTransport> transport) {
            transport->remove(entry.path, entry.isDirectory(), [this, completion](auto result) {
                if (!result.ok()) return completion(fail(translate(result.error())));
                completion(Result<void, ServiceError>::success());
            });
        },
        [completion](ServiceError error) { completion(fail(error)); }
    );
}

void SFTPService::setPermissions(std::uint32_t mode, const std::string& path, Reply<void> completion) {
    withTransport(
        [this, mode, path, completion](QPointer<SFTPTransport> transport) {
            transport->setPermissions(mode, path, [this, completion](auto result) {
                if (!result.ok()) return completion(fail(translate(result.error())));
                completion(Result<void, ServiceError>::success());
            });
        },
        [completion](ServiceError error) { completion(fail(error)); }
    );
}

// MARK: - Flux
//
// Lire ou écrire un fichier demande une suite d'allers-retours : ouvrir, boucler sur les morceaux,
// fermer. En Swift c'est un `while` dans une fonction `async` ; ici chaque étape rappelle la
// suivante, et l'état de la boucle vit dans un `shared_ptr` que la chaîne se passe.
//
// L'étape ne se retient **jamais** elle-même : elle capture un `weak_ptr`, et ce sont les rappels
// en attente chez le transport qui la maintiennent en vie. La chaîne se libère donc d'elle-même
// quand le dernier rappel meurt. Une fermeture qui se détruirait depuis son propre corps
// emporterait ses captures en plein usage — c'est exactement le segfault que cette suite a trouvé.

void SFTPService::read(const std::string& path, Reply<QByteArray> completion) {
    withTransport(
        [this, path, completion](QPointer<SFTPTransport> transport) {
            transport->openFile(
                path, SFTPWire::OpenFlags::read, std::nullopt,
                [this, transport, completion](auto opened) {
                    if (!opened.ok()) return completion(fail(translate(opened.error())));

                    const auto handle = opened.value();
                    auto data = std::make_shared<QByteArray>();
                    auto next = std::make_shared<std::function<void()>>();
                    std::weak_ptr<std::function<void()>> step = next;

                    *next = [this, transport, handle, data, step, completion] {
                        // Le rappel qui suit retient la chaîne : sans lui, `next` mourrait avec la
                        // portée d'appel et la boucle s'arrêterait sans rien dire.
                        const auto self = step.lock();
                        if (!transport) return completion(fail(ServiceError::noSession(hostName_)));
                        transport->readChunk(
                            handle, static_cast<std::uint64_t>(data->size()),
                            [this, transport, handle, data, self, completion](auto chunk) {
                                if (!transport) {
                                    return completion(fail(ServiceError::noSession(hostName_)));
                                }
                                if (!chunk.ok()) {
                                    transport->closeHandle(handle, [](auto) {});
                                    return completion(fail(translate(chunk.error())));
                                }
                                if (chunk.value()) {
                                    data->append(*chunk.value());
                                    if (self) (*self)();
                                    return;
                                }
                                const auto collected = *data;
                                transport->closeHandle(handle, [completion, collected](auto) {
                                    completion(collected);
                                });
                            }
                        );
                    };
                    (*next)();
                }
            );
        },
        [completion](ServiceError error) { completion(fail(error)); }
    );
}

void SFTPService::write(const QByteArray& data, const std::string& path, Reply<void> completion) {
    withTransport(
        [this, data, path, completion](QPointer<SFTPTransport> transport) {
            const auto flags = SFTPWire::OpenFlags::write | SFTPWire::OpenFlags::create |
                               SFTPWire::OpenFlags::truncate;
            transport->openFile(path, flags, 0644, [this, transport, data, completion](auto opened) {
                if (!opened.ok()) return completion(fail(translate(opened.error())));

                const auto handle = opened.value();
                auto offset = std::make_shared<qsizetype>(0);
                auto next = std::make_shared<std::function<void()>>();
                std::weak_ptr<std::function<void()>> step = next;

                *next = [this, transport, handle, data, offset, step, completion] {
                    // Le rappel qui suit retient la chaîne : sans lui, `next` mourrait avec la
                    // portée d'appel et la boucle s'arrêterait sans rien dire.
                    const auto self = step.lock();
                    if (!transport) return completion(fail(ServiceError::noSession(hostName_)));

                    if (*offset >= data.size()) {
                        transport->closeHandle(handle, [this, completion](auto closed) {
                            if (!closed.ok()) return completion(fail(translate(closed.error())));
                            completion(Result<void, ServiceError>::success());
                        });
                        return;
                    }

                    const auto slice = data.mid(*offset, SFTPTransport::chunkSize);
                    transport->writeChunk(
                        handle, static_cast<std::uint64_t>(*offset), slice,
                        [this, transport, handle, offset, self, completion, size = slice.size()](auto written) {
                            if (!transport) {
                                return completion(fail(ServiceError::noSession(hostName_)));
                            }
                            if (!written.ok()) {
                                transport->closeHandle(handle, [](auto) {});
                                return completion(fail(translate(written.error())));
                            }
                            *offset += size;
                            if (self) (*self)();
                        }
                    );
                };
                (*next)();
            });
        },
        [completion](ServiceError error) { completion(fail(error)); }
    );
}

void SFTPService::upload(
    const std::string& localPath, const std::string& remotePath, Progress progress, Reply<void> completion,
    CancelToken cancel
) {
    auto file = std::make_shared<QFile>(QString::fromStdString(localPath));
    if (!file->open(QIODevice::ReadOnly)) {
        completion(fail(ServiceError::operation("« " + localPath + " » est illisible")));
        return;
    }
    const auto total = static_cast<double>(std::max<qint64>(file->size(), 1));

    withTransport(
        [this, file, total, remotePath, progress, completion, cancel](QPointer<SFTPTransport> transport) {
            const auto flags = SFTPWire::OpenFlags::write | SFTPWire::OpenFlags::create |
                               SFTPWire::OpenFlags::truncate;
            transport->openFile(
                remotePath, flags, 0644,
                [this, transport, file, total, progress, completion, cancel](auto opened) {
                    if (!opened.ok()) return completion(fail(translate(opened.error())));

                    const auto handle = opened.value();
                    auto offset = std::make_shared<std::uint64_t>(0);
                    auto next = std::make_shared<std::function<void()>>();
                    std::weak_ptr<std::function<void()>> step = next;

                    *next = [this, transport, handle, file, total, offset, step, progress, completion] {
                        // Le rappel qui suit retient la chaîne : sans lui, `next` mourrait avec la
                        // portée d'appel et la boucle s'arrêterait sans rien dire.
                        const auto self = step.lock();
                        if (!transport) return completion(fail(ServiceError::noSession(hostName_)));

                        const QByteArray chunk = file->read(SFTPTransport::chunkSize);
                        if (chunk.isEmpty()) {
                            file->close();
                            transport->closeHandle(handle, [this, progress, completion](auto closed) {
                                if (!closed.ok()) return completion(fail(translate(closed.error())));
                                if (progress) progress(1);
                                completion(Result<void, ServiceError>::success());
                            });
                            return;
                        }

                        transport->writeChunk(
                            handle, *offset, chunk,
                            [this, transport, handle, file, total, offset, self, progress, completion,
                             size = chunk.size()](auto written) {
                                if (!transport) {
                                    return completion(fail(ServiceError::noSession(hostName_)));
                                }
                                if (!written.ok()) {
                                    file->close();
                                    transport->closeHandle(handle, [](auto) {});
                                    return completion(fail(translate(written.error())));
                                }
                                *offset += static_cast<std::uint64_t>(size);
                                if (progress) progress(static_cast<double>(*offset) / total);
                                if (self) (*self)();
                            }
                        );
                    };
                    (*next)();
                }
            );
        },
        [completion](ServiceError error) { completion(fail(error)); }
    );
}

void SFTPService::download(
    const std::string& remotePath, const std::string& localPath, Progress progress, Reply<void> completion,
    CancelToken cancel
) {
    attributes(remotePath, [this, remotePath, localPath, progress, completion, cancel](auto found) {
        if (!found.ok()) return completion(fail(found.error()));
        const auto total = static_cast<double>(std::max<std::uint64_t>(found.value().size, 1));

        auto file = std::make_shared<QFile>(QString::fromStdString(localPath));
        if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            completion(fail(ServiceError::operation("« " + localPath + " » n'a pas pu être créé")));
            return;
        }

        // Un fichier local à moitié reçu n'appartient à personne : on l'efface.
        const auto abandon = [file] {
            file->close();
            file->remove();
        };

        withTransport(
            [this, file, total, remotePath, abandon, progress, completion,
             cancel](QPointer<SFTPTransport> transport) {
                transport->openFile(
                    remotePath, SFTPWire::OpenFlags::read, std::nullopt,
                    [this, transport, file, total, abandon, progress, completion, cancel](auto opened) {
                        if (!opened.ok()) {
                            abandon();
                            return completion(fail(translate(opened.error())));
                        }

                        const auto handle = opened.value();
                        auto offset = std::make_shared<std::uint64_t>(0);
                        auto next = std::make_shared<std::function<void()>>();
                        std::weak_ptr<std::function<void()>> step = next;

                        *next = [this, transport, handle, file, total, offset, step, abandon, progress,
                                 completion, cancel] {
                            // Le rappel qui suit retient la chaîne : sans lui, `next` mourrait avec
                            // la portée d'appel et la boucle s'arrêterait sans rien dire.
                            const auto self = step.lock();
                            if (cancel && cancel->load()) {
                                abandon();
                                if (transport) transport->closeHandle(handle, [](auto) {});
                                return completion(fail(ServiceError::operation("réception annulée")));
                            }
                            if (!transport) {
                                abandon();
                                return completion(fail(ServiceError::noSession(hostName_)));
                            }
                            transport->readChunk(
                                handle, *offset,
                                [this, transport, handle, file, total, offset, self, abandon, progress,
                                 completion](auto chunk) {
                                    if (!transport) {
                                        abandon();
                                        return completion(fail(ServiceError::noSession(hostName_)));
                                    }
                                    if (!chunk.ok()) {
                                        abandon();
                                        transport->closeHandle(handle, [](auto) {});
                                        return completion(fail(translate(chunk.error())));
                                    }
                                    if (chunk.value()) {
                                        file->write(*chunk.value());
                                        *offset += static_cast<std::uint64_t>(chunk.value()->size());
                                        if (progress) progress(static_cast<double>(*offset) / total);
                                        if (self) (*self)();
                                        return;
                                    }
                                    file->close();
                                    transport->closeHandle(handle, [this, progress, completion](auto closed) {
                                        if (!closed.ok()) return completion(fail(translate(closed.error())));
                                        if (progress) progress(1);
                                        completion(Result<void, ServiceError>::success());
                                    });
                                }
                            );
                        };
                        (*next)();
                    }
                );
            },
            [abandon, completion](ServiceError error) {
                abandon();
                completion(fail(error));
            }
        );
    });
}

// MARK: - Transferts de dossiers

std::vector<std::string> SFTPService::walk(const std::string& root) {
    namespace fs = std::filesystem;
    std::error_code code;
    std::vector<std::string> relatives;

    for (auto it = fs::recursive_directory_iterator(root, code);
         !code && it != fs::recursive_directory_iterator(); it.increment(code)) {
        const auto relative = fs::relative(it->path(), root, code);
        if (code) break;
        relatives.push_back(relative.string());
    }

    // Parents avant enfants : un dossier doit exister à l'arrivée avant ce qu'il contient.
    std::ranges::sort(relatives, [](const std::string& a, const std::string& b) {
        return a.size() < b.size();
    });
    return relatives;
}

void SFTPService::uploadDirectory(
    const std::string& localPath, const std::string& remotePath, Progress progress, Reply<void> completion,
    CancelToken cancel
) {
    auto relatives = std::make_shared<std::vector<std::string>>(walk(localPath));
    auto index = std::make_shared<std::size_t>(0);
    const auto count = static_cast<double>(std::max<std::size_t>(relatives->size(), 1));

    auto next = std::make_shared<std::function<void()>>();
    std::weak_ptr<std::function<void()>> step = next;

    *next = [this, localPath, remotePath, relatives, index, count, step, progress, completion, cancel] {
        const auto self = step.lock();

        if (cancel && cancel->load()) {
            return completion(fail(ServiceError::operation("envoi annulé")));
        }
        if (*index >= relatives->size()) {
            if (progress) progress(1);
            completion(Result<void, ServiceError>::success());
            return;
        }

        const auto relative = (*relatives)[*index];
        const auto source = localPath + "/" + relative;
        const auto target = remotePath + "/" + relative;
        const auto done = static_cast<double>(*index) / count;
        ++*index;

        std::error_code code;
        if (!std::filesystem::exists(source, code)) {
            if (self) (*self)();
            return;
        }

        if (std::filesystem::is_directory(source, code)) {
            // Un dossier déjà présent n'est pas une erreur : on avance quoi qu'il arrive.
            createDirectory(target, [self](auto) {
                if (self) (*self)();
            });
            return;
        }

        upload(
            source, target,
            [count, done, progress](double fraction) {
                if (progress) progress(done + fraction / count);
            },
            [self, completion](auto result) {
                if (!result.ok()) return completion(fail(result.error()));
                if (self) (*self)();
            },
            cancel
        );
    };

    // Le dossier racine d'abord ; s'il existe déjà, tant mieux.
    createDirectory(remotePath, [next](auto) { (*next)(); });
}

void SFTPService::downloadDirectory(
    const std::string& remotePath, const std::string& localPath, Progress progress, Reply<void> completion,
    CancelToken cancel
) {
    struct Pair {
        std::string remote;
        std::string local;
    };

    auto directories = std::make_shared<std::vector<Pair>>(std::vector<Pair>{{remotePath, localPath}});
    auto files = std::make_shared<std::vector<Pair>>();

    // Deux temps : d'abord l'inventaire complet, ensuite les fichiers. C'est ce qui permet à
    // l'avancement de vouloir dire quelque chose.
    auto explore = std::make_shared<std::function<void()>>();
    auto fetch = std::make_shared<std::function<void()>>();
    std::weak_ptr<std::function<void()>> exploreStep = explore;
    std::weak_ptr<std::function<void()>> fetchStep = fetch;
    auto index = std::make_shared<std::size_t>(0);

    *fetch = [this, files, index, fetchStep, progress, completion, cancel] {
        const auto self = fetchStep.lock();
        const auto count = static_cast<double>(std::max<std::size_t>(files->size(), 1));

        if (cancel && cancel->load()) {
            return completion(fail(ServiceError::operation("réception annulée")));
        }
        if (*index >= files->size()) {
            if (progress) progress(1);
            completion(Result<void, ServiceError>::success());
            return;
        }

        const auto file = (*files)[*index];
        const auto done = static_cast<double>(*index) / count;
        ++*index;

        download(
            file.remote, file.local,
            [count, done, progress](double fraction) {
                if (progress) progress(done + fraction / count);
            },
            [self, completion](auto result) {
                if (!result.ok()) return completion(fail(result.error()));
                if (self) (*self)();
            },
            cancel
        );
    };

    *explore = [this, directories, files, exploreStep, fetch, cancel, completion] {
        const auto self = exploreStep.lock();

        if (cancel && cancel->load()) {
            return completion(fail(ServiceError::operation("réception annulée")));
        }
        if (directories->empty()) {
            (*fetch)();
            return;
        }

        const auto current = directories->back();
        directories->pop_back();
        QDir().mkpath(QString::fromStdString(current.local));

        listDirectory(current.remote, [current, directories, files, self](auto listed) {
            // Un dossier illisible est sauté, pas fatal : fréquent sous un compte non privilégié.
            if (listed.ok()) {
                for (const auto& entry : listed.value()) {
                    const auto target = current.local + "/" + entry.name;
                    if (entry.isDirectory()) {
                        directories->push_back({entry.path, target});
                    } else if (!entry.isSymlink()) {
                        files->push_back({entry.path, target});
                    }
                }
            }
            if (self) (*self)();
        });
    };

    (*explore)();
}

}  // namespace termix
