#include "app/MainWindow.hpp"

#include "app/LayoutThumbnail.hpp"
#include "sftp/FileBrowserModel.hpp"
#include "sftp/FileBrowserWidget.hpp"
#include "ssh/ControlChannelRunner.hpp"
#include "ui/HostEditor.hpp"
#include "ui/PreferencesDialog.hpp"
#include "ui/ShellIntegrationDialog.hpp"
#include "ui/IconButton.hpp"
#include "ui/SidebarWidget.hpp"
#include "ui/Theme.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSplitter>
#include <QShortcut>
#include <QStackedWidget>
#include <QTabBar>
#include <QVBoxLayout>

#include <algorithm>
#include <ranges>

namespace termix {

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("Termix");
    resize(1100, 700);

    layoutStore_.load();
    workspaceStore_.load();
    hostStore_.load();
    preferencesStore_.load();

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto* tabRow = new QWidget(central);
    auto* tabRowLayout = new QHBoxLayout(tabRow);
    tabRowLayout->setContentsMargins(4, 3, 4, 3);
    tabRowLayout->setSpacing(4);

    tabBar_ = new QTabBar(tabRow);
    tabBar_->setTabsClosable(true);
    tabBar_->setExpanding(false);
    tabBar_->setDrawBase(false);  // le filet sous la rangée est le nôtre, pas celui du style
    tabRowLayout->addWidget(tabBar_);

    auto* newTabButton = new IconButton(IconButton::Glyph::Add, "Nouvel onglet (Ctrl+Maj+N)", tabRow);
    tabRowLayout->addWidget(newTabButton, 0, Qt::AlignVCenter);
    tabRowLayout->addStretch(1);

    layout->addWidget(tabRow);

    tabRowSeparator_ = new QFrame(central);
    tabRowSeparator_->setFixedHeight(1);
    tabRowSeparator_->setAutoFillBackground(true);
    layout->addWidget(tabRowSeparator_);
    applyPalette();

    stack_ = new QStackedWidget(central);

    sidebar_ = new SidebarWidget(hostStore_, workspaceStore_, layoutStore_, preferencesStore_, central);
    connect(sidebar_, &SidebarWidget::connectRequested, this, &MainWindow::connectToHost);
    connect(sidebar_, &SidebarWidget::connectInNewPaneRequested, this, [this](const Uuid& hostID) {
        const int index = currentIndex();
        if (index < 0) return;
        tabs_[static_cast<size_t>(index)].controller->openHostInNewPane(hostID);
        sidebar_->refresh();
    });
    connect(sidebar_, &SidebarWidget::controlMasterRenewalRequired, this, &MainWindow::renewControlMaster);
    connect(sidebar_, &SidebarWidget::fileBrowserRequested, this, &MainWindow::showFileBrowser);
    connect(sidebar_, &SidebarWidget::workspaceOpenRequested, this, [this](const Uuid& id) {
        openWorkspaceByID(id, false);
    });
    connect(sidebar_, &SidebarWidget::workspaceOpenInTabRequested, this, [this](const Uuid& id) {
        openWorkspaceByID(id, true);
    });
    connect(sidebar_, &SidebarWidget::workspaceReplaceRequested, this, &MainWindow::replaceWorkspace);
    connect(sidebar_, &SidebarWidget::layoutApplyRequested, this, &MainWindow::applyLayout);
    connect(&workspaceStore_, &WorkspaceStore::workspacesChanged, sidebar_, &SidebarWidget::refresh);

    splitter_ = new QSplitter(Qt::Horizontal, central);
    splitter_->addWidget(sidebar_);
    splitter_->addWidget(stack_);
    splitter_->setStretchFactor(0, 0);
    splitter_->setStretchFactor(1, 1);
    splitter_->setSizes({240, 860});
    // La grille ne doit jamais disparaître sous une sidebar tirée à fond.
    splitter_->setCollapsible(1, false);
    layout->addWidget(splitter_, 1);

    setCentralWidget(central);

    connect(tabBar_, &QTabBar::currentChanged, stack_, &QStackedWidget::setCurrentIndex);
    connect(tabBar_, &QTabBar::tabCloseRequested, this, &MainWindow::closeTab);
    connect(newTabButton, &IconButton::clicked, this, [this] { newTab(); });

    // Au réveil, toutes les sessions distantes sont mortes et les délais en cours n'ont plus de
    // sens : le réseau vient de revenir, autant réessayer tout de suite.
    connect(&sleepWatcher_, &SleepWatcher::wokeUp, this, [this] {
        for (auto& tab : tabs_) tab.controller->reconnectAllNow();
    });

    setupShortcuts();
    setupMenu();

    const auto* resume = workspaceStore_.mostRecent();
    if (resume) {
        openWorkspace(*resume);
    } else {
        newTab();
    }
}

MainWindow::~MainWindow() {
    for (auto& tab : tabs_) tab.controller->shutdown();
}

void MainWindow::applyPalette() {
    QPalette separatorPalette = tabRowSeparator_->palette();
    separatorPalette.setColor(QPalette::Window, Theme::separator(palette()));
    tabRowSeparator_->setPalette(separatorPalette);
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && tabRowSeparator_) applyPalette();
}

int MainWindow::currentIndex() const { return tabBar_->currentIndex(); }

GridController* MainWindow::addTab(GridLayout layout, const QString& title) {
    Tab tab;
    tab.controller = std::make_unique<GridController>(std::move(layout));
    tab.widget = new GridWidget(tab.controller.get(), stack_);

    auto* controller = tab.controller.get();
    connect(controller, &GridController::workspaceChanged, this, [this, controller] {
        for (size_t i = 0; i < tabs_.size(); ++i) {
            if (tabs_[i].controller.get() == controller) updateTabTitle(static_cast<int>(i));
        }
    });

    controller->setHostStore(&hostStore_);
    controller->sessions().setOptionAsMeta(preferencesStore_.optionAsMeta());

    stack_->addWidget(tab.widget);
    tabs_.push_back(std::move(tab));

    const int index = tabBar_->addTab(title);
    tabBar_->setCurrentIndex(index);
    return controller;
}

void MainWindow::newTab(GridLayout layout) {
    auto* controller = addTab(std::move(layout), "Termix");
    controller->bootstrap();
}

void MainWindow::closeTab(int index) {
    if (index < 0 || static_cast<size_t>(index) >= tabs_.size()) return;

    auto& tab = tabs_[static_cast<size_t>(index)];
    tab.controller->shutdown();
    stack_->removeWidget(tab.widget);
    tab.widget->deleteLater();
    tabs_.erase(tabs_.begin() + index);
    tabBar_->removeTab(index);

    if (tabs_.empty()) newTab();
}

void MainWindow::updateTabTitle(int index) {
    if (index < 0 || static_cast<size_t>(index) >= tabs_.size()) return;
    const auto& tab = tabs_[static_cast<size_t>(index)];
    const auto& workspace = tab.controller->currentWorkspace();
    tabBar_->setTabText(index, workspace ? QString::fromStdString(workspace->name) : QStringLiteral("Termix"));
}

void MainWindow::openWorkspace(const Workspace& workspace) {
    auto* controller = addTab(workspace.layout, QString::fromStdString(workspace.name));
    controller->open(workspace);
    workspaceStore_.markOpened(workspace.id);
}

void MainWindow::openLayout(const GridLayout& layout) { newTab(layout); }

void MainWindow::setupMenu() {
    auto* file = menuBar()->addMenu("Fichier");
    file->addAction("Nouvel onglet", QKeySequence("Ctrl+Shift+N"), this, [this] { newTab(); });
    file->addSeparator();
    file->addAction(
        "Enregistrer la disposition…", QKeySequence("Ctrl+Shift+S"), this, [this] { saveLayout(); }
    );
    file->addAction(
        "Enregistrer le workspace…", QKeySequence("Ctrl+Shift+Alt+S"), this, [this] { saveWorkspace(); }
    );

    auto* hosts = menuBar()->addMenu("Hôtes");
    hosts->addAction("Nouvel hôte…", QKeySequence("Ctrl+Shift+H"), sidebar_, &SidebarWidget::addHost);
    hosts->addSeparator();
    hosts->addAction("Afficher la barre latérale", QKeySequence("Ctrl+Shift+B"), this, [this] {
        toggleSidebar();
    });
    hosts->addSeparator();
    auto* files = hosts->addAction("Explorer les fichiers…", QKeySequence("Ctrl+Shift+E"), this, [this] {
        if (const auto id = sidebar_->selectedHost()) showFileBrowser(*id);
    });
    auto* shellIntegration = hosts->addAction("Suivi du répertoire distant…", this, [this] {
        showShellIntegration();
    });
    // Grisée plutôt qu'expliquée après coup : le snippet s'installe sur la machine distante, il n'a
    // aucun sens depuis un pane local ou vide.
    connect(hosts, &QMenu::aboutToShow, this, [this, files, shellIntegration] {
        files->setEnabled(sidebar_->selectedHost().has_value());
        shellIntegration->setEnabled(!focusedRemoteSessionName().isEmpty());
    });
    hosts->addAction("Réglages…", QKeySequence("Ctrl+Shift+,"), this, [this] { showPreferences(); });
}

void MainWindow::applyLayout(const Uuid& layoutID) {
    const auto& all = layoutStore_.layouts();
    const auto it = std::ranges::find_if(all, [&](const GridLayout& l) { return l.id == layoutID; });
    if (it == all.end()) return;
    newTab(*it);
}

void MainWindow::openWorkspaceByID(const Uuid& workspaceID, bool inNewTab) {
    const auto* workspace = workspaceStore_.find(workspaceID);
    if (!workspace) return;

    // « Ouvrir ici » réutilise l'onglet courant plutôt que d'en empiler un : c'est ce qu'on attend
    // d'un double-clic sur un workspace quand on en essaie plusieurs.
    if (!inNewTab && currentIndex() >= 0) {
        auto& tab = tabs_[static_cast<size_t>(currentIndex())];
        tab.controller->open(*workspace);
        workspaceStore_.markOpened(workspace->id);
        updateTabTitle(currentIndex());
        return;
    }
    openWorkspace(*workspace);
}

void MainWindow::replaceWorkspace(const Uuid& workspaceID) {
    const int index = currentIndex();
    if (index < 0) return;
    const auto* existing = workspaceStore_.find(workspaceID);
    if (!existing) return;

    auto& tab = tabs_[static_cast<size_t>(index)];
    const auto captured = tab.controller->captureWorkspace(QString::fromStdString(existing->name), *existing);
    workspaceStore_.save(captured);
    tab.controller->adopt(captured);
    updateTabTitle(index);
}

void MainWindow::showPreferences() {
    PreferencesDialog dialog(hostStore_, preferencesStore_, this);
    connect(&dialog, &PreferencesDialog::categoriesChanged, sidebar_, &SidebarWidget::refresh);
    // Le réglage vaut pour les onglets déjà ouverts : sinon le clavier dépendrait de l'ordre dans
    // lequel on les a ouverts.
    connect(&dialog, &PreferencesDialog::optionAsMetaChanged, this, [this](bool enabled) {
        for (auto& tab : tabs_) tab.controller->sessions().setOptionAsMeta(enabled);
    });
    dialog.exec();
}

QString MainWindow::focusedRemoteSessionName() const {
    const int index = currentIndex();
    if (index < 0) return {};
    auto& controller = *tabs_[static_cast<size_t>(index)].controller;
    const auto cell = controller.focusedCell();
    if (!cell) return {};
    const auto* session = controller.sessions().session(*cell);
    if (!session || !session->kind().target()) return {};
    return QString::fromStdString(session->kind().target()->displayName);
}

void MainWindow::showShellIntegration() {
    const QString name = focusedRemoteSessionName();
    if (name.isEmpty()) return;

    const int index = currentIndex();
    auto& controller = *tabs_[static_cast<size_t>(index)].controller;
    const auto cell = *controller.focusedCell();

    ShellIntegrationDialog dialog(name, [&controller, cell](const QString& text) {
        if (auto* session = controller.sessions().session(cell)) session->insertText(text);
    }, this);
    dialog.exec();
}

void MainWindow::toggleSidebar() { sidebar_->setVisible(!sidebar_->isVisible()); }

void MainWindow::connectToHost(const Uuid& hostID) {
    const int index = currentIndex();
    if (index < 0) return;

    auto& controller = *tabs_[static_cast<size_t>(index)].controller;
    const auto cell = controller.focusedCell();
    if (!cell) return;

    controller.connectHost(*cell, hostID);
    sidebar_->refresh();
}

void MainWindow::showFileBrowser(const Uuid& hostID) {
    const auto* host = hostStore_.find(hostID);
    if (!host) return;

    const auto endpoint = hostStore_.controlEndpoint(hostID);
    if (!endpoint) {
        const auto& reason = hostStore_.multiplexingError();
        QMessageBox::warning(
            this, "Fichiers — " + QString::fromStdString(host->name),
            reason ? QString::fromStdString(*reason) : "Fiche inutilisable pour un accès SFTP."
        );
        return;
    }

    // Fenêtre à part, comme côté macOS : on garde le terminal visible pendant qu'on déplace des
    // fichiers. Elle se détruit en se fermant, avec le service et le modèle qu'elle possède.
    auto* service = SFTPService::fromEndpoint(host->name, *endpoint).release();
    auto* model = new FileBrowserModel(*host, service);
    service->setParent(model);
    auto* browser = new FileBrowserWidget(model);
    model->setParent(browser);
    // Fermer la fenêtre détruit tout ce qu'elle possède : le modèle, puis le service, puis le
    // sous-système SFTP — donc le `ssh -s` qui tourne encore.
    browser->setAttribute(Qt::WA_DeleteOnClose);
    browser->show();
}

void MainWindow::renewControlMaster(const Uuid& hostID) {
    const auto endpoint = hostStore_.controlEndpoint(hostID);
    if (!endpoint) return;
    // Le canal ne capture que son endpoint : le détruire ici n'interrompt pas le `ssh` en vol.
    ControlChannel(*endpoint).disconnect();
}

void MainWindow::saveLayout() {
    const int index = currentIndex();
    if (index < 0) return;
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, "Enregistrer la disposition", "Nom :", QLineEdit::Normal, {}, &ok
    );
    if (!ok) return;
    layoutStore_.save(tabs_[static_cast<size_t>(index)].controller->layout(), name.toStdString());
}

void MainWindow::saveWorkspace() {
    const int index = currentIndex();
    if (index < 0) return;
    auto& tab = tabs_[static_cast<size_t>(index)];

    bool ok = false;
    const QString defaultName =
        tab.controller->currentWorkspace() ? QString::fromStdString(tab.controller->currentWorkspace()->name)
                                            : QStringLiteral("Workspace");
    const QString name = QInputDialog::getText(
        this, "Enregistrer le workspace", "Nom :", QLineEdit::Normal, defaultName, &ok
    );
    if (!ok || name.isEmpty()) return;

    const auto workspace = tab.controller->captureWorkspace(name, tab.controller->currentWorkspace());
    workspaceStore_.save(workspace);
    tab.controller->adopt(workspace);
    updateTabTitle(index);
}

void MainWindow::setupShortcuts() {
    const auto bind = [this](const QKeySequence& sequence, auto&& handler) {
        auto* shortcut = new QShortcut(sequence, this);
        shortcut->setContext(Qt::WindowShortcut);
        connect(shortcut, &QShortcut::activated, this, handler);
        return shortcut;
    };

    // Ctrl+Maj+N, Ctrl+Maj+S et Ctrl+Maj+Alt+S sont portés par leurs `QAction` du menu Fichier
    // (`setupMenu`) — les doubler ici créerait un raccourci ambigu pour Qt.

    bind(QKeySequence("Ctrl+Shift+D"), [this] {
        const int index = currentIndex();
        if (index < 0) return;
        auto& controller = *tabs_[static_cast<size_t>(index)].controller;
        if (const auto cell = controller.focusedCell()) controller.split(*cell, GridAxis::Columns);
    });
    bind(QKeySequence("Ctrl+Shift+Alt+D"), [this] {
        const int index = currentIndex();
        if (index < 0) return;
        auto& controller = *tabs_[static_cast<size_t>(index)].controller;
        if (const auto cell = controller.focusedCell()) controller.split(*cell, GridAxis::Rows);
    });
    bind(QKeySequence("Ctrl+Shift+Return"), [this] {
        const int index = currentIndex();
        if (index < 0) return;
        tabs_[static_cast<size_t>(index)].controller->toggleZoom();
    });
    bind(QKeySequence("Ctrl+Shift+W"), [this] {
        const int index = currentIndex();
        if (index < 0) return;
        auto& controller = *tabs_[static_cast<size_t>(index)].controller;
        if (const auto cell = controller.focusedCell()) controller.close(*cell);
    });
    bind(QKeySequence("Ctrl+Shift+Alt+Left"), [this] {
        const int index = currentIndex();
        if (index < 0) return;
        tabs_[static_cast<size_t>(index)].controller->moveFocus(GridDirection::Left);
    });
    bind(QKeySequence("Ctrl+Shift+Alt+Right"), [this] {
        const int index = currentIndex();
        if (index < 0) return;
        tabs_[static_cast<size_t>(index)].controller->moveFocus(GridDirection::Right);
    });
    bind(QKeySequence("Ctrl+Shift+Alt+Up"), [this] {
        const int index = currentIndex();
        if (index < 0) return;
        tabs_[static_cast<size_t>(index)].controller->moveFocus(GridDirection::Up);
    });
    bind(QKeySequence("Ctrl+Shift+Alt+Down"), [this] {
        const int index = currentIndex();
        if (index < 0) return;
        tabs_[static_cast<size_t>(index)].controller->moveFocus(GridDirection::Down);
    });
}

}  // namespace termix
