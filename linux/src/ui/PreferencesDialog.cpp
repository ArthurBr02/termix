#include "ui/PreferencesDialog.hpp"

#include "ssh/HostStore.hpp"
#include "support/PreferencesStore.hpp"
#include "ui/Theme.hpp"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace termix {

PreferencesDialog::PreferencesDialog(HostStore& store, PreferencesStore& preferences, QWidget* parent)
    : QDialog(parent), store_(store), preferences_(preferences) {
    setWindowTitle("Réglages");
    resize(520, 420);

    auto* layout = new QVBoxLayout(this);
    auto* tabs = new QTabWidget(this);
    tabs->addTab(buildKeyboardPage(), "Clavier");
    tabs->addTab(buildCategoriesPage(), "Catégories");
    layout->addWidget(tabs);

    auto* buttons = new QDialogButtonBox(this);
    buttons->addButton("Fermer", QDialogButtonBox::RejectRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
    layout->addWidget(buttons);

    refreshCategories();
}

QWidget* PreferencesDialog::buildKeyboardPage() {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setSpacing(10);

    auto* toggle = new QCheckBox("Utiliser Alt comme touche Meta", page);
    toggle->setChecked(preferences_.optionAsMeta());
    layout->addWidget(toggle);

    auto* explanation = new QLabel(
        "Activé, Alt préfixe la frappe d'un ESC : c'est ce qu'attendent les raccourcis Alt de "
        "readline, de tmux et d'Emacs.\n\n"
        "Désactivé, le caractère composé par la disposition clavier part seul.",
        page
    );
    explanation->setWordWrap(true);
    QPalette explanationPalette = explanation->palette();
    explanationPalette.setColor(QPalette::WindowText, Theme::captionText(palette()));
    explanation->setPalette(explanationPalette);
    layout->addWidget(explanation);
    layout->addStretch();

    connect(toggle, &QCheckBox::toggled, this, [this](bool enabled) {
        preferences_.setOptionAsMeta(enabled);
        emit optionAsMetaChanged(enabled);
    });

    return page;
}

QWidget* PreferencesDialog::buildCategoriesPage() {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setSpacing(10);

    auto* explanation = new QLabel(
        "Une catégorie n'existe qu'à travers les hôtes qui la portent : elle apparaît quand vous en "
        "rangez un, et disparaît quand le dernier la quitte.",
        page
    );
    explanation->setWordWrap(true);
    QPalette explanationPalette = explanation->palette();
    explanationPalette.setColor(QPalette::WindowText, Theme::captionText(palette()));
    explanation->setPalette(explanationPalette);
    layout->addWidget(explanation);

    categories_ = new QListWidget(page);
    categories_->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(categories_, 1);

    auto* row = new QHBoxLayout;
    rename_ = new QPushButton("Renommer…", page);
    dissolve_ = new QPushButton("Dissoudre", page);
    row->addWidget(rename_);
    row->addWidget(dissolve_);
    row->addStretch();
    looseCount_ = new QLabel(page);
    looseCount_->setFont(Theme::captionFont(looseCount_->font()));
    QPalette countPalette = looseCount_->palette();
    countPalette.setColor(QPalette::WindowText, Theme::captionText(palette()));
    looseCount_->setPalette(countPalette);
    row->addWidget(looseCount_);
    layout->addLayout(row);

    connect(rename_, &QPushButton::clicked, this, &PreferencesDialog::renameSelected);
    connect(dissolve_, &QPushButton::clicked, this, &PreferencesDialog::dissolveSelected);
    connect(categories_, &QListWidget::itemSelectionChanged, this, [this] {
        const bool hasSelection = !selectedCategory().isEmpty();
        rename_->setEnabled(hasSelection);
        dissolve_->setEnabled(hasSelection);
    });
    connect(categories_, &QListWidget::customContextMenuRequested, this, [this](const QPoint& position) {
        if (selectedCategory().isEmpty()) return;
        QMenu menu(this);
        menu.addAction("Renommer…", this, &PreferencesDialog::renameSelected);
        menu.addAction("Dissoudre", this, &PreferencesDialog::dissolveSelected);
        menu.exec(categories_->viewport()->mapToGlobal(position));
    });

    return page;
}

QString PreferencesDialog::selectedCategory() const {
    const auto* item = categories_->currentItem();
    if (!item) return {};
    return item->data(Qt::UserRole).toString();
}

void PreferencesDialog::refreshCategories() {
    const QString previous = selectedCategory();
    categories_->clear();

    for (const auto& category : store_.categories()) {
        const auto name = QString::fromStdString(category);
        const auto count = store_.hostsIn(category).size();
        auto* item = new QListWidgetItem(name + "   —   " + QString::number(count) + " hôte(s)", categories_);
        item->setData(Qt::UserRole, name);
        if (name == previous) categories_->setCurrentItem(item);
    }

    if (categories_->count() == 0) {
        auto* empty = new QListWidgetItem("Aucune catégorie.", categories_);
        empty->setFlags(Qt::NoItemFlags);
    }

    looseCount_->setText(QString::number(store_.hostsIn(std::nullopt).size()) + " hôte(s) sans catégorie");
    const bool hasSelection = !selectedCategory().isEmpty();
    rename_->setEnabled(hasSelection);
    dissolve_->setEnabled(hasSelection);
}

void PreferencesDialog::renameSelected() {
    const QString category = selectedCategory();
    if (category.isEmpty()) return;

    bool ok = false;
    const QString name = QInputDialog::getText(
        this, "Renommer la catégorie", "Nom :", QLineEdit::Normal, category, &ok
    );
    if (!ok) return;

    store_.renameCategory(category.toStdString(), name.toStdString());
    refreshCategories();
    emit categoriesChanged();
}

void PreferencesDialog::dissolveSelected() {
    const QString category = selectedCategory();
    if (category.isEmpty()) return;

    const auto count = store_.hostsIn(category.toStdString()).size();
    QMessageBox confirmation(this);
    confirmation.setWindowTitle("Dissoudre « " + category + " » ?");
    confirmation.setText(
        "Les " + QString::number(count) +
        " hôte(s) du groupe passent dans « Sans catégorie ». Aucune fiche n'est supprimée."
    );
    auto* cancel = confirmation.addButton("Annuler", QMessageBox::RejectRole);
    auto* dissolve = confirmation.addButton("Dissoudre", QMessageBox::DestructiveRole);
    confirmation.setDefaultButton(cancel);
    confirmation.exec();
    if (confirmation.clickedButton() != dissolve) return;

    store_.clearCategory(category.toStdString());
    refreshCategories();
    emit categoriesChanged();
}

}  // namespace termix
