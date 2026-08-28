#pragma once

#include "sftp/SFTPWire.hpp"
#include "ssh/ControlChannel.hpp"
#include "support/Result.hpp"

#include <QByteArray>
#include <QObject>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class QProcess;

namespace termix {

/// Le sous-système SFTP d'un hôte, ouvert **par le canal de contrôle**.
///
/// `ssh -s <hôte> sftp` se greffe sur la connexion que le terminal a déjà établie : pas de seconde
/// authentification, donc l'agent, la 2FA, une clé FIDO, un `ProxyCommand` ou une chaîne de rebonds
/// fonctionnent ici exactement comme dans le terminal, et la clé d'hôte a déjà été vérifiée par
/// `ssh`.
///
/// Un seul flux, lu depuis la boucle d'événements Qt : l'ordre d'arrivée est garanti, et un octet
/// dans le désordre désynchroniserait le protocole pour de bon. Là où macOS a besoin de `DispatchIO`
/// pour ne pas bloquer son acteur, `QProcess` suffit.
class SFTPTransport : public QObject {
    Q_OBJECT

public:
    struct TransportError {
        enum class Kind { Unavailable, LaunchFailed, Closed, ProtocolError, Status };

        Kind kind;
        std::string reason;
        SFTPWire::StatusCode status = SFTPWire::StatusCode::Ok;

        friend bool operator==(const TransportError&, const TransportError&) = default;

        [[nodiscard]] static TransportError unavailable();
        [[nodiscard]] static TransportError launchFailed(std::string reason);
        [[nodiscard]] static TransportError closed();
        [[nodiscard]] static TransportError protocolError(std::string reason);
        [[nodiscard]] static TransportError fromStatus(SFTPWire::StatusCode code, std::string message);

        [[nodiscard]] std::string message() const;
    };

    /// Taille des morceaux de lecture et d'écriture. 32 Kio est ce qu'`sftp` d'OpenSSH emploie
    /// lui-même, et ce qui tient sans discussion dans le paquet maximal de tous les serveurs.
    static constexpr int chunkSize = 32 * 1024;

    template <typename T>
    using Reply = std::function<void(Result<T, TransportError>)>;

    explicit SFTPTransport(ControlEndpoint endpoint, QObject* parent = nullptr);

    /// Parle à un serveur SFTP lancé autrement que par `ssh`. Sert à éprouver le transport contre
    /// un vrai `sftp-server` local, sans réseau ni authentification — c'est le même protocole.
    SFTPTransport(std::string executable, std::vector<std::string> arguments, QObject* parent = nullptr);
    ~SFTPTransport() override;

    [[nodiscard]] bool isActive() const { return isOpen_; }

    void open(Reply<void> completion);
    void shutdown();

    void realPath(const std::string& path, Reply<std::string> completion);
    void attributes(const std::string& path, Reply<SFTPWire::Attributes> completion);
    void listDirectory(const std::string& path, Reply<std::vector<SFTPWire::Name>> completion);
    void makeDirectory(const std::string& path, Reply<void> completion);
    void remove(const std::string& path, bool isDirectory, Reply<void> completion);
    void rename(const std::string& from, const std::string& to, Reply<void> completion);
    void setPermissions(std::uint32_t mode, const std::string& path, Reply<void> completion);

    using Handle = std::vector<std::uint8_t>;
    void openFile(
        const std::string& path, std::uint32_t flags, std::optional<std::uint32_t> mode, Reply<Handle> completion
    );
    /// `std::nullopt` marque la fin du fichier, pas une erreur.
    void readChunk(const Handle& handle, std::uint64_t offset, Reply<std::optional<QByteArray>> completion);
    void writeChunk(const Handle& handle, std::uint64_t offset, const QByteArray& bytes, Reply<void> completion);
    void closeHandle(const Handle& handle, Reply<void> completion);

private:
    using ResponseReply = std::function<void(Result<SFTPWire::Response::Any, TransportError>)>;

    void send(const std::vector<std::uint8_t>& packet, std::uint32_t id, ResponseReply reply);
    /// Alloue un identifiant, envoie, et refuse d'emblée une réponse d'erreur.
    void request(
        const std::function<std::vector<std::uint8_t>(std::uint32_t)>& make, ResponseReply reply
    );
    void ingest();
    void deliver(const SFTPWire::Response::Any& response);
    void failAll(const TransportError& error);

    std::string executable_;
    std::vector<std::string> arguments_;
    QProcess* process_ = nullptr;
    std::vector<std::uint8_t> buffer_;
    std::unordered_map<std::uint32_t, ResponseReply> pending_;
    std::uint32_t nextID_ = 0;
    bool isOpen_ = false;
};

}  // namespace termix
