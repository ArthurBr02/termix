#pragma once

#include "app/GridController.hpp"
#include "app/GridDividerWidget.hpp"
#include "app/PaneWidget.hpp"

#include <QWidget>

#include <string>
#include <unordered_map>

namespace termix {

/// Rendu de la grille : les panes à leur place, et les séparateurs déplaçables entre eux.
///
/// Équivalent de `GridView` côté macOS. Les `PaneWidget`/`GridDividerWidget` sont réutilisés d'un
/// relayout à l'autre plutôt que reconstruits — SwiftUI le fait implicitement via l'identité de vue
/// (`ForEach`), Qt ne l'offre pas gratuitement.
class GridWidget : public QWidget {
    Q_OBJECT

public:
    explicit GridWidget(GridController* controller, QWidget* parent = nullptr);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void relayout();
    void rebuildPanes();
    void rebuildDividers();
    [[nodiscard]] QRect frameOf(const GridCell& cell) const;

    GridController* controller_;
    std::unordered_map<Uuid, PaneWidget*> panes_;
    std::unordered_map<std::string, GridDividerWidget*> dividers_;
};

}  // namespace termix
