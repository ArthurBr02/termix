#include "terminal/TerminalWidget.hpp"

#include <QClipboard>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QWheelEvent>

#include <algorithm>

namespace termix {

namespace {

VTermScreenCell blankCell() {
    VTermScreenCell cell{};
    cell.width = 1;
    cell.fg.type = VTERM_COLOR_DEFAULT_FG;
    cell.bg.type = VTERM_COLOR_DEFAULT_BG;
    return cell;
}

}  // namespace

TerminalWidget::TerminalWidget(QWidget* parent) : QWidget(parent) {
    font_ = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font_.setStyleHint(QFont::Monospace);
    font_.setPointSize(12);
    const QFontMetrics metrics(font_);
    cellSize_ = QSize(std::max(1, metrics.horizontalAdvance(QLatin1Char('M'))), std::max(1, metrics.height()));

    vterm_ = std::make_unique<VTermBridge>(rows_, columns_, this);
    connect(vterm_.get(), &VTermBridge::damaged, this, &TerminalWidget::handleDamage);
    connect(vterm_.get(), &VTermBridge::cursorMoved, this, &TerminalWidget::handleCursorMoved);
    connect(vterm_.get(), &VTermBridge::titleChanged, this, &TerminalWidget::titleChanged);
    connect(vterm_.get(), &VTermBridge::directoryChanged, this, &TerminalWidget::directoryChanged);
    connect(vterm_.get(), &VTermBridge::bellRang, this, &TerminalWidget::bellRang);
    connect(vterm_.get(), &VTermBridge::outputReady, this, &TerminalWidget::handleGeneratedOutput);

    connect(&pty_, &Pty::dataReceived, this, [this](const QByteArray& data) {
        vterm_->feed(std::string_view(data.constData(), static_cast<size_t>(data.size())));
    });
    connect(&pty_, &Pty::finished, this, &TerminalWidget::processExited);

    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setCursor(Qt::IBeamCursor);
    setMouseTracking(false);
    resize(columns_ * cellSize_.width(), rows_ * cellSize_.height());
}

std::optional<std::string> TerminalWidget::startProcess(
    const std::string& executable, const std::string& argv0, const std::vector<std::string>& arguments,
    const std::string& workingDirectory, const std::vector<std::string>& environment
) {
    return pty_.spawn(executable, argv0, arguments, workingDirectory, environment, columns_, rows_);
}

void TerminalWidget::terminateProcess() { pty_.terminate(); }

void TerminalWidget::forward(std::string_view bytes) { pty_.write(bytes); }

void TerminalWidget::focusTerminal() { setFocus(Qt::OtherFocusReason); }

void TerminalWidget::sendToProcess(std::string_view bytes) {
    if (onUserInput && !onUserInput(bytes)) return;
    pty_.write(bytes);
}

void TerminalWidget::handleGeneratedOutput(const QByteArray& data) {
    sendToProcess(std::string_view(data.constData(), static_cast<size_t>(data.size())));
}

// MARK: - Rendu

QRect TerminalWidget::cellRect(int screenRow, int col) const {
    return QRect(col * cellSize_.width(), screenRow * cellSize_.height(), cellSize_.width(), cellSize_.height());
}

VTermScreenCell TerminalWidget::cellAtAbsolute(int absoluteRow, int col) const {
    if (absoluteRow >= 0) {
        if (absoluteRow >= vterm_->rows() || col < 0 || col >= vterm_->columns()) return blankCell();
        return vterm_->cellAt(absoluteRow, col);
    }
    const auto index = static_cast<size_t>(-1 - absoluteRow);
    const auto& scrollback = vterm_->scrollback();
    if (index >= scrollback.size()) return blankCell();
    const auto& row = scrollback.rowFromScreen(index);
    if (col < 0 || static_cast<size_t>(col) >= row.size()) return blankCell();
    return row[static_cast<size_t>(col)];
}

const QImage& TerminalWidget::glyphMask(uint32_t codepoint, bool bold, bool italic) {
    const uint64_t key = (static_cast<uint64_t>(codepoint) << 2) | (bold ? 1U : 0U) | (italic ? 2U : 0U);
    if (const auto it = glyphMasks_.find(key); it != glyphMasks_.end()) return it->second;

    QImage mask(cellSize_, QImage::Format_ARGB32_Premultiplied);
    mask.fill(Qt::transparent);
    if (codepoint != 0 && codepoint != U' ') {
        QPainter painter(&mask);
        painter.setRenderHint(QPainter::TextAntialiasing);
        QFont glyphFont = font_;
        glyphFont.setBold(bold);
        glyphFont.setItalic(italic);
        painter.setFont(glyphFont);
        painter.setPen(Qt::white);
        const char32_t codepoint32 = static_cast<char32_t>(codepoint);
        const QString text = QString::fromUcs4(&codepoint32, 1);
        painter.drawText(QRect(QPoint(0, 0), cellSize_), Qt::AlignLeft | Qt::AlignVCenter, text);
    }
    return glyphMasks_.emplace(key, std::move(mask)).first->second;
}

void TerminalWidget::paintCell(QPainter& painter, int screenRow, int col, const VTermScreenCell& cell) {
    const QRect rect = cellRect(screenRow, col);
    const bool reverse = cell.attrs.reverse != 0;
    Rgb fg = resolveVTermColor(cell.fg, reverse ? vterm_->defaultBackground() : vterm_->defaultForeground());
    Rgb bg = resolveVTermColor(cell.bg, reverse ? vterm_->defaultForeground() : vterm_->defaultBackground());
    if (reverse) std::swap(fg, bg);

    const int absoluteRow = screenRow - scrollOffset_;
    if (isSelected(absoluteRow, col)) {
        bg = Rgb{static_cast<uint8_t>((bg.r + 128) / 2), static_cast<uint8_t>((bg.g + 128) / 2),
                 static_cast<uint8_t>((bg.b + 128) / 2)};
    }

    painter.fillRect(rect, QColor(bg.r, bg.g, bg.b));

    if (cell.attrs.conceal == 0 && cell.width != 0 && cell.chars[0] != 0) {
        const QImage& mask = glyphMask(cell.chars[0], cell.attrs.bold != 0, cell.attrs.italic != 0);
        QImage colored(mask.size(), QImage::Format_ARGB32_Premultiplied);
        colored.fill(QColor(fg.r, fg.g, fg.b));
        QPainter tint(&colored);
        tint.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        tint.drawImage(0, 0, mask);
        tint.end();
        painter.drawImage(rect.topLeft(), colored);
    }

    if (cell.attrs.underline != 0) {
        painter.setPen(QColor(fg.r, fg.g, fg.b));
        painter.drawLine(rect.bottomLeft(), rect.bottomRight());
    }
    if (cell.attrs.strike != 0) {
        painter.setPen(QColor(fg.r, fg.g, fg.b));
        const int midY = rect.top() + rect.height() / 2;
        painter.drawLine(rect.left(), midY, rect.right(), midY);
    }
}

void TerminalWidget::paintEvent(QPaintEvent* event) {
    QPainter painter(this);
    const QRect exposed = event->rect();
    const int firstRow = std::clamp(exposed.top() / cellSize_.height(), 0, rows_ - 1);
    const int lastRow = std::clamp(exposed.bottom() / cellSize_.height(), 0, rows_ - 1);

    for (int screenRow = firstRow; screenRow <= lastRow; ++screenRow) {
        const int absoluteRow = screenRow - scrollOffset_;
        for (int col = 0; col < columns_; ++col) {
            paintCell(painter, screenRow, col, cellAtAbsolute(absoluteRow, col));
        }
    }

    if (scrollOffset_ == 0 && vterm_->cursorVisible()) {
        const auto pos = vterm_->cursorPosition();
        const QRect cursor = cellRect(pos.row, pos.col);
        if (hasFocus()) {
            painter.fillRect(cursor, QColor(255, 255, 255, 120));
        } else {
            painter.setPen(QColor(255, 255, 255, 160));
            painter.drawRect(cursor.adjusted(0, 0, -1, -1));
        }
    }
}

void TerminalWidget::handleDamage(int startRow, int endRow, int startCol, int endCol) {
    if (scrollOffset_ != 0) return;  // l'historique affiché ne bouge pas quand le direct change
    update(QRect(
        startCol * cellSize_.width(), startRow * cellSize_.height(), (endCol - startCol) * cellSize_.width(),
        (endRow - startRow) * cellSize_.height()
    ));
}

void TerminalWidget::handleCursorMoved() {
    if (scrollOffset_ != 0) return;
    const auto pos = vterm_->cursorPosition();
    const QRect newRect = cellRect(pos.row, pos.col);
    update(previousCursorRect_);
    update(newRect);
    previousCursorRect_ = newRect;
}

// MARK: - Redimensionnement

void TerminalWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const int newColumns = std::max(1, width() / cellSize_.width());
    const int newRows = std::max(1, height() / cellSize_.height());
    if (newColumns == columns_ && newRows == rows_) return;

    columns_ = newColumns;
    rows_ = newRows;
    vterm_->resize(rows_, columns_);
    if (pty_.isRunning()) pty_.resize(columns_, rows_);
    clampScrollOffset();
    emit sizeChanged(columns_, rows_);
}

// MARK: - Clavier

void TerminalWidget::keyPressEvent(QKeyEvent* event) {
    int mod = VTERM_MOD_NONE;
    if (event->modifiers() & Qt::ShiftModifier) mod |= VTERM_MOD_SHIFT;
    if (optionAsMeta_ && (event->modifiers() & Qt::AltModifier)) mod |= VTERM_MOD_ALT;
    if (event->modifiers() & Qt::ControlModifier) mod |= VTERM_MOD_CTRL;
    const auto modifier = static_cast<VTermModifier>(mod);

    // Défiler avec le clavier ramène au direct : sinon la frappe part vers un flux qu'on ne
    // regarde plus.
    if (scrollOffset_ != 0 && event->key() != Qt::Key_Shift && event->key() != Qt::Key_Control) {
        scrollOffset_ = 0;
        update();
    }

    switch (event->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            vterm_->sendKey(VTERM_KEY_ENTER, modifier);
            return;
        case Qt::Key_Tab:
            vterm_->sendKey(VTERM_KEY_TAB, modifier);
            return;
        case Qt::Key_Backspace:
            vterm_->sendKey(VTERM_KEY_BACKSPACE, modifier);
            return;
        case Qt::Key_Escape:
            vterm_->sendKey(VTERM_KEY_ESCAPE, modifier);
            return;
        case Qt::Key_Up:
            vterm_->sendKey(VTERM_KEY_UP, modifier);
            return;
        case Qt::Key_Down:
            vterm_->sendKey(VTERM_KEY_DOWN, modifier);
            return;
        case Qt::Key_Left:
            vterm_->sendKey(VTERM_KEY_LEFT, modifier);
            return;
        case Qt::Key_Right:
            vterm_->sendKey(VTERM_KEY_RIGHT, modifier);
            return;
        case Qt::Key_Insert:
            vterm_->sendKey(VTERM_KEY_INS, modifier);
            return;
        case Qt::Key_Delete:
            vterm_->sendKey(VTERM_KEY_DEL, modifier);
            return;
        case Qt::Key_Home:
            vterm_->sendKey(VTERM_KEY_HOME, modifier);
            return;
        case Qt::Key_End:
            vterm_->sendKey(VTERM_KEY_END, modifier);
            return;
        case Qt::Key_PageUp:
            vterm_->sendKey(VTERM_KEY_PAGEUP, modifier);
            return;
        case Qt::Key_PageDown:
            vterm_->sendKey(VTERM_KEY_PAGEDOWN, modifier);
            return;
        default:
            break;
    }

    if (event->key() >= Qt::Key_F1 && event->key() <= Qt::Key_F35) {
        const int n = event->key() - Qt::Key_F1 + 1;
        vterm_->sendKey(static_cast<VTermKey>(VTERM_KEY_FUNCTION(n)), modifier);
        return;
    }

    // Ctrl+lettre : libvterm veut la lettre de base et calcule lui-même l'octet de contrôle,
    // faute de quoi les cas qu'il traite en CSI-u (Ctrl-I/J/M/[) partiraient mal encodés.
    if ((mod & VTERM_MOD_CTRL) && event->key() >= Qt::Key_A && event->key() <= Qt::Key_Z) {
        vterm_->sendChar(static_cast<uint32_t>(event->key() - Qt::Key_A + 'a'), modifier);
        return;
    }

    const QString text = event->text();
    if (!text.isEmpty()) {
        const auto textModifier =
            (optionAsMeta_ && (event->modifiers() & Qt::AltModifier)) ? VTERM_MOD_ALT : VTERM_MOD_NONE;
        for (const char32_t codepoint : text.toStdU32String()) vterm_->sendChar(codepoint, textModifier);
        return;
    }

    QWidget::keyPressEvent(event);
}

// MARK: - Souris et sélection

TerminalWidget::CellPos TerminalWidget::cellPosAt(QPoint pixel) const {
    const int col = std::clamp(pixel.x() / cellSize_.width(), 0, columns_ - 1);
    const int screenRow = std::clamp(pixel.y() / cellSize_.height(), 0, rows_ - 1);
    return CellPos{screenRow - scrollOffset_, col};
}

bool TerminalWidget::isSelected(int absoluteRow, int col) const {
    if (!hasSelection()) return false;
    CellPos from = selectionStart_;
    CellPos to = selectionEnd_;
    if (from.row > to.row || (from.row == to.row && from.col > to.col)) std::swap(from, to);
    const CellPos here{absoluteRow, col};
    if (here.row < from.row || here.row > to.row) return false;
    if (here.row == from.row && here.col < from.col) return false;
    if (here.row == to.row && here.col > to.col) return false;
    return true;
}

void TerminalWidget::mousePressEvent(QMouseEvent* event) {
    if (!hasFocus()) setFocus(Qt::MouseFocusReason);
    emit activated();

    if (event->button() == Qt::LeftButton) {
        selecting_ = true;
        selectionStart_ = selectionEnd_ = cellPosAt(event->pos());
        update();
    }
    QWidget::mousePressEvent(event);
}

void TerminalWidget::mouseMoveEvent(QMouseEvent* event) {
    if (selecting_) {
        selectionEnd_ = cellPosAt(event->pos());
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void TerminalWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (selecting_ && event->button() == Qt::LeftButton) {
        selecting_ = false;
        if (hasSelection()) copySelection();
    }
    QWidget::mouseReleaseEvent(event);
}

void TerminalWidget::copySelection() const {
    CellPos from = selectionStart_;
    CellPos to = selectionEnd_;
    if (from.row > to.row || (from.row == to.row && from.col > to.col)) std::swap(from, to);

    QStringList lines;
    for (int row = from.row; row <= to.row; ++row) {
        std::vector<VTermScreenCell> cells;
        cells.reserve(static_cast<size_t>(columns_));
        for (int col = 0; col < columns_; ++col) cells.push_back(cellAtAbsolute(row, col));

        const int startCol = row == from.row ? from.col : 0;
        const int endCol = row == to.row ? to.col : columns_ - 1;
        const std::u32string text =
            plainText(std::span<const VTermScreenCell>(cells).subspan(
                static_cast<size_t>(startCol), static_cast<size_t>(std::max(0, endCol - startCol + 1))
            ));
        lines.append(QString::fromUcs4(text.data(), static_cast<int>(text.size())));
    }

    QGuiApplication::clipboard()->setText(lines.join('\n'));
}

void TerminalWidget::wheelEvent(QWheelEvent* event) {
    const int notches = event->angleDelta().y() / 120;
    if (notches == 0) return;
    static constexpr int kLinesPerNotch = 3;
    scrollOffset_ -= notches * kLinesPerNotch;
    clampScrollOffset();
    update();
    event->accept();
}

void TerminalWidget::clampScrollOffset() {
    scrollOffset_ = std::clamp(scrollOffset_, 0, static_cast<int>(vterm_->scrollback().size()));
}

void TerminalWidget::focusInEvent(QFocusEvent* event) {
    QWidget::focusInEvent(event);
    update();
}

void TerminalWidget::focusOutEvent(QFocusEvent* event) {
    QWidget::focusOutEvent(event);
    update();
}

}  // namespace termix
