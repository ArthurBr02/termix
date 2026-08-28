#include "ui/SidebarWidget.hpp"

#include "ssh/ControlChannelRunner.hpp"
#include "ssh/HostStore.hpp"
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

constexpr int hostIDRole = Qt::UserRole;

/// Catégorie affichée en dernier, pour les hôtes qui n'en portent aucune.
const QString uncategorized = QStringLiteral("Sans catégorie");

bool matches(const QString& query, const TermixHost& host) {
    if (query.isEmpty()) return true;
    const auto needle = query.toStdString();
    return FuzzyMatch::score(needle, host.name).has_value() ||
           FuzzyMatch::score(needle, host.hostName).has_value();
}

}  // namespace

SidebarWidget::SidebarWidget(HostStore& store, QWidget* parent) : QWidget(parent), store_(store) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);

    search_ = new QLineEdit(this);
    search_->setPlaceholderText("Rechercher un hôte");
    search_->setClearButtonEnabled(true);
    layout->addWidget(search_);

    tree_ = new QTreeWidget(this);
    tree_->setHeaderHidden(true);
    tree_->setColumnCount(1);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(tree_, 1);

    connect(search_, &QLineEdit::textChanged, this, [this] { rebuild(); });
    connect(tree_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) {
        if (const auto id = hostOf(item)) emit connectRequested(*id);
    });
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, &SidebarWidget::showContextMenu);

    // Entrée est liée explicitement : `itemActivated` suit la convention de la plateforme, qui ne
    // retient pas toujours la touche Entrée, et se connecter au clavier n'est pas négociable.
    for (const auto key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto* activate = new QShortcut(QKeySequence(key), tree_);
        activate->setContext(Qt::WidgetWithChildrenShortcut);
        connect(activate, &QShortcut::activated, this, [this] {
            if (const auto id = selectedHost()) emit connectRequested(*id);
        });
    }

    rebuild();
}

void SidebarWidget::refresh() { rebuild(); }

std::optional<Uuid> SidebarWidget::hostOf(const QTreeWidgetItem* item) {
    if (!item) return std::nullopt;
    const auto data = item->data(0, hostIDRole);
    if (!data.isValid()) return std::nullopt;
    return Uuid::parse(data.toString().toStdString());
}

std::optional<Uuid> SidebarWidget::selectedHost() const { return hostOf(tree_->currentItem()); }

void SidebarWidget::rebuild() {
    const auto previous = selectedHost();
    const QString query = search_->text().trimmed();

    tree_->clear();

    std::vector<TermixHost> visible;
    for (const auto& host : store_.hosts()) {
        if (matches(query, host)) visible.push_back(host);
    }

    const auto addHostItem = [this](QTreeWidgetItem* parent, const TermixHost& host) {
        auto* item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree_);
        item->setText(0, QString::fromStdString(host.name));
        item->setToolTip(0, QString::fromStdString(host.subtitle()));
        item->setData(0, hostIDRole, QString::fromStdString(host.id.string()));
        if (host.isProduction) {
            // Le marquage complet (bordure et en-tête rouges du pane) arrive avec la session ; ici
            // il faut au moins que la fiche se distingue avant qu'on clique dessus.
            auto font = item->font(0);
            font.setBold(true);
            item->setFont(0, font);
        }
        return item;
    };

    const auto categories = store_.categories();
    if (categories.empty()) {
        for (const auto& host : visible) addHostItem(nullptr, host);
    } else {
        for (const auto& category : categories) {
            std::vector<TermixHost> members;
            for (const auto& host : visible) {
                if (host.category && *host.category == category) members.push_back(host);
            }
            if (members.empty()) continue;
            auto* group = new QTreeWidgetItem(tree_);
            group->setText(0, QString::fromStdString(category));
            group->setFlags(group->flags() & ~Qt::ItemIsSelectable);
            for (const auto& host : members) addHostItem(group, host);
        }

        std::vector<TermixHost> loose;
        for (const auto& host : visible) {
            if (!host.category) loose.push_back(host);
        }
        if (!loose.empty()) {
            auto* group = new QTreeWidgetItem(tree_);
            group->setText(0, uncategorized);
            group->setFlags(group->flags() & ~Qt::ItemIsSelectable);
            for (const auto& host : loose) addHostItem(group, host);
        }
    }

    tree_->expandAll();

    if (!previous) return;
    for (auto* item : tree_->findItems({}, Qt::MatchContains | Qt::MatchRecursive)) {
        if (hostOf(item) == previous) {
            tree_->setCurrentItem(item);
            return;
        }
    }
}

void SidebarWidget::save(const TermixHost& host) {
    if (store_.save(host)) emit controlMasterRenewalRequired(host.id);
    rebuild();
}

void SidebarWidget::addHost() {
    HostEditor editor(store_, std::nullopt, this);
    if (editor.exec() != QDialog::Accepted) return;
    save(editor.host());
}

void SidebarWidget::editHost(const Uuid& hostID) {
    const auto* existing = store_.find(hostID);
    if (!existing) return;
    HostEditor editor(store_, *existing, this);
    if (editor.exec() != QDialog::Accepted) return;
    save(editor.host());
}

void SidebarWidget::removeHost(const Uuid& hostID) {
    const auto* host = store_.find(hostID);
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

    store_.remove(hostID);
    rebuild();
}

void SidebarWidget::testControlChannel(const Uuid& hostID) {
    const auto* host = store_.find(hostID);
    if (!host) return;
    const QString name = QString::fromStdString(host->name);

    const auto endpoint = store_.controlEndpoint(hostID);
    if (!endpoint) {
        const auto& reason = store_.multiplexingError();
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
    const auto hostID = hostOf(item);

    QMenu menu(this);
    menu.addAction("Nouvel hôte…", this, &SidebarWidget::addHost);

    if (hostID) {
        const auto* host = store_.find(*hostID);
        if (!host) return;
        const Uuid id = *hostID;

        menu.addSeparator();
        menu.addAction("Ouvrir dans ce pane", this, [this, id] { emit connectRequested(id); });
        menu.addAction("Ouvrir dans un nouveau pane", this, [this, id] {
            emit connectInNewPaneRequested(id);
        });
        menu.addSeparator();
        menu.addAction("Explorer les fichiers…", this, [this, id] { emit fileBrowserRequested(id); });
        menu.addAction("Tester le canal de contrôle", this, [this, id] { testControlChannel(id); });
        menu.addSeparator();
        menu.addAction("Modifier…", this, [this, id] { editHost(id); });

        auto* categoryMenu = menu.addMenu("Catégorie");
        auto* none = categoryMenu->addAction("Aucune", this, [this, id] {
            store_.setCategory(std::nullopt, id);
            rebuild();
        });
        none->setCheckable(true);
        none->setChecked(!host->category);

        for (const auto& category : store_.categories()) {
            auto* action = categoryMenu->addAction(QString::fromStdString(category), this, [this, id, category] {
                store_.setCategory(category, id);
                rebuild();
            });
            action->setCheckable(true);
            action->setChecked(host->category && *host->category == category);
        }
        categoryMenu->addSeparator();
        categoryMenu->addAction("Nouvelle catégorie…", this, [this, id] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, "Catégorie", "Nom :", QLineEdit::Normal, {}, &ok);
            if (!ok) return;
            store_.setCategory(name.toStdString(), id);
            rebuild();
        });

        auto* production = menu.addAction("Serveur de production", this, [this, id, host] {
            store_.setProduction(!host->isProduction, id);
            rebuild();
        });
        production->setCheckable(true);
        production->setChecked(host->isProduction);

        menu.addSeparator();
        menu.addAction("Supprimer…", this, [this, id] { removeHost(id); });
    }

    menu.exec(tree_->viewport()->mapToGlobal(position));
}

}  // namespace termix
