#include "ui/SidebarWidget.hpp"

#include "ssh/ControlChannelRunner.hpp"
#include "support/FuzzyMatch.hpp"
#include "ui/HostEditor.hpp"
#include "ui/Theme.hpp"

#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace termix {

namespace {

constexpr int kindRole = Qt::UserRole;
constexpr int idRole = Qt::UserRole + 1;
constexpr int sectionRole = Qt::UserRole + 2;

const QString uncategorized = QStringLiteral("Sans catégorie");

// Les magasins d'interface parlent `QString`, ceux du cœur `std::string` : les deux se retrouvent
// dans la section « Problèmes ».
std::string toStdString(const QString& text) { return text.toStdString(); }
std::string toStdString(const std::string& text) { return text; }

bool matches(const QString& query, const std::string& text) {
    if (query.isEmpty()) return true;
    return FuzzyMatch::score(query.toStdString(), text).has_value();
}

}  // namespace

SidebarWidget::SidebarWidget(
    HostStore& hosts, WorkspaceStore& workspaces, LayoutStore& layouts, PreferencesStore& preferences,
    QWidget* parent
)
    : QWidget(parent), hosts_(hosts), workspaces_(workspaces), layouts_(layouts), preferences_(preferences) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);

    search_ = new QLineEdit(this);
    search_->setPlaceholderText("Rechercher");
    search_->setClearButtonEnabled(true);
    layout->addWidget(search_);

    tree_ = new QTreeWidget(this);
    tree_->setHeaderHidden(true);
    tree_->setColumnCount(1);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(tree_, 1);

    auto* newHost = new QPushButton("+ Nouvel hôte", this);
    layout->addWidget(newHost);
    connect(newHost, &QPushButton::clicked, this, &SidebarWidget::addHost);

    connect(search_, &QLineEdit::textChanged, this, [this] { rebuild(); });
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, &SidebarWidget::showContextMenu);
    connect(tree_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) {
        if (const auto id = identifierOf(item, Kind::Host)) return void(emit connectRequested(*id));
        if (const auto id = identifierOf(item, Kind::Workspace)) return void(emit workspaceOpenRequested(*id));
        if (const auto id = identifierOf(item, Kind::Layout)) return void(emit layoutApplyRequested(*id));
    });

    // Le repli n'est retenu que quand l'utilisateur le décide : pendant une recherche, tout est
    // ouvert et cet état-là ne doit pas s'enregistrer.
    connect(tree_, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) {
        if (isSearching_) return;
        const auto section = item->data(0, sectionRole).toString().toStdString();
        if (!section.empty()) preferences_.setSectionCollapsed(section, false);
    });
    connect(tree_, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* item) {
        if (isSearching_) return;
        const auto section = item->data(0, sectionRole).toString().toStdString();
        if (!section.empty()) preferences_.setSectionCollapsed(section, true);
    });

    // Entrée est liée explicitement : `itemActivated` suit la convention de la plateforme, qui ne
    // retient pas toujours la touche Entrée, et se connecter au clavier n'est pas négociable.
    for (const auto key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto* activate = new QShortcut(QKeySequence(key), tree_);
        activate->setContext(Qt::WidgetWithChildrenShortcut);
        connect(activate, &QShortcut::activated, this, [this] {
            if (auto* item = tree_->currentItem()) emit tree_->itemActivated(item, 0);
        });
    }

    rebuild();
}

void SidebarWidget::refresh() { rebuild(); }

std::optional<Uuid> SidebarWidget::identifierOf(const QTreeWidgetItem* item, Kind kind) {
    if (!item) return std::nullopt;
    if (item->data(0, kindRole).toInt() != static_cast<int>(kind)) return std::nullopt;
    return Uuid::parse(item->data(0, idRole).toString().toStdString());
}

std::optional<Uuid> SidebarWidget::selectedHost() const {
    return identifierOf(tree_->currentItem(), Kind::Host);
}

bool SidebarWidget::isExpanded(const std::string& identifier) const {
    // Une recherche ouvre tout : un résultat caché dans une section repliée n'existe pas.
    return isSearching_ || !preferences_.isSectionCollapsed(identifier);
}

QTreeWidgetItem* SidebarWidget::addSection(const QString& title, const std::string& identifier) {
    auto* section = new QTreeWidgetItem(tree_);
    section->setText(0, title);
    section->setData(0, kindRole, static_cast<int>(Kind::Section));
    section->setData(0, sectionRole, QString::fromStdString(identifier));
    section->setFlags(section->flags() & ~Qt::ItemIsSelectable);

    QFont font = section->font(0);
    font.setBold(true);
    section->setFont(0, font);
    section->setForeground(0, Theme::captionText(palette()));
    return section;
}

void SidebarWidget::rebuild() {
    const auto previous = tree_->currentItem()
                              ? tree_->currentItem()->data(0, idRole).toString()
                              : QString();
    const QString query = search_->text().trimmed();
    isSearching_ = !query.isEmpty();

    tree_->clear();
    appendWorkspaces(query);
    appendHosts(query);
    appendLayouts(query);
    appendProblems();

    if (previous.isEmpty()) return;
    for (auto* item : tree_->findItems({}, Qt::MatchContains | Qt::MatchRecursive)) {
        if (item->data(0, idRole).toString() == previous) {
            tree_->setCurrentItem(item);
            return;
        }
    }
}

void SidebarWidget::appendWorkspaces(const QString& query) {
    auto* section = addSection("Workspaces", "workspaces");
    section->setExpanded(isExpanded("workspaces"));

    if (workspaces_.workspaces().empty()) {
        auto* empty = new QTreeWidgetItem(section);
        empty->setText(0, "Aucun workspace. Ctrl+Maj+Alt+S pour enregistrer celui-ci.");
        // La colonne est étroite et le texte s'élide : l'infobulle le rend lisible en entier.
        empty->setToolTip(0, empty->text(0));
        empty->setFlags(Qt::NoItemFlags);
        return;
    }

    for (const auto& workspace : workspaces_.workspaces()) {
        if (!matches(query, workspace.name)) continue;
        auto* item = new QTreeWidgetItem(section);
        item->setText(0, QString::fromStdString(workspace.name));
        item->setData(0, kindRole, static_cast<int>(Kind::Workspace));
        item->setData(0, idRole, QString::fromStdString(workspace.id.string()));

        // Un workspace qui référence un hôte disparu se rouvrira en partie orphelin : autant le
        // dire avant, pas après.
        int missing = 0;
        for (const auto& hostID : workspace.referencedHostIDs()) {
            if (!hosts_.find(hostID)) ++missing;
        }
        if (missing > 0) {
            item->setText(0, item->text(0) + QString("  (%1 hôte(s) introuvable(s))").arg(missing));
            item->setForeground(0, Theme::noticeColors(palette(), Theme::Severity::Warning).text);
        }
    }
}

void SidebarWidget::appendHosts(const QString& query) {
    auto* section = addSection("Hôtes", "hosts");
    section->setExpanded(isExpanded("hosts"));

    if (hosts_.hosts().empty()) {
        auto* empty = new QTreeWidgetItem(section);
        empty->setText(0, "Aucun hôte. Utilisez « + » pour en créer un.");
        empty->setToolTip(0, empty->text(0));
        empty->setFlags(Qt::NoItemFlags);
        return;
    }

    std::vector<TermixHost> visible;
    for (const auto& host : hosts_.hosts()) {
        if (matches(query, host.name) || matches(query, host.hostName)) visible.push_back(host);
    }

    const auto addHostItem = [](QTreeWidgetItem* parent, const TermixHost& host) {
        auto* item = new QTreeWidgetItem(parent);
        item->setText(0, QString::fromStdString(host.name));
        item->setToolTip(0, QString::fromStdString(host.subtitle()));
        item->setData(0, kindRole, static_cast<int>(Kind::Host));
        item->setData(0, idRole, QString::fromStdString(host.id.string()));
        if (host.isProduction) {
            auto font = item->font(0);
            font.setBold(true);
            item->setFont(0, font);
        }
    };

    const auto categories = hosts_.categories();
    if (categories.empty()) {
        for (const auto& host : visible) addHostItem(section, host);
        return;
    }

    // Un groupe par catégorie, replié séparément — d'où l'identifiant `hosts:<nom>`, comme macOS.
    for (const auto& category : categories) {
        std::vector<TermixHost> members;
        for (const auto& host : visible) {
            if (host.category && *host.category == category) members.push_back(host);
        }
        if (members.empty()) continue;

        auto* group = new QTreeWidgetItem(section);
        group->setText(0, QString::fromStdString(category));
        group->setData(0, kindRole, static_cast<int>(Kind::Section));
        group->setData(0, sectionRole, QString::fromStdString("hosts:" + category));
        group->setFlags(group->flags() & ~Qt::ItemIsSelectable);
        for (const auto& host : members) addHostItem(group, host);
        group->setExpanded(isExpanded("hosts:" + category));
    }

    std::vector<TermixHost> loose;
    for (const auto& host : visible) {
        if (!host.category) loose.push_back(host);
    }
    if (loose.empty()) return;

    auto* group = new QTreeWidgetItem(section);
    group->setText(0, uncategorized);
    group->setData(0, kindRole, static_cast<int>(Kind::Section));
    group->setData(0, sectionRole, QStringLiteral("hosts:#sans"));
    group->setFlags(group->flags() & ~Qt::ItemIsSelectable);
    for (const auto& host : loose) addHostItem(group, host);
    group->setExpanded(isExpanded("hosts:#sans"));
}

void SidebarWidget::appendLayouts(const QString& query) {
    auto* section = addSection("Dispositions", "layouts");
    section->setExpanded(isExpanded("layouts"));

    if (layouts_.layouts().empty()) {
        auto* empty = new QTreeWidgetItem(section);
        empty->setText(0, "Aucune disposition enregistrée");
        empty->setToolTip(0, empty->text(0));
        empty->setFlags(Qt::NoItemFlags);
        return;
    }

    for (const auto& layout : layouts_.layouts()) {
        if (!matches(query, layout.name)) continue;
        auto* item = new QTreeWidgetItem(section);
        item->setText(0, QString("%1 — %2 panes")
                             .arg(QString::fromStdString(layout.name))
                             .arg(layout.cells.size()));
        item->setData(0, kindRole, static_cast<int>(Kind::Layout));
        item->setData(0, idRole, QString::fromStdString(layout.id.string()));
    }
}

void SidebarWidget::appendProblems() {
    std::vector<std::string> messages;
    const auto collect = [&messages](const auto& source) {
        if (source) messages.push_back(toStdString(*source));
    };
    collect(hosts_.lastError());
    collect(hosts_.multiplexingError());
    collect(workspaces_.lastError());
    collect(layouts_.lastError());
    collect(preferences_.lastError());
    if (messages.empty()) return;

    auto* section = addSection("Problèmes", "problems");
    section->setExpanded(true);
    for (const auto& message : messages) {
        auto* item = new QTreeWidgetItem(section);
        // Un message d'erreur tronqué ne sert à rien : c'est justement le texte qu'il faut lire
        // en entier.
        item->setText(0, QString::fromStdString(message));
        item->setToolTip(0, QString::fromStdString(message));
        item->setForeground(0, Theme::noticeColors(palette(), Theme::Severity::Warning).text);
        item->setData(0, kindRole, static_cast<int>(Kind::Problem));
    }
}

// MARK: - Actions

void SidebarWidget::save(const TermixHost& host) {
    if (hosts_.save(host)) emit controlMasterRenewalRequired(host.id);
    rebuild();
}

void SidebarWidget::addHost() {
    HostEditor editor(hosts_, std::nullopt, this);
    if (editor.exec() != QDialog::Accepted) return;
    save(editor.host());
}

void SidebarWidget::editHost(const Uuid& hostID) {
    const auto* existing = hosts_.find(hostID);
    if (!existing) return;
    HostEditor editor(hosts_, *existing, this);
    if (editor.exec() != QDialog::Accepted) return;
    save(editor.host());
}

void SidebarWidget::removeHost(const Uuid& hostID) {
    const auto* host = hosts_.find(hostID);
    if (!host) return;

    QMessageBox confirmation(this);
    confirmation.setWindowTitle("Supprimer l'hôte");
    confirmation.setText(
        QString("Supprimer « %1 » ? Les sessions ouvertes vers cet hôte ne sont pas coupées.")
            .arg(QString::fromStdString(host->name))
    );
    auto* cancel = confirmation.addButton("Annuler", QMessageBox::RejectRole);
    auto* remove = confirmation.addButton("Supprimer", QMessageBox::DestructiveRole);
    confirmation.setDefaultButton(cancel);
    confirmation.exec();
    if (confirmation.clickedButton() != remove) return;

    hosts_.remove(hostID);
    rebuild();
}

void SidebarWidget::testControlChannel(const Uuid& hostID) {
    const auto* host = hosts_.find(hostID);
    if (!host) return;
    const QString name = QString::fromStdString(host->name);

    const auto endpoint = hosts_.controlEndpoint(hostID);
    if (!endpoint) {
        const auto& reason = hosts_.multiplexingError();
        QMessageBox::warning(
            this, "Canal de contrôle — " + name,
            reason ? QString::fromStdString(*reason) : "Fiche inutilisable pour un canal de contrôle."
        );
        return;
    }

    // Le canal ne capture que son endpoint : le laisser mourir ici n'interrompt pas le `ssh` en vol.
    ControlChannel(*endpoint).run("uname -sr; uptime", [this, name](auto result) {
        const QString message = result.ok() ? QString::fromStdString(result.value().text()).trimmed()
                                            : QString::fromStdString(result.error().message());
        QMessageBox::information(this, "Canal de contrôle — " + name, message);
    });
}

void SidebarWidget::showContextMenu(const QPoint& position) {
    auto* item = tree_->itemAt(position);
    if (!item) return;

    QMenu menu(this);

    if (const auto id = identifierOf(item, Kind::Host)) {
        const auto* host = hosts_.find(*id);
        if (!host) return;
        const Uuid hostID = *id;

        menu.addAction("Ouvrir dans ce pane", this, [this, hostID] { emit connectRequested(hostID); });
        menu.addAction("Ouvrir dans un nouveau pane", this, [this, hostID] {
            emit connectInNewPaneRequested(hostID);
        });
        menu.addSeparator();
        menu.addAction("Explorer les fichiers…", this, [this, hostID] { emit fileBrowserRequested(hostID); });
        menu.addAction("Tester le canal de contrôle", this, [this, hostID] { testControlChannel(hostID); });
        menu.addSeparator();
        menu.addAction("Modifier…", this, [this, hostID] { editHost(hostID); });

        auto* categoryMenu = menu.addMenu("Catégorie");
        auto* none = categoryMenu->addAction("Aucune", this, [this, hostID] {
            hosts_.setCategory(std::nullopt, hostID);
            rebuild();
        });
        none->setCheckable(true);
        none->setChecked(!host->category);

        for (const auto& category : hosts_.categories()) {
            auto* action = categoryMenu->addAction(
                QString::fromStdString(category), this, [this, hostID, category] {
                    hosts_.setCategory(category, hostID);
                    rebuild();
                }
            );
            action->setCheckable(true);
            action->setChecked(host->category && *host->category == category);
        }
        categoryMenu->addSeparator();
        categoryMenu->addAction("Nouvelle catégorie…", this, [this, hostID] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, "Catégorie", "Nom :", QLineEdit::Normal, {}, &ok);
            if (!ok) return;
            hosts_.setCategory(name.toStdString(), hostID);
            rebuild();
        });

        auto* production = menu.addAction("Serveur de production", this, [this, hostID, host] {
            hosts_.setProduction(!host->isProduction, hostID);
            rebuild();
        });
        production->setCheckable(true);
        production->setChecked(host->isProduction);

        menu.addSeparator();
        menu.addAction("Supprimer…", this, [this, hostID] { removeHost(hostID); });

    } else if (const auto workspaceID = identifierOf(item, Kind::Workspace)) {
        const Uuid id = *workspaceID;
        menu.addAction("Ouvrir ici", this, [this, id] { emit workspaceOpenRequested(id); });
        menu.addAction("Ouvrir dans un onglet", this, [this, id] { emit workspaceOpenInTabRequested(id); });
        menu.addSeparator();
        menu.addAction("Remplacer par la fenêtre actuelle", this, [this, id] {
            emit workspaceReplaceRequested(id);
        });
        menu.addAction("Renommer…", this, [this, id] {
            const auto* workspace = workspaces_.find(id);
            if (!workspace) return;
            bool ok = false;
            const QString name = QInputDialog::getText(
                this, "Renommer le workspace", "Nom :", QLineEdit::Normal,
                QString::fromStdString(workspace->name), &ok
            );
            if (!ok || name.trimmed().isEmpty()) return;
            workspaces_.rename(id, name.trimmed().toStdString());
            rebuild();
        });
        menu.addSeparator();
        menu.addAction("Supprimer", this, [this, id] {
            workspaces_.remove(id);
            rebuild();
        });

    } else if (const auto layoutID = identifierOf(item, Kind::Layout)) {
        const Uuid id = *layoutID;
        menu.addAction("Appliquer", this, [this, id] { emit layoutApplyRequested(id); });
        menu.addAction("Renommer…", this, [this, id] {
            bool ok = false;
            const QString name =
                QInputDialog::getText(this, "Renommer la disposition", "Nom :", QLineEdit::Normal, {}, &ok);
            if (!ok || name.trimmed().isEmpty()) return;
            layouts_.rename(id, name.trimmed().toStdString());
            rebuild();
        });
        menu.addSeparator();
        menu.addAction("Supprimer", this, [this, id] {
            layouts_.remove(id);
            rebuild();
        });
    } else {
        menu.addAction("Nouvel hôte…", this, &SidebarWidget::addHost);
    }

    menu.exec(tree_->viewport()->mapToGlobal(position));
}

}  // namespace termix
