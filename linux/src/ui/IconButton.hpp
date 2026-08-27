#pragma once

#include "ui/Theme.hpp"

#include <QAbstractButton>

namespace termix {

/// Un bouton dont l'icône est dessinée au `QPainter` : pas de fichier de ressource à embarquer, et
/// le trait suit la palette et l'échelle de l'écran au lieu d'être un caractère de la police.
class IconButton : public QAbstractButton {
    Q_OBJECT

public:
    enum class Glyph { SplitVertical, SplitHorizontal, Close, Add };

    IconButton(Glyph glyph, const QString& tooltip, QWidget* parent = nullptr);

    void setColors(const Theme::IconColors& colors);

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    Glyph glyph_;
    Theme::IconColors colors_;
    bool hovered_ = false;
};

}  // namespace termix
