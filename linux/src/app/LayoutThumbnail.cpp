#include "app/LayoutThumbnail.hpp"

#include <QPainter>

namespace termix {

LayoutThumbnail::LayoutThumbnail(GridLayout layout, QWidget* parent) : QWidget(parent), layout_(std::move(layout)) {}

void LayoutThumbnail::setGridLayout(GridLayout layout) {
    layout_ = std::move(layout);
    update();
}

void LayoutThumbnail::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    constexpr double lineWidth = 1;
    constexpr double cornerRadius = 2;
    constexpr double inset = lineWidth / 2;
    const QSize size = this->size();

    for (const auto& cell : layout_.cells) {
        const auto fraction = layout_.fractionalFrame(cell);
        const QRectF rect(
            fraction.x * size.width() + inset, fraction.y * size.height() + inset,
            std::max(0.0, fraction.width * size.width() - lineWidth),
            std::max(0.0, fraction.height * size.height() - lineWidth)
        );
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(128, 128, 128, 56));
        painter.drawRoundedRect(rect, cornerRadius, cornerRadius);
        painter.setPen(QPen(QColor(128, 128, 128, 140), lineWidth));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(rect, cornerRadius, cornerRadius);
    }
}

}  // namespace termix
