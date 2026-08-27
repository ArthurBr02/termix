#pragma once

#include "ssh/ControlChannel.hpp"
#include "support/Result.hpp"

#include <QByteArray>

#include <functional>
#include <optional>
#include <string>

namespace termix {

/// Seconde connexion `ssh`, greffée sur le socket de multiplexage de la session de l'utilisateur :
/// les commandes de service passent par là plutôt que par le terminal.
///
/// Sans maître vivant, le canal répond « indisponible » et rien d'autre — une connexion de secours
/// rejouerait la 2FA ou ferait clignoter une clé FIDO sur un simple clic.
///
/// Le nom de fichier diverge de `ControlChannel.swift` : le type pur `ControlEndpoint` occupe déjà
/// `ControlChannel.hpp` depuis L0, et le scinder aurait fait bouger un en-tête que tout le monde
/// inclut.
class ControlChannel {
public:
    struct Output {
        int status = 0;
        QByteArray standardOutput;

        [[nodiscard]] std::string text() const;
    };

    struct ChannelError {
        enum class Kind {
            /// Aucun maître de multiplexage : pas de session ouverte vers cet hôte, ou elle est
            /// tombée.
            Unavailable,
            LaunchFailed,
            TimedOut,
            CommandFailed,
        };

        Kind kind;
        std::string reason;
        int status = 0;

        friend bool operator==(const ChannelError&, const ChannelError&) = default;

        [[nodiscard]] static ChannelError unavailable();
        [[nodiscard]] static ChannelError launchFailed(std::string reason);
        [[nodiscard]] static ChannelError timedOut();
        [[nodiscard]] static ChannelError commandFailed(int status, std::string message);

        [[nodiscard]] std::string message() const;
    };

    static constexpr int defaultTimeoutMs = 20000;
    /// Un `-O check` ne parle qu'à un socket local : s'il traîne, c'est qu'il est mort.
    static constexpr int probeTimeoutMs = 5000;

    using RunCompletion = std::function<void(Result<Output, ChannelError>)>;

    explicit ControlChannel(ControlEndpoint endpoint);

    [[nodiscard]] const ControlEndpoint& endpoint() const { return endpoint_; }

    /// Y a-t-il un maître vivant pour cet hôte ?
    void probe(std::function<void(bool)> completion) const;

    void run(
        const std::string& command,
        std::optional<QByteArray> input,
        int timeoutMs,
        RunCompletion completion
    ) const;

    void run(const std::string& command, RunCompletion completion) const;

    /// Contenu par l'entrée standard : sur la ligne de commande, il serait visible de tous dans la
    /// table des processus du serveur.
    void write(
        const QByteArray& data, const std::string& path, int timeoutMs, RunCompletion completion
    ) const;

    /// Ferme le maître, et avec lui toutes les sessions qui s'y greffent.
    void disconnect(std::function<void()> completion = {}) const;

private:
    ControlEndpoint endpoint_;
};

}  // namespace termix
