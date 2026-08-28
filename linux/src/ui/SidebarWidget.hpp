#pragma once

#include "ssh/TermixHost.hpp"
#include "support/Uuid.hpp"

#include <QWidget>

#include <optional>

class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;

namespace termix {

class HostStore;

/// La liste des hôtes, groupée par catégorie.
///
/// Aucune catégorie n'existe en dehors des hôtes qui la portent : la liste redevient plate d'elle-
/// même quand la dernière est vidée.
class SidebarWidget : public QWidget {
    Q_OBJECT

public:
    SidebarWidget(HostStore& store, QWidget* parent = nullptr);

    void refresh();

signals:
    /// L'utilisateur veut ouvrir une session vers cet hôte dans le pane courant.
    void connectRequested(const Uuid& hostID);
    /// Même chose, mais en scindant d'abord le pane courant.
    void connectInNewPaneRequested(const Uuid& hostID);
    /// Une modification impose de renouveler le maître de multiplexage de cet hôte.
    void controlMasterRenewalRequired(const Uuid& hostID);
    /// Ouvrir le navigateur de fichiers de cet hôte.
    void fileBrowserRequested(const Uuid& hostID);

public slots:
    void addHost();

public:
    /// L'hôte sélectionné, pour les commandes de menu qui agissent dessus.
    [[nodiscard]] std::optional<Uuid> selectedHost() const;

private:
    void rebuild();
    void showContextMenu(const QPoint& position);
    void editHost(const Uuid& hostID);
    void removeHost(const Uuid& hostID);
    void testControlChannel(const Uuid& hostID);
    void save(const TermixHost& host);
    [[nodiscard]] static std::optional<Uuid> hostOf(const QTreeWidgetItem* item);

    HostStore& store_;
    QLineEdit* search_ = nullptr;
    QTreeWidget* tree_ = nullptr;
};

}  // namespace termix
