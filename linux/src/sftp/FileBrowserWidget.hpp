#pragma once

#include "sftp/FileBrowserModel.hpp"

#include <QWidget>

#include <optional>
#include <string>

class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace termix {

class IconButton;

/// Le navigateur de fichiers : le disque local à gauche, l'hôte à droite, les transferts en bas.
///
/// Deux volets de même nature plutôt qu'un explorateur distant seul : c'est ce qui rend le sens du
/// transfert évident, et ce qui permet de déposer depuis le gestionnaire de fichiers du bureau.
class FileBrowserWidget : public QWidget {
    Q_OBJECT

public:
    explicit FileBrowserWidget(FileBrowserModel* model, QWidget* parent = nullptr);

private:
    /// Un volet : son chemin, son bouton de remontée, sa liste.
    struct Pane {
        QWidget* root = nullptr;
        QLabel* path = nullptr;
        QTreeWidget* list = nullptr;
    };

    [[nodiscard]] Pane buildPane(const QString& title, bool remote);
    [[nodiscard]] QWidget* buildTransfers();
    [[nodiscard]] QWidget* buildEditSessions();

    void refreshLocal();
    void refreshRemote();
    void refreshTransfers();
    void refreshEditSessions();

    void showLocalMenu(const QPoint& position);
    void showRemoteMenu(const QPoint& position);
    void sendSelection();
    void receiveSelection();

    [[nodiscard]] std::vector<FileBrowserModel::LocalEntry> selectedLocal() const;
    [[nodiscard]] std::vector<SFTPService::Entry> selectedRemote() const;

    FileBrowserModel* model_;
    Pane local_;
    Pane remote_;

    QLabel* error_ = nullptr;
    QWidget* transfers_ = nullptr;
    QTreeWidget* transferList_ = nullptr;
    QPushButton* clearCompleted_ = nullptr;
    QWidget* editSessions_ = nullptr;
    QWidget* editList_ = nullptr;
};

}  // namespace termix
