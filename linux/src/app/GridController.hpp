#pragma once

#include "app/SessionManager.hpp"
#include "app/Workspace.hpp"
#include "terminal/PaneNotices.hpp"
#include "grid/GridEngine.hpp"
#include "grid/GridGeometry.hpp"
#include "grid/GridLayout.hpp"
#include "terminal/TerminalSession.hpp"

#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace termix {

/// État d'une fenêtre : sa grille, ses sessions, le pane focalisé.
///
/// Équivalent réduit d'`AppState` côté Swift — réduit à ce que L2 couvre : la grille, les sessions
/// de shell local, le focus et le zoom, la capture/ouverture de workspace. Les hôtes SSH (L3), la
/// diffusion et `DangerGuard` (L5), le dépôt de fichiers (L4) rejoindront ce type à leur jalon —
/// `PaneKind::ssh` et le dictionnaire d'orphelins existent déjà pour ne pas avoir à les refaire.
class GridController : public QObject {
    Q_OBJECT

public:
    explicit GridController(GridLayout layout = GridLayout::single(), QObject* parent = nullptr);

    [[nodiscard]] const GridLayout& layout() const { return layout_; }
    [[nodiscard]] SessionManager& sessions() { return sessions_; }
    [[nodiscard]] std::optional<Uuid> focusedCell() const { return focusedCell_; }
    [[nodiscard]] std::optional<Uuid> zoomedCell() const { return zoomedCell_; }
    [[nodiscard]] bool isZoomed() const { return zoomedCell_.has_value(); }
    /// Cellules à afficher : toutes, ou la seule cellule zoomée.
    [[nodiscard]] std::vector<GridCell> visibleCells() const;
    [[nodiscard]] bool isOrphan(const Uuid& cellID) const { return orphans_.contains(cellID); }

    /// Ouvre un shell dans chaque cellule encore vide. Appelé à l'ouverture de la fenêtre.
    void bootstrap();
    /// Ouvre un shell local dans une cellule.
    void startShell(const Uuid& cellID, std::optional<QString> directory = std::nullopt);

    // MARK: - Grille

    void split(const Uuid& cellID, GridAxis axis);
    void close(const Uuid& cellID);
    void resize(GridAxis axis, int boundary, double delta, double minimumExtent, const GridLayout& baseline);
    /// Applique une disposition enregistrée à la fenêtre, en réaffectant les sessions en cours.
    void apply(const GridLayout& templateLayout);

    // MARK: - Focus et zoom

    void moveFocus(GridDirection direction);
    void focus(const Uuid& cellID);
    void toggleZoom();

    // MARK: - Workspaces

    /// Photographie de la fenêtre : la grille et ce qui tourne dans chaque cellule.
    [[nodiscard]] Workspace captureWorkspace(
        const QString& name, const std::optional<Workspace>& existing = std::nullopt
    ) const;
    /// Rouvre un workspace : la grille, puis le contenu de chaque cellule.
    void open(const Workspace& workspace);
    /// Note qu'un workspace vient d'être enregistré depuis cette fenêtre, sans rouvrir les
    /// sessions : elles tournent déjà, ce sont elles qu'on vient de photographier.
    void adopt(const Workspace& workspace);
    [[nodiscard]] const std::optional<Workspace>& currentWorkspace() const { return workspace_; }

    void shutdown();

    [[nodiscard]] PaneNotices& notices() { return notices_; }
    /// Vrai quand une reconnexion est programmée ou attendue pour cette cellule.
    [[nodiscard]] bool isReconnecting(const Uuid& cellID) const { return reconnecting_.contains(cellID); }

    /// Relance immédiatement une session en attente, sans attendre la fin du délai.
    void reconnectNow(const Uuid& cellID);
    /// Annule la reconnexion d'un pane : la cellule reste, avec son lanceur.
    void cancelReconnect(const Uuid& cellID);
    /// Au réveil, toutes les sessions distantes sont mortes et les délais en cours n'ont plus de
    /// sens : le réseau vient de revenir, autant réessayer tout de suite.
    void reconnectAllNow();

    /// Résout un hôte en cible `ssh`, le répertoire de reprise compris. Posée par la fenêtre depuis
    /// `HostStore` : sans elle, toute cellule SSH d'un workspace reste orpheline.
    using HostResolver =
        std::function<std::optional<SSHTarget>(const Uuid& hostID, const std::optional<std::string>& directory)>;
    void setHostResolver(HostResolver resolver);

    /// Dit si un hôte est marqué « production ». Posée par la fenêtre depuis `HostStore` : la
    /// réponse est relue à chaque peinture, pour qu'un décochage se voie sans rouvrir la session.
    using ProductionCheck = std::function<bool(const Uuid& hostID)>;
    void setProductionCheck(ProductionCheck check);
    [[nodiscard]] bool isProductionPane(const Uuid& cellID) const;

    /// Ouvre une session SSH dans une cellule. La cible est figée par l'appelant — une fiche
    /// modifiée ne doit pas changer sous les pieds d'une connexion en cours.
    void startSSH(const Uuid& cellID, SSHTarget target);

signals:
    void layoutChanged();
    /// Une cellule a changé de session. La grille n'a pas bougé — c'est son contenu.
    void sessionsChanged();
    void focusChanged();
    void zoomChanged();
    void workspaceChanged();

private:
    void start(PaneKind kind, const Uuid& cellID, std::optional<QString> directory = std::nullopt);
    void restore(const PaneSpec& spec, const Uuid& cellID);
    /// Décide quoi faire quand le processus d'un pane s'arrête.
    void handleExit(const Uuid& cellID, std::optional<int> code);
    void scheduleReconnect(const Uuid& cellID, const QString& name);
    void clearReconnect(const Uuid& cellID);
    void refreshDirectories();

    GridLayout layout_;
    SessionManager sessions_;
    std::optional<Uuid> focusedCell_;
    std::optional<Uuid> zoomedCell_;
    std::optional<Workspace> workspace_;
    /// Cellules dont le contenu enregistré n'a pas pu être rouvert : l'hôte a disparu, ou sa fiche
    /// ne produit plus de ligne de commande valide.
    std::unordered_map<Uuid, PaneSpec> orphans_;
    HostResolver hostResolver_;
    ProductionCheck productionCheck_;
    PaneNotices notices_;
    std::unordered_map<Uuid, int> reconnectAttempts_;
    std::unordered_map<Uuid, QTimer*> reconnectTimers_;
    std::unordered_set<Uuid> reconnecting_;
    QTimer directoryTimer_;
};

}  // namespace termix
