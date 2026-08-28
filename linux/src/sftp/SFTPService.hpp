#pragma once

#include "sftp/SFTPTransport.hpp"
#include "ssh/SSHCommandBuilder.hpp"
#include "ssh/TermixHost.hpp"
#include "support/Result.hpp"

#include <QByteArray>
#include <QObject>
#include <QPointer>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Accès SFTP à un hôte, par le sous-système ouvert sur la connexion du terminal.
///
/// Termix ne s'authentifie pas lui-même et ne lit aucune clé : `ssh` l'a déjà fait pour la session
/// que l'utilisateur a ouverte, et le SFTP se greffe dessus. Tout ce qui marche dans le terminal
/// marche ici — agent, clé matérielle, 2FA, `ProxyCommand`, rebonds — sans rien réimplémenter.
/// Contrepartie assumée : **sans session ouverte vers l'hôte, pas de SFTP**.
class SFTPService : public QObject {
    Q_OBJECT

public:
    struct Entry {
        std::string name;
        std::string path;
        std::uint64_t size = 0;
        /// Mode complet, type de fichier compris, tel que le rend le serveur.
        std::uint32_t permissions = 0;
        /// Secondes depuis l'époque Unix : la précision que porte le fil.
        std::optional<std::uint32_t> modified;

        friend bool operator==(const Entry&, const Entry&) = default;

        [[nodiscard]] bool isDirectory() const;
        [[nodiscard]] bool isSymlink() const;
        [[nodiscard]] bool isHidden() const { return name.starts_with("."); }
    };

    struct ServiceError {
        enum class Kind { NoSession, Connection, Operation };

        Kind kind;
        std::string reason;

        friend bool operator==(const ServiceError&, const ServiceError&) = default;

        [[nodiscard]] static ServiceError noSession(std::string hostName);
        [[nodiscard]] static ServiceError connection(std::string reason);
        [[nodiscard]] static ServiceError operation(std::string reason);

        [[nodiscard]] std::string message() const;
    };

    template <typename T>
    using Reply = std::function<void(Result<T, ServiceError>)>;
    /// Avancement entre 0 et 1.
    using Progress = std::function<void(double)>;

    /// Jeton d'annulation, consulté **entre deux morceaux** — c'est là que macOS place son
    /// `Task.checkCancellation()`. `nullptr` vaut « pas d'annulation possible ».
    using CancelToken = std::shared_ptr<std::atomic_bool>;

    [[nodiscard]] static Result<std::unique_ptr<SFTPService>, SSHCommandBuilder::BuildError> create(
        const TermixHost& host, const std::string& controlPath, QObject* parent = nullptr
    );

    /// Depuis un endpoint déjà construit. C'est la porte qu'emprunte la fenêtre : `HostStore` sait
    /// fabriquer l'endpoint mais vit dans `termix_core`, sans Qt, donc sans `SFTPService`.
    [[nodiscard]] static std::unique_ptr<SFTPService> fromEndpoint(
        std::string hostName, ControlEndpoint endpoint, QObject* parent = nullptr
    );

    /// Constructeur direct, pour éprouver le service contre un `sftp-server` local.
    SFTPService(std::string hostName, std::string executable, std::vector<std::string> arguments,
                QObject* parent = nullptr);

    [[nodiscard]] const std::string& hostName() const { return hostName_; }

    void realPath(const std::string& path, Reply<std::string> completion);
    void listDirectory(const std::string& path, Reply<std::vector<Entry>> completion);
    void attributes(const std::string& path, Reply<Entry> completion);
    void read(const std::string& path, Reply<QByteArray> completion);
    void write(const QByteArray& data, const std::string& path, Reply<void> completion);
    void createDirectory(const std::string& path, Reply<void> completion);
    void rename(const std::string& from, const std::string& to, Reply<void> completion);
    void remove(const Entry& entry, Reply<void> completion);
    void setPermissions(std::uint32_t mode, const std::string& path, Reply<void> completion);
    void disconnect();

    void upload(
        const std::string& localPath, const std::string& remotePath,
        Progress progress, Reply<void> completion, CancelToken cancel = nullptr
    );
    void download(
        const std::string& remotePath, const std::string& localPath,
        Progress progress, Reply<void> completion, CancelToken cancel = nullptr
    );

    /// Envoie un dossier avec son contenu. Les dossiers déjà présents ne sont pas une erreur.
    void uploadDirectory(
        const std::string& localPath, const std::string& remotePath,
        Progress progress, Reply<void> completion, CancelToken cancel = nullptr
    );

    /// Reçoit un dossier avec son contenu.
    ///
    /// L'arborescence distante est parcourue **en largeur** plutôt qu'en profondeur récursive : on
    /// connaît ainsi le nombre de fichiers avant de commencer, donc l'avancement veut dire quelque
    /// chose. Un dossier illisible est sauté, pas fatal — c'est fréquent sous un compte non
    /// privilégié, et abandonner tout le transfert pour ça serait absurde.
    void downloadDirectory(
        const std::string& remotePath, const std::string& localPath,
        Progress progress, Reply<void> completion, CancelToken cancel = nullptr
    );

private:
    SFTPService(std::string hostName, ControlEndpoint endpoint, QObject* parent);

    /// Ouvre le sous-système au besoin, puis passe la main.
    ///
    /// Le transport voyage en `QPointer` et jamais en référence : une opération qui échoue sur une
    /// session tombée le détruit, et une autre opération en vol ne doit pas s'y retrouver accrochée.
    void withTransport(
        const std::function<void(QPointer<SFTPTransport>)>& body,
        const std::function<void(ServiceError)>& onError
    );
    /// Chemins relatifs d'une arborescence locale, dossiers compris, parents avant enfants.
    [[nodiscard]] static std::vector<std::string> walk(const std::string& root);

    /// Traduit une erreur de transport, et oublie le transport quand la session est tombée.
    [[nodiscard]] ServiceError translate(const SFTPTransport::TransportError& error);

    std::string hostName_;
    std::optional<ControlEndpoint> endpoint_;
    std::string executable_;
    std::vector<std::string> arguments_;
    QPointer<SFTPTransport> transport_;
};

}  // namespace termix
