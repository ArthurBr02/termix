#pragma once

#include "grid/GridLayout.hpp"

#include <QSize>

namespace termix::GridMetrics {

/// Espace entre deux panes ; c'est aussi la zone où vit le séparateur.
inline constexpr int gutter = 8;
/// Zone sensible à la souris autour d'un séparateur, plus large que le trait.
inline constexpr int dividerHitSize = 10;
/// Taille minimale d'un pane, en pixels. ≈ 20 colonnes et 4 lignes de texte — en dessous, un
/// terminal n'affiche plus rien d'exploitable.
inline constexpr int minimumPaneWidth = 180;
inline constexpr int minimumPaneHeight = 80;

[[nodiscard]] inline double minimumExtent(GridAxis axis, QSize size) {
    switch (axis) {
        case GridAxis::Columns:
            return size.width() > 0 ? static_cast<double>(minimumPaneWidth) / size.width() : 0;
        case GridAxis::Rows:
            return size.height() > 0 ? static_cast<double>(minimumPaneHeight) / size.height() : 0;
    }
    return 0;
}

}  // namespace termix::GridMetrics
