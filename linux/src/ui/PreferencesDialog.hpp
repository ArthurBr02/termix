#pragma once

#include <QDialog>

class QLabel;
class QListWidget;
class QPushButton;

namespace termix {

class HostStore;

/// Les réglages de l'application.
///
/// Une seule page pour l'instant — les catégories d'hôtes. Les préférences de terminal et
/// `DangerGuard` la rejoindront à leur jalon, d'où l'onglet dès maintenant.
class PreferencesDialog : public QDialog {
    Q_OBJECT

public:
    PreferencesDialog(HostStore& store, QWidget* parent = nullptr);

signals:
    /// Les catégories ont bougé : la sidebar doit se redessiner.
    void categoriesChanged();

private:
    [[nodiscard]] QWidget* buildCategoriesPage();
    void refreshCategories();
    void renameSelected();
    void dissolveSelected();
    [[nodiscard]] QString selectedCategory() const;

    HostStore& store_;
    QListWidget* categories_ = nullptr;
    QLabel* looseCount_ = nullptr;
    QPushButton* rename_ = nullptr;
    QPushButton* dissolve_ = nullptr;
};

}  // namespace termix
