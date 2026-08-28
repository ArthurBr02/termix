#pragma once

#include "app/LayoutStore.hpp"
#include "app/WorkspaceStore.hpp"
#include "ssh/HostStore.hpp"
#include "ssh/TermixHost.hpp"
#include "support/PreferencesStore.hpp"
#include "support/Uuid.hpp"

#include <QWidget>

#include <optional>
#include <string>

class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;

namespace termix {

/// La barre latérale : workspaces, hôtes, dispositions, et les problèmes s'il y en a.
///
/// Les sections se replient et leur état survit au redémarrage — sauf pendant une recherche, où
/// tout s'ouvre : un résultat caché dans une section repliée n'existe pas pour l'utilisateur.
class SidebarWidget : public QWidget {
    Q_OBJECT

public:
    SidebarWidget(
        HostStore& hosts,
        WorkspaceStore& workspaces,
        LayoutStore& layouts,
        PreferencesStore& preferences,
        QWidget* parent = nullptr
    );

    void refresh();

    /// L'hôte sélectionné, pour les commandes de menu qui agissent dessus.
    [[nodiscard]] std::optional<Uuid> selectedHost() const;

signals:
    /// L'utilisateur veut ouvrir une session vers cet hôte dans le pane courant.
    void connectRequested(const Uuid& hostID);
    /// Même chose, mais en scindant d'abord le pane courant.
    void connectInNewPaneRequested(const Uuid& hostID);
    /// Une modification impose de renouveler le maître de multiplexage de cet hôte.
    void controlMasterRenewalRequired(const Uuid& hostID);
    /// Ouvrir le navigateur de fichiers de cet hôte.
    void fileBrowserRequested(const Uuid& hostID);

    void workspaceOpenRequested(const Uuid& workspaceID);
    void workspaceOpenInTabRequested(const Uuid& workspaceID);
    void workspaceReplaceRequested(const Uuid& workspaceID);
    void layoutApplyRequested(const Uuid& layoutID);

public slots:
    void addHost();

private:
    enum class Kind { Section, Host, Workspace, Layout, Problem };

    void rebuild();
    void appendWorkspaces(const QString& query);
    void appendHosts(const QString& query);
    void appendLayouts(const QString& query);
    void appendProblems();

    [[nodiscard]] QTreeWidgetItem* addSection(const QString& title, const std::string& identifier);
    [[nodiscard]] bool isExpanded(const std::string& identifier) const;

    void showContextMenu(const QPoint& position);
    void editHost(const Uuid& hostID);
    void removeHost(const Uuid& hostID);
    void testControlChannel(const Uuid& hostID);
    void save(const TermixHost& host);

    [[nodiscard]] static std::optional<Uuid> identifierOf(const QTreeWidgetItem* item, Kind kind);

    HostStore& hosts_;
    WorkspaceStore& workspaces_;
    LayoutStore& layouts_;
    PreferencesStore& preferences_;

    QLineEdit* search_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    /// Vrai pendant une recherche : les sections repliées s'ouvrent, sans que le réglage change.
    bool isSearching_ = false;
};

}  // namespace termix
