#include "app/PaneWidget.hpp"

#include "terminal/TerminalWidget.hpp"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

namespace termix {

namespace {

QPushButton* headerButton(const QString& text, const QString& tooltip) {
    auto* button = new QPushButton(text);
    button->setToolTip(tooltip);
    button->setFlat(true);
    button->setFixedSize(28, 28);
    QFont font = button->font();
    font.setPointSize(15);
    font.setBold(true);
    button->setFont(font);
    return button;
}

}  // namespace

PaneWidget::PaneWidget(GridController* controller, Uuid cellID, QWidget* parent)
    : QWidget(parent), controller_(controller), cellID_(std::move(cellID)) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(1, 1, 1, 1);
    outer->setSpacing(0);

    header_ = new QWidget(this);
    header_->setFixedHeight(34);
    header_->installEventFilter(this);
    auto* headerLayout = new QHBoxLayout(header_);
    headerLayout->setContentsMargins(10, 0, 6, 0);
    headerLayout->setSpacing(6);

    titleLabel_ = new QLabel(header_);
    QFont titleFont = titleLabel_->font();
    titleFont.setPointSize(12);
    titleLabel_->setFont(titleFont);
    headerLayout->addWidget(titleLabel_, 1);

    stateLabel_ = new QLabel(header_);
    QFont stateFont = stateLabel_->font();
    stateFont.setPointSize(11);
    stateLabel_->setFont(stateFont);
    headerLayout->addWidget(stateLabel_);

    auto* splitVertical = headerButton("│", "Scinder verticalement — un nouveau pane à droite (Ctrl+Maj+D)");
    connect(splitVertical, &QPushButton::clicked, this, [this] { controller_->split(cellID_, GridAxis::Columns); });
    headerLayout->addWidget(splitVertical);

    auto* splitHorizontal = headerButton("─", "Scinder horizontalement — un nouveau pane en dessous (Ctrl+Maj+Alt+D)");
    connect(splitHorizontal, &QPushButton::clicked, this, [this] { controller_->split(cellID_, GridAxis::Rows); });
    headerLayout->addWidget(splitHorizontal);

    auto* close = headerButton("×", "Fermer le pane et couper sa session (Ctrl+Maj+W)");
    connect(close, &QPushButton::clicked, this, [this] { controller_->close(cellID_); });
    headerLayout->addWidget(close);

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
    button->setFixedWidth(160);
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

void PaneWidget::paintEvent(QPaintEvent* event) {
    QWidget::paintEvent(event);
    QPainter painter(this);
    const bool focused = controller_->focusedCell() == cellID_;
    QColor border = focused ? QColor(10, 132, 255) : QColor(90, 90, 90);
    painter.setPen(QPen(border, focused ? 2 : 1));
    painter.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 6, 6);
}

}  // namespace termix
