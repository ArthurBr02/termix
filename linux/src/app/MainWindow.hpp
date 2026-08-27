#pragma once

#include "app/GridController.hpp"
#include "app/GridWidget.hpp"
#include "app/LayoutStore.hpp"
#include "app/WorkspaceStore.hpp"

#include <QMainWindow>

#include <memory>
#include <vector>

class QFrame;
class QTabBar;
class QStackedWidget;

namespace termix {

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
    void showOpenLayoutDialog();
    void showOpenWorkspaceDialog();
    void setupMenu();
    void applyPalette();

    LayoutStore layoutStore_;
    WorkspaceStore workspaceStore_;
    QTabBar* tabBar_;
    QFrame* tabRowSeparator_ = nullptr;
    QStackedWidget* stack_;
    std::vector<Tab> tabs_;
};

}  // namespace termix
