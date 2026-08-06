#include "terminal/VTermBridge.hpp"

#include <algorithm>

namespace termix {

Rgb resolveVTermColor(const VTermColor& color, const Rgb& fallback) {
    if (VTERM_COLOR_IS_DEFAULT_FG(&color) || VTERM_COLOR_IS_DEFAULT_BG(&color)) return fallback;
    if (VTERM_COLOR_IS_RGB(&color)) return Rgb{color.rgb.red, color.rgb.green, color.rgb.blue};
    return xtermPalette()[color.indexed.idx];
}

namespace {

const VTermScreenCallbacks kScreenCallbacks = {
    .damage = VTermBridge::onDamage,
    .moverect = VTermBridge::onMoveRect,
    .movecursor = VTermBridge::onMoveCursor,
    .settermprop = VTermBridge::onSetTermProp,
    .bell = VTermBridge::onBell,
    .resize = VTermBridge::onResize,
    .sb_pushline = VTermBridge::onScrollbackPushLine,
    .sb_popline = VTermBridge::onScrollbackPopLine,
    .sb_clear = VTermBridge::onScrollbackClear,
};

const VTermStateFallbacks kFallbacks = {
    .control = nullptr,
    .csi = nullptr,
    .osc = VTermBridge::onUnrecognisedOsc,
    .dcs = nullptr,
    .apc = nullptr,
    .pm = nullptr,
    .sos = nullptr,
};

}  // namespace

VTermBridge::VTermBridge(int rows, int columns, QObject* parent)
    : QObject(parent), rows_(rows), columns_(columns) {
    vterm_ = vterm_new(rows, columns);
    vterm_set_utf8(vterm_, 1);
    vterm_output_set_callback(vterm_, &VTermBridge::onOutput, this);

    screen_ = vterm_obtain_screen(vterm_);
    vterm_screen_set_damage_merge(screen_, VTERM_DAMAGE_ROW);
    vterm_screen_set_callbacks(screen_, &kScreenCallbacks, this);
    vterm_screen_set_unrecognised_fallbacks(screen_, &kFallbacks, this);
    vterm_screen_enable_altscreen(screen_, 1);
    vterm_screen_reset(screen_, 1);
}

VTermBridge::~VTermBridge() { vterm_free(vterm_); }

void VTermBridge::feed(std::string_view bytes) {
    if (bytes.empty()) return;
    vterm_input_write(vterm_, bytes.data(), bytes.size());
    vterm_screen_flush_damage(screen_);
}

void VTermBridge::resize(int rows, int columns) {
    if (rows == rows_ && columns == columns_) return;
    vterm_set_size(vterm_, rows, columns);
    rows_ = rows;
    columns_ = columns;
}

VTermScreenCell VTermBridge::cellAt(int row, int col) const {
    VTermScreenCell cell{};
    vterm_screen_get_cell(screen_, VTermPos{row, col}, &cell);
    return cell;
}

void VTermBridge::sendKey(VTermKey key, VTermModifier modifiers) { vterm_keyboard_key(vterm_, key, modifiers); }

void VTermBridge::sendChar(uint32_t codepoint, VTermModifier modifiers) {
    vterm_keyboard_unichar(vterm_, codepoint, modifiers);
}

void VTermBridge::sendMouseMove(int row, int col, VTermModifier modifiers) {
    vterm_mouse_move(vterm_, row, col, modifiers);
}

void VTermBridge::sendMouseButton(int button, bool pressed, VTermModifier modifiers) {
    vterm_mouse_button(vterm_, button, pressed, modifiers);
}

// MARK: - Callbacks écran

int VTermBridge::onDamage(VTermRect rect, void* user) {
    auto* self = static_cast<VTermBridge*>(user);
    emit self->damaged(rect.start_row, rect.end_row, rect.start_col, rect.end_col);
    return 1;
}

int VTermBridge::onMoveRect(VTermRect dest, VTermRect src, void* user) {
    auto* self = static_cast<VTermBridge*>(user);
    // Traité comme un dégât sur l'union des deux rectangles : plus simple qu'un blit ciblé, et
    // sans conséquence pratique puisque le dégât suivant repeint de toute façon la zone entière.
    const int startRow = std::min(dest.start_row, src.start_row);
    const int endRow = std::max(dest.end_row, src.end_row);
    const int startCol = std::min(dest.start_col, src.start_col);
    const int endCol = std::max(dest.end_col, src.end_col);
    emit self->damaged(startRow, endRow, startCol, endCol);
    return 1;
}

int VTermBridge::onMoveCursor(VTermPos pos, VTermPos /*oldPos*/, int visible, void* user) {
    auto* self = static_cast<VTermBridge*>(user);
    self->cursor_ = pos;
    self->cursorVisible_ = visible != 0;
    emit self->cursorMoved();
    return 1;
}

int VTermBridge::onSetTermProp(VTermProp prop, VTermValue* value, void* user) {
    auto* self = static_cast<VTermBridge*>(user);
    switch (prop) {
        case VTERM_PROP_TITLE: {
            const auto& fragment = value->string;
            if (fragment.initial) self->title_.clear();
            self->title_ += QString::fromUtf8(fragment.str, static_cast<int>(fragment.len));
            if (fragment.final) emit self->titleChanged(self->title_);
            break;
        }
        case VTERM_PROP_CURSORVISIBLE:
            self->cursorVisible_ = value->boolean;
            emit self->cursorMoved();
            break;
        default:
            break;
    }
    return 1;
}

int VTermBridge::onBell(void* user) {
    auto* self = static_cast<VTermBridge*>(user);
    emit self->bellRang();
    return 1;
}

int VTermBridge::onResize(int rows, int cols, void* user) {
    auto* self = static_cast<VTermBridge*>(user);
    self->rows_ = rows;
    self->columns_ = cols;
    emit self->resized(rows, cols);
    return 1;
}

int VTermBridge::onScrollbackPushLine(int cols, const VTermScreenCell* cells, void* user) {
    auto* self = static_cast<VTermBridge*>(user);
    self->scrollback_.pushLine(cols, cells);
    return 1;
}

int VTermBridge::onScrollbackPopLine(int cols, VTermScreenCell* cells, void* user) {
    auto* self = static_cast<VTermBridge*>(user);
    return self->scrollback_.popLine(cols, cells) ? 1 : 0;
}

int VTermBridge::onScrollbackClear(void* user) {
    auto* self = static_cast<VTermBridge*>(user);
    self->scrollback_.clear();
    return 1;
}

int VTermBridge::onUnrecognisedOsc(int command, VTermStringFragment fragment, void* user) {
    if (command != 7) return 0;
    auto* self = static_cast<VTermBridge*>(user);

    if (fragment.initial) self->oscBuffer_.clear();
    self->oscBuffer_.append(fragment.str, fragment.len);

    if (fragment.final) {
        // Un OSC 7 illisible vaut « répertoire inconnu » : mieux qu'un chemin approximatif, dont
        // on se servirait comme cible de dépôt de fichiers.
        emit self->directoryChanged(Osc7Parser::parse(self->oscBuffer_));
        self->oscBuffer_.clear();
    }
    return 1;
}

void VTermBridge::onOutput(const char* bytes, size_t length, void* user) {
    auto* self = static_cast<VTermBridge*>(user);
    emit self->outputReady(QByteArray(bytes, static_cast<int>(length)));
}

}  // namespace termix
