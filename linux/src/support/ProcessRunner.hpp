#pragma once

#include "support/Result.hpp"

#include <QByteArray>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Exécute un programme hors shell et rend tout ce qu'il a écrit.
///
/// Rien n'est bloquant : `QProcess` vide les tubes au fil de l'eau depuis la boucle d'événements,
/// et le résultat arrive par la fonction de rappel. C'est ce qui dispense des fichiers temporaires
/// qu'emploie la version macOS — `Process` + `Pipe` s'y suspend sur un tampon plein pendant qu'on
/// attend la mort du fils, `QProcess` non.
namespace ProcessRunner {

struct Output {
    int status = 0;
    QByteArray standardOutput;
    QByteArray standardError;

    [[nodiscard]] bool isSuccess() const { return status == 0; }
    [[nodiscard]] std::string outputText() const;
    /// Ce que le programme a écrit sur `stderr`, débarrassé de ses blancs de fin.
    [[nodiscard]] std::string errorText() const;
};

struct RunError {
    enum class Kind { LaunchFailed, TimedOut };

    Kind kind;
    std::string reason;

    friend bool operator==(const RunError&, const RunError&) = default;

    [[nodiscard]] static RunError launchFailed(std::string reason);
    [[nodiscard]] static RunError timedOut();

    [[nodiscard]] std::string message() const;
};

inline constexpr int defaultTimeoutMs = 30000;
/// Délai laissé au processus pour mourir de sa belle mort après un SIGTERM.
inline constexpr int killGraceMs = 2000;

using Completion = std::function<void(Result<Output, RunError>)>;

/// Arguments passés tels quels, sans shell. Sans `input`, l'entrée standard est fermée d'emblée,
/// pour qu'un lecteur ne reste pas suspendu à attendre ce qui ne viendra jamais.
void run(
    const std::string& executable,
    const std::vector<std::string>& arguments,
    std::optional<QByteArray> input,
    int timeoutMs,
    Completion completion
);

}  // namespace ProcessRunner

}  // namespace termix
