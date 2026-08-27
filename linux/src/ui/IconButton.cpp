#include "ui/IconButton.hpp"

#include "ui/Theme.hpp"

#include <QPainter>
#include <QPaintEvent>

namespace termix {

namespace {

constexpr qreal strokeWidth = 1.3;

void paintGlyph(QPainter& painter, IconButton::Glyph glyph, QRectF box) {
    switch (glyph) {
        case IconButton::Glyph::SplitVertical: {
            const QRectF frame = box.adjusted(1, 1, -1, -1);
            painter.drawRoundedRect(frame, 1.5, 1.5);
            const qreal x = std::round(frame.center().x()) + 0.5;
            painter.drawLine(QPointF(x, frame.top()), QPointF(x, frame.bottom()));
            break;
        }
        case IconButton::Glyph::SplitHorizontal: {
            const QRectF frame = box.adjusted(1, 1, -1, -1);
            painter.drawRoundedRect(frame, 1.5, 1.5);
            const qreal y = std::round(frame.center().y()) + 0.5;
            painter.drawLine(QPointF(frame.left(), y), QPointF(frame.right(), y));
            break;
        }
        case IconButton::Glyph::Close: {
            const QRectF frame = box.adjusted(2, 2, -2, -2);
            painter.drawLine(frame.topLeft(), frame.bottomRight());
            painter.drawLine(frame.topRight(), frame.bottomLeft());
            break;
        }
        case IconButton::Glyph::Add: {
            const QRectF frame = box.adjusted(1, 1, -1, -1);
            const qreal x = std::round(frame.center().x()) + 0.5;
            const qreal y = std::round(frame.center().y()) + 0.5;
            painter.drawLine(QPointF(x, frame.top()), QPointF(x, frame.bottom()));
            painter.drawLine(QPointF(frame.left(), y), QPointF(frame.right(), y));
            break;
        }
    }
}

}  // namespace

IconButton::IconButton(Glyph glyph, const QString& tooltip, QWidget* parent)
    : QAbstractButton(parent), glyph_(glyph), colors_(Theme::chromeIcons(palette())) {
    setToolTip(tooltip);
    setCursor(Qt::ArrowCursor);
    setFocusPolicy(Qt::NoFocus);
    setFixedSize(Theme::iconButtonSize, Theme::iconButtonSize);
}

void IconButton::setColors(const Theme::IconColors& colors) {
    colors_ = colors;
    update();
}

void IconButton::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    if (hovered_ || isDown()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(colors_.hoverBackground);
        painter.drawRoundedRect(rect(), Theme::cornerRadius, Theme::cornerRadius);
    }

    QPen pen(hovered_ || isDown() ? colors_.strokeHovered : colors_.stroke, strokeWidth);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    constexpr qreal inset = 6;
    paintGlyph(painter, glyph_, QRectF(rect()).adjusted(inset, inset, -inset, -inset));
}

void IconButton::enterEvent(QEnterEvent*) {
    hovered_ = true;
    update();
}

void IconButton::leaveEvent(QEvent*) {
    hovered_ = false;
    update();
}

}  // namespace termix
