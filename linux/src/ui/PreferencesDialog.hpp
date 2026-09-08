#pragma once

#include <QDialog>

class QLabel;
class QListWidget;
class QPushButton;

namespace termix {

class HostStore;
class PreferencesStore;

/// Les réglages de l'application.
///
/// Le clavier et les catégories d'hôtes pour l'instant ; `DangerGuard` les rejoindra à son jalon.
class PreferencesDialog : public QDialog {
    Q_OBJECT

public:
    PreferencesDialog(HostStore& store, PreferencesStore& preferences, QWidget* parent = nullptr);

signals:
    /// Les catégories ont bougé : la sidebar doit se redessiner.
    void categoriesChanged();
    /// Le comportement d'Alt a changé : les terminaux ouverts doivent le prendre en compte.
    void optionAsMetaChanged(bool enabled);

private:
    [[nodiscard]] QWidget* buildKeyboardPage();
    [[nodiscard]] QWidget* buildCategoriesPage();
    void refreshCategories();
    void renameSelected();
    void dissolveSelected();
    [[nodiscard]] QString selectedCategory() const;

    HostStore& store_;
    PreferencesStore& preferences_;
    QListWidget* categories_ = nullptr;
    QLabel* looseCount_ = nullptr;
    QPushButton* rename_ = nullptr;
    QPushButton* dissolve_ = nullptr;
};

}  // namespace termix
