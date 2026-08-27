#include "ssh/ControlChannelRunner.hpp"

#include "ssh/SSHCommandBuilder.hpp"
#include "ssh/ShellIntegration.hpp"
#include "support/ProcessRunner.hpp"

namespace termix {

std::string ControlChannel::Output::text() const { return standardOutput.toStdString(); }

ControlChannel::ChannelError ControlChannel::ChannelError::unavailable() {
    return ChannelError{Kind::Unavailable, {}, 0};
}

ControlChannel::ChannelError ControlChannel::ChannelError::launchFailed(std::string reason) {
    return ChannelError{Kind::LaunchFailed, std::move(reason), 0};
}

ControlChannel::ChannelError ControlChannel::ChannelError::timedOut() {
    return ChannelError{Kind::TimedOut, {}, 0};
}

ControlChannel::ChannelError ControlChannel::ChannelError::commandFailed(int status, std::string message) {
    return ChannelError{Kind::CommandFailed, std::move(message), status};
}

std::string ControlChannel::ChannelError::message() const {
    switch (kind) {
        case Kind::Unavailable:
            return "aucune session ouverte vers cet hôte : le canal de contrôle a besoin d'une "
                   "connexion existante";
        case Kind::LaunchFailed:
            return "ssh n'a pas pu être lancé : " + reason;
        case Kind::TimedOut:
            return "l'hôte n'a pas répondu à temps";
        case Kind::CommandFailed:
            return reason.empty() ? "la commande a échoué (code " + std::to_string(status) + ")" : reason;
    }
    return {};
}

ControlChannel::ControlChannel(ControlEndpoint endpoint) : endpoint_(std::move(endpoint)) {}

namespace {

/// Les rappels ne capturent que l'endpoint, jamais le canal : un `ControlChannel` détruit pendant
/// qu'un `ssh` tourne encore ne doit pas laisser un pointeur pendant derrière lui.
void probeEndpoint(ControlEndpoint endpoint, std::function<void(bool)> completion) {
    ProcessRunner::run(
        SSHCommandBuilder::executable, endpoint.verbArguments("check"), std::nullopt,
        ControlChannel::probeTimeoutMs,
        [completion = std::move(completion)](Result<ProcessRunner::Output, ProcessRunner::RunError> result) {
            completion(result.ok() && result.value().isSuccess());
        }
    );
}

}  // namespace

void ControlChannel::probe(std::function<void(bool)> completion) const {
    probeEndpoint(endpoint_, std::move(completion));
}

void ControlChannel::run(
    const std::string& command, std::optional<QByteArray> input, int timeoutMs, RunCompletion completion
) const {
    ProcessRunner::run(
        SSHCommandBuilder::executable, endpoint_.runArguments(command), std::move(input), timeoutMs,
        [endpoint = endpoint_,
         completion = std::move(completion)](Result<ProcessRunner::Output, ProcessRunner::RunError> result) {
            if (!result.ok()) {
                switch (result.error().kind) {
                    case ProcessRunner::RunError::Kind::TimedOut:
                        completion(fail(ChannelError::timedOut()));
                        return;
                    case ProcessRunner::RunError::Kind::LaunchFailed:
                        completion(fail(ChannelError::launchFailed(result.error().reason)));
                        return;
                }
                return;
            }

            const auto& output = result.value();
            if (output.isSuccess()) {
                completion(Output{output.status, output.standardOutput});
                return;
            }

            // 255 est le code de `ssh` lui-même, pas celui de la commande : maître disparu ou
            // transport tombé. On tranche en réinterrogeant le multiplexeur, pas en lisant stderr.
            if (output.status == 255) {
                probeEndpoint(endpoint, [output, completion](bool alive) {
                    if (!alive) {
                        completion(fail(ChannelError::unavailable()));
                        return;
                    }
                    completion(fail(ChannelError::commandFailed(output.status, output.errorText())));
                });
                return;
            }
            completion(fail(ChannelError::commandFailed(output.status, output.errorText())));
        }
    );
}

void ControlChannel::run(const std::string& command, RunCompletion completion) const {
    run(command, std::nullopt, defaultTimeoutMs, std::move(completion));
}

void ControlChannel::write(
    const QByteArray& data, const std::string& path, int timeoutMs, RunCompletion completion
) const {
    run(ShellIntegration::atomicWriteCommand(path), data, timeoutMs, std::move(completion));
}

void ControlChannel::disconnect(std::function<void()> completion) const {
    ProcessRunner::run(
        SSHCommandBuilder::executable, endpoint_.verbArguments("exit"), std::nullopt, probeTimeoutMs,
        [completion = std::move(completion)](Result<ProcessRunner::Output, ProcessRunner::RunError>) {
            if (completion) completion();
        }
    );
}

}  // namespace termix
