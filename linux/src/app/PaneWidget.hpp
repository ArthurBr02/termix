#pragma once

#include "app/GridController.hpp"
#include "support/Uuid.hpp"

#include <QPointer>
#include <QWidget>

#include <vector>

class QHBoxLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace termix {

class IconButton;
class TerminalWidget;

/// Un pane : son en-tête et son terminal, ou un lanceur si la cellule a été vidée.
///
/// Équivalent réduit de `TerminalPaneView` côté macOS. Ce que L3/L4/L5 ajouteront encore (bandeau
/// de production, bordure de diffusion, dépôt de fichiers, bouton tâches planifiées) rejoindra ce
/// widget à son jalon ; pour l'instant, un pane n'a que deux visages : un shell local qui tourne,
/// ou un lanceur.
class PaneWidget : public QWidget {
    Q_OBJECT

public:
    PaneWidget(GridController* controller, Uuid cellID, QWidget* parent = nullptr);
    ~PaneWidget() override;

    [[nodiscard]] const Uuid& cellID() const { return cellID_; }

    /// Reflète l'état courant (session, focus, zoom) — appelé par `GridWidget` après chaque
    /// changement pertinent plutôt que sur un timer.
    void refresh();

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    enum class HostAction { Connect, Reassign };

    void rebuildContent();
    void updateHeader();
    void updateNotice();
    [[nodiscard]] QWidget* buildLauncher();
    [[nodiscard]] QWidget* buildOrphan();
    [[nodiscard]] QPushButton* hostMenuButton(const QString& text, QWidget* parent, HostAction action);
    [[nodiscard]] static QHBoxLayout* centered(QWidget* widget);

    GridController* controller_;
    Uuid cellID_;

    QWidget* header_ = nullptr;
    QLabel* titleLabel_ = nullptr;
    QLabel* stateLabel_ = nullptr;
    std::vector<IconButton*> headerButtons_;

    QWidget* noticeBar_ = nullptr;
    QLabel* noticeLabel_ = nullptr;
    QPushButton* noticeAction_ = nullptr;

    QWidget* contentContainer_ = nullptr;
    QVBoxLayout* contentLayout_ = nullptr;
    QWidget* launcher_ = nullptr;
    // `QPointer` et non un pointeur nu : la session peut mourir avant le pane (fermeture d'une
    // cellule), et le pointeur doit alors s'annuler seul plutôt que pendre.
    QPointer<TerminalWidget> terminalWidget_;
    QPointer<TerminalSession> displayedSession_;
};

}  // namespace termix
