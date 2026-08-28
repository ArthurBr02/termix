#include "app/GridWidget.hpp"

#include "app/GridMetrics.hpp"
#include "ui/Theme.hpp"

#include <QPainter>
#include <QResizeEvent>

#include <cmath>

namespace termix {

GridWidget::GridWidget(GridController* controller, QWidget* parent) : QWidget(parent), controller_(controller) {
    connect(controller_, &GridController::layoutChanged, this, &GridWidget::relayout);
    connect(controller_, &GridController::focusChanged, this, &GridWidget::relayout);
    connect(controller_, &GridController::zoomChanged, this, &GridWidget::relayout);
    connect(controller_, &GridController::sessionsChanged, this, &GridWidget::relayout);
    relayout();
}

void GridWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    relayout();
}

void GridWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), Theme::gridBackground(palette()));
}

QRect GridWidget::frameOf(const GridCell& cell) const {
    if (controller_->isZoomed()) return rect();

    const auto fraction = controller_->layout().fractionalFrame(cell);
    const QSize size = this->size();
    const int gutterHalf = GridMetrics::gutter / 2;
    const int x = static_cast<int>(std::lround(fraction.x * size.width())) + gutterHalf;
    const int y = static_cast<int>(std::lround(fraction.y * size.height())) + gutterHalf;
    const int w = std::max(0, static_cast<int>(std::lround(fraction.width * size.width())) - GridMetrics::gutter);
    const int h = std::max(0, static_cast<int>(std::lround(fraction.height * size.height())) - GridMetrics::gutter);
    return QRect(x, y, w, h);
}

void GridWidget::rebuildPanes() {
    std::vector<Uuid> stale;
    for (const auto& [id, pane] : panes_) {
        if (!controller_->layout().find(id)) stale.push_back(id);
    }
    for (const auto& id : stale) {
        delete panes_.at(id);
        panes_.erase(id);
    }

    for (const auto& cell : controller_->layout().cells) {
        if (panes_.contains(cell.id)) continue;
        panes_[cell.id] = new PaneWidget(controller_, cell.id, this);
    }
}

void GridWidget::rebuildDividers() {
    const auto current = GridEngine::dividers(controller_->layout());
    std::unordered_map<std::string, GridDivider> byId;
    for (const auto& divider : current) byId.emplace(divider.id(), divider);

    std::vector<std::string> stale;
    for (const auto& [id, widget] : dividers_) {
        if (!byId.contains(id)) stale.push_back(id);
    }
    for (const auto& id : stale) {
        delete dividers_.at(id);
        dividers_.erase(id);
    }

    for (const auto& divider : current) {
        if (const auto it = dividers_.find(divider.id()); it != dividers_.end()) {
            it->second->setDivider(divider);
        } else {
            dividers_[divider.id()] = new GridDividerWidget(controller_, divider, this);
        }
    }
}

void GridWidget::relayout() {
    rebuildPanes();

    const auto visible = controller_->visibleCells();
    std::unordered_map<Uuid, bool> isVisible;
    for (const auto& cell : visible) isVisible[cell.id] = true;

    for (const auto& cell : controller_->layout().cells) {
        auto* pane = panes_.at(cell.id);
        if (!isVisible.contains(cell.id)) {
            pane->hide();
            continue;
        }
        pane->setGeometry(frameOf(cell));
        pane->refresh();
        pane->raise();
        pane->show();
    }

    if (controller_->isZoomed()) {
        for (const auto& [id, divider] : dividers_) divider->hide();
    } else {
        rebuildDividers();
        for (const auto& [id, divider] : dividers_) {
            divider->updateGeometry(size());
            divider->raise();
            divider->show();
        }
    }
}

}  // namespace termix
