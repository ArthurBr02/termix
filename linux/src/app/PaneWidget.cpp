#include "app/PaneWidget.hpp"

#include "terminal/TerminalWidget.hpp"
#include "ui/HostMenu.hpp"
#include "ui/IconButton.hpp"
#include "ui/Theme.hpp"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QMenu>
#include <QPushButton>

#include <algorithm>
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

    // Les messages de Termix vivent à côté du terminal, jamais dedans : une ligne injectée dans le
    // flux trouerait un `vim` ou un `htop` et se mélangerait à la sortie de l'utilisateur.
    noticeBar_ = new QWidget(this);
    noticeBar_->setAutoFillBackground(true);
    noticeBar_->setVisible(false);
    auto* noticeLayout = new QHBoxLayout(noticeBar_);
    noticeLayout->setContentsMargins(10, 4, 6, 4);
    noticeLayout->setSpacing(8);

    noticeLabel_ = new QLabel(noticeBar_);
    noticeLabel_->setWordWrap(true);
    noticeLabel_->setFont(Theme::captionFont(font()));
    noticeLayout->addWidget(noticeLabel_, 1);

    noticeAction_ = new QPushButton(noticeBar_);
    noticeAction_->setFlat(true);
    noticeAction_->setVisible(false);
    noticeLayout->addWidget(noticeAction_);

    outer->addWidget(noticeBar_);

    connect(&controller_->notices(), &PaneNotices::changed, this, [this](const Uuid& cellID) {
        if (cellID == cellID_) updateNotice();
    });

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

    launcher_ = controller_->isOrphan(cellID_) ? buildOrphan() : buildLauncher();
    contentLayout_->addWidget(launcher_);
}

QPushButton* PaneWidget::hostMenuButton(const QString& text, QWidget* parent, HostAction action) {
    auto* button = new QPushButton(text, parent);
    button->setFixedWidth(180);
    connect(button, &QPushButton::clicked, this, [this, button, action] {
        auto* store = controller_->hostStore();
        if (!store) return;
        QMenu menu(button);
        HostMenu::fill(menu, *store, [this, action](const Uuid& hostID) {
            switch (action) {
                case HostAction::Connect: controller_->connectHost(cellID_, hostID); break;
                case HostAction::Reassign: controller_->reassignOrphan(cellID_, hostID); break;
            }
        });
        if (menu.isEmpty()) return;
        menu.exec(button->mapToGlobal(QPoint(0, button->height())));
    });
    return button;
}

QWidget* PaneWidget::buildLauncher() {
    auto* launcher = new QWidget(contentContainer_);
    auto* layout = new QVBoxLayout(launcher);
    layout->addStretch();

    auto* shell = new QPushButton("Nouveau shell local", launcher);
    shell->setFixedWidth(180);
    connect(shell, &QPushButton::clicked, this, [this] {
        controller_->startShell(cellID_);
        controller_->focus(cellID_);
    });
    layout->addLayout(centered(shell));

    if (const auto* store = controller_->hostStore(); store && !store->hosts().empty()) {
        layout->addSpacing(6);
        layout->addLayout(centered(hostMenuButton("Se connecter à…", launcher, HostAction::Connect)));
    }

    layout->addStretch();
    return launcher;
}

QWidget* PaneWidget::buildOrphan() {
    // Ni crash, ni suppression silencieuse, ni repli discret sur un shell local : on dit ce qui
    // manque et on laisse choisir.
    auto* orphan = new QWidget(contentContainer_);
    auto* layout = new QVBoxLayout(orphan);
    layout->addStretch();

    auto* title = new QLabel("Hôte introuvable", orphan);
    title->setAlignment(Qt::AlignCenter);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    title->setFont(titleFont);
    layout->addWidget(title);

    auto* explanation = new QLabel("Ce pane pointait sur un hôte qui n'existe plus.", orphan);
    explanation->setAlignment(Qt::AlignCenter);
    explanation->setFont(Theme::captionFont(font()));
    QPalette explanationPalette = explanation->palette();
    explanationPalette.setColor(QPalette::WindowText, Theme::captionText(palette()));
    explanation->setPalette(explanationPalette);
    layout->addWidget(explanation);
    layout->addSpacing(10);

    if (const auto* store = controller_->hostStore(); store && !store->hosts().empty()) {
        layout->addLayout(centered(hostMenuButton("Réassigner à…", orphan, HostAction::Reassign)));
        layout->addSpacing(6);
    }

    auto* shell = new QPushButton("Shell local", orphan);
    shell->setFixedWidth(180);
    connect(shell, &QPushButton::clicked, this, [this] { controller_->abandonOrphan(cellID_); });
    layout->addLayout(centered(shell));

    layout->addStretch();
    return orphan;
}

QHBoxLayout* PaneWidget::centered(QWidget* widget) {
    auto* row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(widget);
    row->addStretch();
    return row;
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

    const auto colors = Theme::headerColors(
        palette(), controller_->focusedCell() == cellID_, controller_->isProductionPane(cellID_)
    );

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
    updateNotice();
    update();
}

void PaneWidget::updateNotice() {
    const auto notices = controller_->notices().in(cellID_);
    if (notices.empty()) {
        noticeBar_->setVisible(false);
        return;
    }

    // Le dernier arrivé seulement : un pane fait quelques dizaines de pixels de haut, empiler les
    // bandeaux mangerait le terminal qu'ils commentent.
    const auto& notice = notices.back();

    const auto severity = [&] {
        switch (notice.kind) {
            case PaneNotices::Kind::Success: return Theme::Severity::Success;
            case PaneNotices::Kind::Warning: return Theme::Severity::Warning;
            case PaneNotices::Kind::Error: return Theme::Severity::Error;
            case PaneNotices::Kind::Info:
            case PaneNotices::Kind::Progress: return Theme::Severity::Info;
        }
        return Theme::Severity::Info;
    }();

    const auto colors = Theme::noticeColors(palette(), severity);
    QPalette barPalette = noticeBar_->palette();
    barPalette.setColor(QPalette::Window, colors.background);
    noticeBar_->setPalette(barPalette);

    QPalette textPalette = noticeLabel_->palette();
    textPalette.setColor(QPalette::WindowText, colors.text);
    noticeLabel_->setPalette(textPalette);
    noticeLabel_->setText(notice.message);

    noticeAction_->disconnect();
    switch (notice.action) {
        case PaneNotices::Action::ReconnectNow:
            noticeAction_->setText("Reconnecter");
            noticeAction_->setVisible(true);
            connect(noticeAction_, &QPushButton::clicked, this, [this] { controller_->reconnectNow(cellID_); });
            break;
        case PaneNotices::Action::CancelReconnect:
            noticeAction_->setText("Annuler");
            noticeAction_->setVisible(true);
            connect(noticeAction_, &QPushButton::clicked, this, [this] { controller_->cancelReconnect(cellID_); });
            break;
        case PaneNotices::Action::None:
            noticeAction_->setVisible(false);
            break;
    }

    noticeBar_->setVisible(true);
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
    const bool production = controller_->isProductionPane(cellID_);
    painter.fillRect(header_->geometry(), Theme::headerColors(palette(), focused, production).background);

    const QColor separator = Theme::separator(palette());
    const int headerBottom = header_->geometry().bottom();
    painter.setPen(QPen(separator, 1));
    painter.drawLine(header_->geometry().left(), headerBottom, header_->geometry().right(), headerBottom);

    // Deux pixels pour la production : la bordure doit se voir sans qu'on la cherche, y compris
    // quand le pane n'a pas le focus.
    const int width = production ? 2 : 1;
    painter.setPen(QPen(Theme::paneBorder(palette(), focused, production), width));
    painter.setBrush(Qt::NoBrush);
    const int inset = width - 1;
    painter.drawRect(rect().adjusted(inset, inset, -width, -width));
}

}  // namespace termix
