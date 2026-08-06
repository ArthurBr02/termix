#pragma once

#include "app/GridController.hpp"
#include "grid/GridGeometry.hpp"

#include <QWidget>

#include <optional>

namespace termix {

/// Poignée de redimensionnement posée sur un segment de frontière.
///
/// Équivalent de `GridDividerView` côté macOS. Le déplacement rejoue le déplacement complet depuis
/// la disposition au moment où le glissement a commencé, plutôt que d'accumuler des deltas — ce que
/// `GridController::resize` attend déjà (voir `GridEngine::resize`), pour la même raison qu'en
/// Swift : accumuler dériverait la grille dès que l'écrêtage entre en jeu.
class GridDividerWidget : public QWidget {
    Q_OBJECT

public:
    GridDividerWidget(GridController* controller, GridDivider divider, QWidget* parent = nullptr);

    [[nodiscard]] const GridDivider& divider() const { return divider_; }
    void setDivider(GridDivider divider) { divider_ = std::move(divider); }
    void updateGeometry(QSize containerSize);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    GridController* controller_;
    GridDivider divider_;
    QSize containerSize_;
    bool hovering_ = false;
    std::optional<GridLayout> baseline_;
    QPoint dragStart_;
};

}  // namespace termix
