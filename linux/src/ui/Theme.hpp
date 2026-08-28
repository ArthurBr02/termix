#pragma once

#include <QColor>
#include <QFont>
#include <QPalette>

/// Le vocabulaire visuel du chrome, entièrement dérivé de la `QPalette` du bureau : Termix ne fixe
/// aucune couleur. C'est l'équivalent Linux des couleurs sémantiques de SwiftUI côté macOS.
namespace termix::Theme {

inline constexpr int headerHeight = 30;
inline constexpr int iconButtonSize = 24;
inline constexpr int cornerRadius = 4;

/// Ce dont un `IconButton` a besoin pour se peindre. Le bouton dessine, le thème décide.
struct IconColors {
    QColor stroke;
    QColor strokeHovered;
    QColor hoverBackground;
};

/// Gravité d'un message, la seule chose que la `QPalette` ne sait pas exprimer : elle n'a pas de
/// rôle pour « avertissement » ni « erreur ». Les teintes sont donc posées, mais mélangées au fond
/// de la fenêtre pour rester à sa clarté.
enum class Severity { Info, Success, Warning, Error };

struct NoticeColors {
    QColor background;
    QColor text;
};

struct HeaderColors {
    QColor background;
    QColor text;
    QColor mutedText;
    IconColors icons;
};

[[nodiscard]] QColor mix(const QColor& from, const QColor& to, double amount);
[[nodiscard]] bool isDark(const QPalette& palette);

[[nodiscard]] QColor accent(const QPalette& palette);
[[nodiscard]] QColor separator(const QPalette& palette);
/// Le fond derrière les panes, légèrement creusé : sans lui les gouttières laissent passer la
/// couleur de fenêtre, qui tranche avec les terminaux.
[[nodiscard]] QColor gridBackground(const QPalette& palette);
[[nodiscard]] QColor paneBorder(const QPalette& palette, bool focused, bool production = false);
/// Texte d'explication sous un champ : présent mais en retrait.
[[nodiscard]] QColor captionText(const QPalette& palette);

[[nodiscard]] HeaderColors headerColors(const QPalette& palette, bool focused, bool production = false);
[[nodiscard]] IconColors chromeIcons(const QPalette& palette);
[[nodiscard]] NoticeColors noticeColors(const QPalette& palette, Severity severity);

/// Dérivées de la police de l'application plutôt que fixées en points : c'est ce qui fait suivre
/// l'échelle de texte du bureau.
[[nodiscard]] QFont titleFont(const QFont& base);
[[nodiscard]] QFont stateFont(const QFont& base);
[[nodiscard]] QFont captionFont(const QFont& base);

}  // namespace termix::Theme
