#include "ui/Theme.hpp"

#include <algorithm>

namespace termix::Theme {

QColor mix(const QColor& from, const QColor& to, double amount) {
    const double t = std::clamp(amount, 0.0, 1.0);
    return QColor::fromRgbF(
        from.redF() + (to.redF() - from.redF()) * t, from.greenF() + (to.greenF() - from.greenF()) * t,
        from.blueF() + (to.blueF() - from.blueF()) * t
    );
}

bool isDark(const QPalette& palette) { return palette.color(QPalette::Window).lightness() < 128; }

QColor accent(const QPalette& palette) { return palette.color(QPalette::Highlight); }

namespace {

/// Teinte de base d'une gravité, choisie selon la clarté du thème : un rouge sombre sur fond sombre
/// ne se lit pas, un rouge clair sur fond clair non plus.
QColor severityBase(const QPalette& palette, Severity severity) {
    const bool dark = isDark(palette);
    switch (severity) {
        case Severity::Info: return accent(palette);
        case Severity::Success: return dark ? QColor(0x66, 0xBB, 0x6A) : QColor(0x2E, 0x7D, 0x32);
        case Severity::Warning: return dark ? QColor(0xFF, 0xB7, 0x4D) : QColor(0xB2, 0x6A, 0x00);
        case Severity::Error: return dark ? QColor(0xEF, 0x53, 0x50) : QColor(0xC6, 0x28, 0x28);
    }
    return palette.color(QPalette::WindowText);
}

}  // namespace

QColor separator(const QPalette& palette) {
    return mix(palette.color(QPalette::Window), palette.color(QPalette::WindowText), 0.22);
}

QColor gridBackground(const QPalette& palette) {
    return mix(palette.color(QPalette::Window), palette.color(QPalette::WindowText), isDark(palette) ? 0.06 : 0.11);
}

QColor paneBorder(const QPalette& palette, bool focused, bool production) {
    // La production l'emporte sur le focus : la bordure rouge doit être là en permanence, c'est
    // tout son intérêt.
    if (production) return severityBase(palette, Severity::Error);
    return focused ? accent(palette) : separator(palette);
}

QColor captionText(const QPalette& palette) {
    return mix(palette.color(QPalette::Window), palette.color(QPalette::WindowText), 0.55);
}

HeaderColors headerColors(const QPalette& palette, bool focused, bool production) {
    const QColor window = palette.color(QPalette::Window);
    const QColor text = palette.color(QPalette::WindowText);

    if (production) {
        // Pas la paire Highlight ici : le rouge doit rester rouge, focalisé ou non. Seule son
        // intensité change.
        const QColor red = severityBase(palette, Severity::Error);
        const QColor background = mix(window, red, focused ? 0.34 : 0.18);
        return HeaderColors{
            background, text, mix(background, text, 0.62), chromeIcons(palette)
        };
    }

    // Un pane actif reprend la paire Highlight/HighlightedText : c'est celle que le thème garantit
    // lisible, et le signal de focus doit se voir d'un coup d'œil dans une grille de huit panes.
    if (focused) {
        const QColor background = palette.color(QPalette::Highlight);
        const QColor text = palette.color(QPalette::HighlightedText);
        return HeaderColors{
            background, text, mix(background, text, 0.72),
            IconColors{mix(background, text, 0.78), text, mix(background, text, 0.24)}
        };
    }

    return HeaderColors{
        mix(window, text, isDark(palette) ? 0.10 : 0.07), mix(window, text, 0.72), mix(window, text, 0.50),
        chromeIcons(palette)
    };
}

NoticeColors noticeColors(const QPalette& palette, Severity severity) {
    const QColor window = palette.color(QPalette::Window);
    const QColor base = severityBase(palette, severity);
    return NoticeColors{mix(window, base, isDark(palette) ? 0.22 : 0.14), base};
}

IconColors chromeIcons(const QPalette& palette) {
    const QColor window = palette.color(QPalette::Window);
    const QColor text = palette.color(QPalette::WindowText);
    return IconColors{mix(window, text, 0.66), text, mix(window, text, 0.14)};
}

namespace {

QFont scaled(const QFont& base, double factor) {
    QFont font = base;
    if (font.pointSizeF() > 0) {
        font.setPointSizeF(font.pointSizeF() * factor);
    } else {
        font.setPixelSize(std::max(1, static_cast<int>(font.pixelSize() * factor)));
    }
    return font;
}

}  // namespace

QFont titleFont(const QFont& base) { return scaled(base, 0.92); }

QFont stateFont(const QFont& base) { return scaled(base, 0.84); }

QFont captionFont(const QFont& base) { return scaled(base, 0.86); }

}  // namespace termix::Theme
