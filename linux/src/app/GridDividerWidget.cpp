#include "app/GridDividerWidget.hpp"

#include "app/GridMetrics.hpp"
#include "ui/Theme.hpp"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace termix {

GridDividerWidget::GridDividerWidget(GridController* controller, GridDivider divider, QWidget* parent)
    : QWidget(parent), controller_(controller), divider_(std::move(divider)) {
    setCursor(divider_.axis == GridAxis::Columns ? Qt::SizeHorCursor : Qt::SizeVerCursor);
    setMouseTracking(true);
}

void GridDividerWidget::updateGeometry(QSize containerSize) {
    containerSize_ = containerSize;
    const bool vertical = divider_.axis == GridAxis::Columns;

    const double crossTotal = vertical ? containerSize.height() : containerSize.width();
    const double length = std::max(0.0, divider_.crossExtent * crossTotal - GridMetrics::gutter * 2);

    const double alongTotal = vertical ? containerSize.width() : containerSize.height();
    const double centerAlong = divider_.position * alongTotal;
    const double centerCross = (divider_.crossStart + divider_.crossExtent / 2.0) * crossTotal;

    const int thickness = GridMetrics::dividerHitSize;
    const int width = vertical ? thickness : static_cast<int>(std::lround(length));
    const int height = vertical ? static_cast<int>(std::lround(length)) : thickness;
    const int centerX = static_cast<int>(std::lround(vertical ? centerAlong : centerCross));
    const int centerY = static_cast<int>(std::lround(vertical ? centerCross : centerAlong));

    setGeometry(centerX - width / 2, centerY - height / 2, width, height);
}

void GridDividerWidget::paintEvent(QPaintEvent*) {
    // Rien au repos : les bordures des panes délimitent déjà, un trait de plus dans la gouttière
    // ferait trois lignes côte à côte. L'affordance au repos, c'est le curseur de redimensionnement.
    if (!hovering_ && !baseline_) return;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    QColor accent = Theme::accent(palette());
    accent.setAlpha(baseline_ ? 200 : 120);
    painter.setPen(Qt::NoPen);
    painter.setBrush(accent);

    constexpr qreal thickness = 3;
    const bool vertical = divider_.axis == GridAxis::Columns;
    const QRectF pill = vertical ? QRectF((width() - thickness) / 2.0, 0, thickness, height())
                                 : QRectF(0, (height() - thickness) / 2.0, width(), thickness);
    painter.drawRoundedRect(pill, thickness / 2.0, thickness / 2.0);
}

void GridDividerWidget::enterEvent(QEnterEvent*) {
    hovering_ = true;
    update();
}

void GridDividerWidget::leaveEvent(QEvent*) {
    hovering_ = false;
    update();
}

void GridDividerWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    baseline_ = controller_->layout();
    dragStart_ = event->globalPosition().toPoint();
    update();
}

void GridDividerWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!baseline_) return;
    const bool vertical = divider_.axis == GridAxis::Columns;
    const QPoint travel = event->globalPosition().toPoint() - dragStart_;
    const double total = vertical ? containerSize_.width() : containerSize_.height();
    if (total <= 0) return;
    const double delta = (vertical ? travel.x() : travel.y()) / total;
    controller_->resize(
        divider_.axis, divider_.boundary, delta, GridMetrics::minimumExtent(divider_.axis, containerSize_),
        *baseline_
    );
}

void GridDividerWidget::mouseReleaseEvent(QMouseEvent*) {
    baseline_.reset();
    update();
}

}  // namespace termix
