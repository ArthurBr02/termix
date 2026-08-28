#pragma once

#include "ssh/TermixHost.hpp"
#include "terminal/Osc7Parser.hpp"
#include "terminal/TerminalWidget.hpp"

#include <QDateTime>
#include <QObject>
#include <QString>

#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace termix {

/// Ce qu'un pane exécute.
///
/// Sérialisé nulle part — contrairement à `PaneContent` (`workspaces.json`), une session vit tant
/// que son processus tourne, pas au-delà.
class PaneKind {
public:
    enum class Kind { LocalShell, Ssh };

    PaneKind() = default;

    [[nodiscard]] static PaneKind localShell() { return PaneKind(Kind::LocalShell, std::nullopt); }
    [[nodiscard]] static PaneKind ssh(SSHTarget target) { return PaneKind(Kind::Ssh, std::move(target)); }

    [[nodiscard]] Kind kind() const { return kind_; }
    [[nodiscard]] const std::optional<SSHTarget>& target() const { return target_; }

    friend bool operator==(const PaneKind&, const PaneKind&) = default;

private:
    PaneKind(Kind kind, std::optional<SSHTarget> target) : kind_(kind), target_(std::move(target)) {}

    Kind kind_ = Kind::LocalShell;
    std::optional<SSHTarget> target_;
};

/// Une session de terminal : un `TerminalWidget`, et ce qu'on en sait.
///
/// Équivalent de `TerminalSession` côté macOS. La différence de fond avec Swift n'est pas dans ce
/// type mais dans ce qu'il enveloppe : `TerminalWidget` fait tout ce que SwiftTerm faisait déjà
/// (PTY, émulation, rendu), alors que côté Swift ce travail était pris en charge par la
/// bibliothèque. `TerminalSession` reste volontairement mince des deux côtés : c'est la vue (ici,
/// `TerminalWidget`) qui possède le processus, pas la session — la reconstruire ne doit jamais
/// tuer un shell en cours.
class TerminalSession : public QObject {
    Q_OBJECT

public:
    enum class State { Idle, Running, Exited };

    explicit TerminalSession(PaneKind kind = PaneKind::localShell(), QObject* parent = nullptr);

    [[nodiscard]] const PaneKind& kind() const { return kind_; }
    [[nodiscard]] State state() const { return state_; }
    [[nodiscard]] std::optional<int> exitCode() const { return exitCode_; }
    [[nodiscard]] TerminalWidget* widget() const { return widget_.get(); }
    [[nodiscard]] bool isRemote() const { return kind_.target().has_value(); }
    [[nodiscard]] const QDateTime& startedAt() const { return startedAt_; }
    /// Dernier répertoire annoncé par l'hôte en OSC 7. C'est là que reprendra une reconnexion.
    [[nodiscard]] const std::optional<HostDirectory>& reportedDirectory() const { return reportedDirectory_; }

    /// Ce qu'affiche l'en-tête du pane : le répertoire courant, plus parlant dans une grille que
    /// le titre `user@machine` que posent la plupart des shells.
    [[nodiscard]] QString displayTitle() const;
    /// Chemin complet, pour l'infobulle de l'en-tête.
    [[nodiscard]] std::optional<QString> displayPath() const;

    /// Lance le processus du pane. Sans effet s'il tourne déjà.
    ///
    /// - Parameter directory: répertoire de départ d'un shell local ; le dossier personnel par
    ///   défaut.
    void start(std::optional<QString> directory = std::nullopt);
    void terminate();

    /// Relance le processus après une sortie, sans effacer le scrollback.
    ///
    /// - Parameter arguments: remplace ceux de la cible pour ce démarrage seulement. Sert à
    ///   rejouer un `cd` vers le répertoire perdu, sans changer l'identité de la session — ce qui
    ///   recréerait la vue et effacerait tout ce que l'utilisateur avait à l'écran.
    void restart(std::optional<std::vector<std::string>> arguments = std::nullopt);

    void focus();

    /// Envoie du texte au processus, terminé par un retour chariot.
    void sendLine(const QString& text);
    /// Insère du texte sans le valider : l'utilisateur voit la commande et décide de l'exécuter.
    void insertText(const QString& text);
    /// Rejoue des octets tels quels — copie d'une diffusion, ou frappe retenue puis confirmée.
    void forward(std::string_view bytes);

    /// Relit le répertoire du shell dans le noyau. Sans objet pour une session distante, où le pid
    /// local est celui de `ssh` et son répertoire ne veut rien dire.
    void refreshWorkingDirectory();

    /// Invoqué quand l'utilisateur clique dans le terminal, pour que la fenêtre déplace son focus.
    std::function<void()> onActivate;
    /// Invoqué quand le processus se termine, pour que la fenêtre décide d'une reconnexion.
    std::function<void(std::optional<int>)> onExit;
    /// Invoqué avec ce que l'utilisateur tape. Renvoyer `false` retient la frappe.
    std::function<bool(std::string_view)> onUserInput;

signals:
    void stateChanged();
    void titleChanged();
    void directoryChanged();

private:
    static std::string loginShell();
    static std::vector<std::string> buildEnvironment();
    static QString homeDirectory();
    static QString abbreviate(const QString& path);

    PaneKind kind_;
    /// La session possède la vue, pas l'inverse : la reconstruire tuerait le processus. Un futur
    /// magasin de sessions (L2) doit s'en défaire *avant* de détruire le conteneur qui l'affiche —
    /// jamais laisser Qt reparenter cette vue vers un widget dont la destruction précéderait celle
    /// de la session, sous peine de double destruction.
    std::unique_ptr<TerminalWidget> widget_;

    State state_ = State::Idle;
    std::optional<int> exitCode_;
    QString reportedTitle_;
    std::optional<HostDirectory> reportedDirectory_;
    std::optional<QString> workingDirectory_;
    std::optional<QString> startDirectory_;
    QDateTime startedAt_;
    std::optional<std::vector<std::string>> overrideArguments_;
};

}  // namespace termix
