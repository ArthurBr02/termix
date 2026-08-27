#include "app/PaneWidget.hpp"

#include "terminal/TerminalWidget.hpp"
#include "ui/IconButton.hpp"
#include "ui/Theme.hpp"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

namespace termix {

PaneWidget::PaneWidget(GridController* controller, Uuid cellID, QWidget* parent)
    : QWidget(parent), controller_(controller), cellID_(std::move(cellID)) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(1, 1, 1, 1);
    outer->setSpacing(0);

    header_ = new QWidget(this);
    header_->setFixedHeight(Theme::headerHeight);
    header_->installEventFilter(this);
    auto* headerLayout = new QHBoxLayout(header_);
    headerLayout->setContentsMargins(10, 0, 4, 0);
    headerLayout->setSpacing(2);

    titleLabel_ = new QLabel(header_);
    titleLabel_->setFont(Theme::titleFont(font()));
    headerLayout->addWidget(titleLabel_, 1);

    stateLabel_ = new QLabel(header_);
    stateLabel_->setFont(Theme::stateFont(font()));
    headerLayout->addWidget(stateLabel_);
    headerLayout->addSpacing(4);

    auto* splitVertical = new IconButton(
        IconButton::Glyph::SplitVertical, "Scinder verticalement — un nouveau pane à droite (Ctrl+Maj+D)", header_
    );
    connect(splitVertical, &IconButton::clicked, this, [this] { controller_->split(cellID_, GridAxis::Columns); });
    headerLayout->addWidget(splitVertical);
    headerButtons_.push_back(splitVertical);

    auto* splitHorizontal = new IconButton(
        IconButton::Glyph::SplitHorizontal, "Scinder horizontalement — un nouveau pane en dessous (Ctrl+Maj+Alt+D)",
        header_
    );
    connect(splitHorizontal, &IconButton::clicked, this, [this] { controller_->split(cellID_, GridAxis::Rows); });
    headerLayout->addWidget(splitHorizontal);
    headerButtons_.push_back(splitHorizontal);

    auto* close = new IconButton(IconButton::Glyph::Close, "Fermer le pane et couper sa session (Ctrl+Maj+W)", header_);
    connect(close, &IconButton::clicked, this, [this] { controller_->close(cellID_); });
    headerLayout->addWidget(close);
    headerButtons_.push_back(close);

    outer->addWidget(header_);

    contentContainer_ = new QWidget(this);
    contentLayout_ = new QVBoxLayout(contentContainer_);
    contentLayout_->setContentsMargins(0, 0, 0, 0);
    contentLayout_->setSpacing(0);
    outer->addWidget(contentContainer_, 1);

    rebuildContent();
    updateHeader();
}

PaneWidget::~PaneWidget() {
    // Le terminal appartient à la session (`std::unique_ptr` dans `TerminalSession`), jamais à ce
    // widget : le détacher de l'arbre Qt avant notre propre destruction évite qu'il soit détruit
    // deux fois si la session survit à ce pane (rebuild de grille, changement de disposition).
    if (terminalWidget_) terminalWidget_->setParent(nullptr);
}

void PaneWidget::rebuildContent() {
    auto* session = controller_->sessions().session(cellID_);
    if (session == displayedSession_) return;
    displayedSession_ = session;

    if (terminalWidget_) {
        contentLayout_->removeWidget(terminalWidget_);
        terminalWidget_->setParent(nullptr);
        terminalWidget_ = nullptr;
    }
    if (launcher_) {
        contentLayout_->removeWidget(launcher_);
        launcher_->deleteLater();
        launcher_ = nullptr;
    }

    if (session) {
        terminalWidget_ = session->widget();
        contentLayout_->addWidget(terminalWidget_);
        terminalWidget_->show();
        return;
    }

    launcher_ = new QWidget(contentContainer_);
    auto* launcherLayout = new QVBoxLayout(launcher_);
    launcherLayout->addStretch();
    auto* button = new QPushButton("Nouveau shell local", launcher_);
    button->setFixedWidth(180);
    connect(button, &QPushButton::clicked, this, [this] {
        controller_->startShell(cellID_);
        controller_->focus(cellID_);
    });
    auto* buttonRow = new QHBoxLayout;
    buttonRow->addStretch();
    buttonRow->addWidget(button);
    buttonRow->addStretch();
    launcherLayout->addLayout(buttonRow);
    launcherLayout->addStretch();
    contentLayout_->addWidget(launcher_);
}

void PaneWidget::updateHeader() {
    auto* session = controller_->sessions().session(cellID_);
    if (session) {
        titleLabel_->setText(session->displayTitle());
        const auto path = session->displayPath();
        titleLabel_->setToolTip(path ? *path : QString());
        stateLabel_->setText(session->state() == TerminalSession::State::Exited ? "terminé" : "");
    } else if (controller_->isOrphan(cellID_)) {
        titleLabel_->setText("hôte introuvable");
        titleLabel_->setToolTip({});
        stateLabel_->setText({});
    } else {
        titleLabel_->setText("cellule vide");
        titleLabel_->setToolTip({});
        stateLabel_->setText({});
    }

    const auto colors = Theme::headerColors(palette(), controller_->focusedCell() == cellID_);

    QPalette titlePalette = titleLabel_->palette();
    titlePalette.setColor(QPalette::WindowText, colors.text);
    titleLabel_->setPalette(titlePalette);

    QPalette statePalette = stateLabel_->palette();
    statePalette.setColor(QPalette::WindowText, colors.mutedText);
    stateLabel_->setPalette(statePalette);

    for (auto* button : headerButtons_) button->setColors(colors.icons);
}

void PaneWidget::refresh() {
    rebuildContent();
    updateHeader();
    update();
}

bool PaneWidget::eventFilter(QObject* watched, QEvent* event) {
    if (watched == header_ && event->type() == QEvent::MouseButtonPress) {
        controller_->focus(cellID_);
    }
    return QWidget::eventFilter(watched, event);
}

void PaneWidget::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) refresh();
}

void PaneWidget::paintEvent(QPaintEvent* event) {
    QWidget::paintEvent(event);
    QPainter painter(this);
    const bool focused = controller_->focusedCell() == cellID_;

    // L'en-tête est peint ici plutôt que par `header_` lui-même : ses enfants sont transparents,
    // et ça garde le fond, le filet et la bordure dans une seule passe cohérente.
    painter.fillRect(header_->geometry(), Theme::headerColors(palette(), focused).background);

    const QColor separator = Theme::separator(palette());
    const int headerBottom = header_->geometry().bottom();
    painter.setPen(QPen(separator, 1));
    painter.drawLine(header_->geometry().left(), headerBottom, header_->geometry().right(), headerBottom);

    painter.setPen(QPen(Theme::paneBorder(palette(), focused), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
}

}  // namespace termix
