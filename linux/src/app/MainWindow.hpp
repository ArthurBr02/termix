#pragma once

#include "app/GridController.hpp"
#include "app/GridWidget.hpp"
#include "app/LayoutStore.hpp"
#include "app/WorkspaceStore.hpp"
#include "ssh/HostStore.hpp"
#include "support/PreferencesStore.hpp"
#include "support/SleepWatcher.hpp"

#include <QMainWindow>

#include <memory>
#include <vector>

class QFrame;
class QSplitter;
class QTabBar;
class QStackedWidget;

namespace termix {

class SidebarWidget;

/// Une fenêtre : une barre d'onglets, un workspace par onglet.
///
/// `QTabBar` plutôt que les fenêtres à onglets natives de macOS (`WindowGroup(for:)` +
/// `NSWindow.tabbingMode`) — c'est la correspondance retenue dans `PLAN_LINUX.md`. Chaque onglet
/// garde son propre `GridController` (et donc ses propres sessions) vivant même hors écran : changer
/// d'onglet ne doit jamais couper un shell qui tourne, exactement comme un onglet de navigateur.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void changeEvent(QEvent* event) override;

private:
    struct Tab {
        std::unique_ptr<GridController> controller;
        GridWidget* widget = nullptr;  // possédé par le `QStackedWidget`
        std::optional<Workspace> workspace;
    };

    GridController* addTab(GridLayout layout, const QString& title);
    void newTab(GridLayout layout = GridLayout::single());
    void closeTab(int index);
    void setupShortcuts();
    void updateTabTitle(int index);
    [[nodiscard]] int currentIndex() const;

    void saveLayout();
    void saveWorkspace();
    void openWorkspace(const Workspace& workspace);
    void openLayout(const GridLayout& layout);
    void setupMenu();
    void applyPalette();
    void applyLayout(const Uuid& layoutID);
    void openWorkspaceByID(const Uuid& workspaceID, bool inNewTab);
    void replaceWorkspace(const Uuid& workspaceID);
    void connectToHost(const Uuid& hostID);
    /// Tue le maître de multiplexage : les sessions ouvertes tombent et se rouvrent d'elles-mêmes
    /// avec les nouvelles options. Sans ça, décocher le transfert d'agent n'aurait d'effet qu'après
    /// la mort du dernier pane plus les 60 s de `ControlPersist`.
    void renewControlMaster(const Uuid& hostID);
    void toggleSidebar();
    void showPreferences();
    void showShellIntegration();
    void showFileBrowser(const Uuid& hostID);
    /// Nom de la session distante focalisée, vide si le pane est local ou vide.
    [[nodiscard]] QString focusedRemoteSessionName() const;

    LayoutStore layoutStore_;
    WorkspaceStore workspaceStore_;
    HostStore hostStore_;
    PreferencesStore preferencesStore_;
    SleepWatcher sleepWatcher_;
    QTabBar* tabBar_;
    QFrame* tabRowSeparator_ = nullptr;
    QSplitter* splitter_ = nullptr;
    SidebarWidget* sidebar_ = nullptr;
    QStackedWidget* stack_;
    std::vector<Tab> tabs_;
};

}  // namespace termix
