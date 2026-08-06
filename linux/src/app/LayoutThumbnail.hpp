#pragma once

#include "grid/GridLayout.hpp"

#include <QWidget>

namespace termix {

/// Aperçu d'une disposition, dessiné depuis le modèle.
///
/// Dessiné et non capturé : une vignette d'écran vieillirait mal (thème, contenu des terminaux,
/// résolution) et coûterait un rendu hors écran à chaque enregistrement.
class LayoutThumbnail : public QWidget {
    Q_OBJECT

public:
    explicit LayoutThumbnail(GridLayout layout, QWidget* parent = nullptr);

    /// Nommée différemment de `QWidget::setLayout` (un gestionnaire de mise en page), qui n'a rien
    /// à voir : ici, c'est le modèle `GridLayout` dont on tire l'aperçu.
    void setGridLayout(GridLayout layout);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    GridLayout layout_;
};

}  // namespace termix
