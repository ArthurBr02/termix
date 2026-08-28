#include "sftp/FileBrowserWidget.hpp"

#include "ui/IconButton.hpp"
#include "ui/Theme.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace termix {

namespace {

constexpr int pathRole = Qt::UserRole;
constexpr int directoryRole = Qt::UserRole + 1;

QString humanSize(std::uint64_t bytes, bool isDirectory) {
    if (isDirectory) return {};
    return QLocale().formattedDataSize(static_cast<qint64>(bytes), 1, QLocale::DataSizeTraditionalFormat);
}

QString humanDate(const std::optional<std::uint32_t>& seconds) {
    if (!seconds) return {};
    return QLocale().toString(QDateTime::fromSecsSinceEpoch(*seconds), QLocale::ShortFormat);
}

/// Accepte un dépôt de fichiers venu du bureau et rend les chemins locaux.
std::vector<std::string> localPathsOf(const QMimeData* data) {
    std::vector<std::string> paths;
    if (!data || !data->hasUrls()) return paths;
    for (const auto& url : data->urls()) {
        if (!url.isLocalFile()) continue;
        paths.push_back(url.toLocalFile().toStdString());
    }
    return paths;
}

/// Volet distant : il accepte les dépôts, le volet local non — c'est le sens qui a du sens.
class DropList : public QTreeWidget {
public:
    DropList(std::function<void(std::vector<std::string>)> onDrop, QWidget* parent)
        : QTreeWidget(parent), onDrop_(std::move(onDrop)) {
        setAcceptDrops(true);
    }

protected:
    void dragEnterEvent(QDragEnterEvent* event) override {
        if (localPathsOf(event->mimeData()).empty()) return;
        event->acceptProposedAction();
    }
    void dragMoveEvent(QDragMoveEvent* event) override {
        if (localPathsOf(event->mimeData()).empty()) return;
        event->acceptProposedAction();
    }
    void dropEvent(QDropEvent* event) override {
        auto paths = localPathsOf(event->mimeData());
        if (paths.empty()) return;
        event->acceptProposedAction();
        onDrop_(std::move(paths));
    }

private:
    std::function<void(std::vector<std::string>)> onDrop_;
};

}  // namespace

FileBrowserWidget::FileBrowserWidget(FileBrowserModel* model, QWidget* parent)
    : QWidget(parent), model_(model) {
    setWindowTitle("Fichiers — " + QString::fromStdString(model_->host().name));
    resize(1000, 640);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);

    local_ = buildPane("Cette machine", false);
    remote_ = buildPane(QString::fromStdString(model_->host().name), true);

    // Les deux flèches entre les volets : le sens du transfert doit se lire sans réfléchir.
    auto* middle = new QWidget(this);
    auto* middleLayout = new QVBoxLayout(middle);
    middleLayout->addStretch();
    auto* send = new QPushButton("→", middle);
    send->setToolTip("Envoyer la sélection vers l'hôte");
    send->setFixedWidth(44);
    auto* receive = new QPushButton("←", middle);
    receive->setToolTip("Recevoir la sélection dans le dossier local affiché");
    receive->setFixedWidth(44);
    middleLayout->addWidget(send);
    middleLayout->addSpacing(6);
    middleLayout->addWidget(receive);
    middleLayout->addStretch();

    connect(send, &QPushButton::clicked, this, &FileBrowserWidget::sendSelection);
    connect(receive, &QPushButton::clicked, this, &FileBrowserWidget::receiveSelection);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(local_.root);
    splitter->addWidget(middle);
    splitter->addWidget(remote_.root);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(2, 1);
    splitter->setCollapsible(1, false);
    layout->addWidget(splitter, 1);

    error_ = new QLabel(this);
    error_->setWordWrap(true);
    error_->setVisible(false);
    layout->addWidget(error_);

    transfers_ = buildTransfers();
    layout->addWidget(transfers_);

    editSessions_ = buildEditSessions();
    layout->addWidget(editSessions_);

    connect(model_, &FileBrowserModel::localChanged, this, &FileBrowserWidget::refreshLocal);
    connect(model_, &FileBrowserModel::remoteChanged, this, &FileBrowserWidget::refreshRemote);
    connect(model_, &FileBrowserModel::editSessionsChanged, this, &FileBrowserWidget::refreshEditSessions);
    connect(&model_->transfers(), &TransferQueue::changed, this, &FileBrowserWidget::refreshTransfers);

    refreshLocal();
    refreshRemote();
    refreshTransfers();
    refreshEditSessions();
    model_->connectToHost();
}

FileBrowserWidget::Pane FileBrowserWidget::buildPane(const QString& title, bool remote) {
    Pane pane;
    pane.root = new QWidget(this);
    auto* layout = new QVBoxLayout(pane.root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    auto* header = new QWidget(pane.root);
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(4);

    auto* label = new QLabel(title, header);
    QFont titleFont = label->font();
    titleFont.setBold(true);
    label->setFont(titleFont);
    headerLayout->addWidget(label);
    headerLayout->addStretch();

    auto* up = new QPushButton("↑", header);
    up->setToolTip("Dossier parent");
    up->setFixedWidth(32);
    headerLayout->addWidget(up);

    if (remote) {
        auto* create = new QPushButton("Nouveau dossier…", header);
        headerLayout->addWidget(create);
        connect(create, &QPushButton::clicked, this, [this] {
            bool ok = false;
            const QString name =
                QInputDialog::getText(this, "Nouveau dossier", "Nom :", QLineEdit::Normal, {}, &ok);
            if (!ok || name.trimmed().isEmpty()) return;
            model_->createRemoteDirectory(name.trimmed().toStdString());
        });

        auto* hidden = new QPushButton("Fichiers cachés", header);
        hidden->setCheckable(true);
        headerLayout->addWidget(hidden);
        connect(hidden, &QPushButton::toggled, this, [this](bool shown) {
            model_->setShowsHiddenFiles(shown);
        });
    }
    layout->addWidget(header);

    pane.path = new QLabel(pane.root);
    pane.path->setFont(Theme::captionFont(font()));
    pane.path->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QPalette pathPalette = pane.path->palette();
    pathPalette.setColor(QPalette::WindowText, Theme::captionText(palette()));
    pane.path->setPalette(pathPalette);
    layout->addWidget(pane.path);

    pane.list = remote ? new DropList([this](std::vector<std::string> paths) { model_->uploadPaths(paths); },
                                      pane.root)
                       : new QTreeWidget(pane.root);
    pane.list->setColumnCount(3);
    pane.list->setHeaderLabels({"Nom", "Taille", "Modifié"});
    pane.list->setRootIsDecorated(false);
    pane.list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    pane.list->setContextMenuPolicy(Qt::CustomContextMenu);
    pane.list->header()->setStretchLastSection(false);
    pane.list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    // Taille et date au plus juste : c'est le nom qui mérite la place, et une date tronquée
    // n'apprend rien.
    pane.list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    pane.list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    layout->addWidget(pane.list, 1);

    if (remote) {
        connect(up, &QPushButton::clicked, this, [this] { model_->remoteParent(); });
        connect(pane.list, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
            if (!item->data(0, directoryRole).toBool()) return;
            model_->navigateRemote(item->data(0, pathRole).toString().toStdString());
        });
        connect(pane.list, &QTreeWidget::customContextMenuRequested, this,
                &FileBrowserWidget::showRemoteMenu);
    } else {
        connect(up, &QPushButton::clicked, this, [this] { model_->localParent(); });
        connect(pane.list, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
            if (!item->data(0, directoryRole).toBool()) return;
            model_->setLocalPath(item->data(0, pathRole).toString().toStdString());
        });
        connect(pane.list, &QTreeWidget::customContextMenuRequested, this,
                &FileBrowserWidget::showLocalMenu);
    }
    return pane;
}

void FileBrowserWidget::refreshLocal() {
    local_.path->setText(QString::fromStdString(model_->localPath()));
    local_.list->clear();
    for (const auto& entry : model_->localEntries()) {
        auto* item = new QTreeWidgetItem(local_.list);
        item->setText(0, QString::fromStdString(entry.name));
        item->setText(1, humanSize(entry.size, entry.isDirectory));
        item->setText(2, humanDate(entry.modified));
        item->setData(0, pathRole, QString::fromStdString(entry.path));
        item->setData(0, directoryRole, entry.isDirectory);
    }
}

void FileBrowserWidget::refreshRemote() {
    remote_.path->setText(QString::fromStdString(model_->remotePath()));
    remote_.list->clear();
    for (const auto& entry : model_->remoteEntries()) {
        auto* item = new QTreeWidgetItem(remote_.list);
        item->setText(0, QString::fromStdString(entry.name));
        item->setText(1, humanSize(entry.size, entry.isDirectory()));
        item->setText(2, humanDate(entry.modified));
        item->setData(0, pathRole, QString::fromStdString(entry.path));
        item->setData(0, directoryRole, entry.isDirectory() || entry.isSymlink());
    }

    const auto& failure = model_->lastError();
    error_->setVisible(failure.has_value());
    if (failure) {
        const auto colors = Theme::noticeColors(palette(), Theme::Severity::Error);
        QPalette errorPalette = error_->palette();
        errorPalette.setColor(QPalette::WindowText, colors.text);
        error_->setPalette(errorPalette);
        error_->setText(QString::fromStdString(*failure));
    }
}

std::vector<FileBrowserModel::LocalEntry> FileBrowserWidget::selectedLocal() const {
    std::vector<FileBrowserModel::LocalEntry> chosen;
    for (const auto* item : local_.list->selectedItems()) {
        const auto path = item->data(0, pathRole).toString().toStdString();
        for (const auto& entry : model_->localEntries()) {
            if (entry.path == path) chosen.push_back(entry);
        }
    }
    return chosen;
}

std::vector<SFTPService::Entry> FileBrowserWidget::selectedRemote() const {
    std::vector<SFTPService::Entry> chosen;
    for (const auto* item : remote_.list->selectedItems()) {
        const auto path = item->data(0, pathRole).toString().toStdString();
        for (const auto& entry : model_->remoteEntries()) {
            if (entry.path == path) chosen.push_back(entry);
        }
    }
    return chosen;
}

void FileBrowserWidget::sendSelection() {
    for (const auto& entry : selectedLocal()) model_->upload(entry);
}

void FileBrowserWidget::receiveSelection() {
    for (const auto& entry : selectedRemote()) model_->download(entry);
}

void FileBrowserWidget::showLocalMenu(const QPoint& position) {
    const auto chosen = selectedLocal();
    if (chosen.empty()) return;

    QMenu menu(this);
    menu.addAction("Envoyer vers l'hôte", this, &FileBrowserWidget::sendSelection);
    menu.addSeparator();
    menu.addAction("Copier le chemin", this, [chosen] {
        QApplication::clipboard()->setText(QString::fromStdString(chosen.front().path));
    });
    menu.exec(local_.list->viewport()->mapToGlobal(position));
}

void FileBrowserWidget::showRemoteMenu(const QPoint& position) {
    const auto chosen = selectedRemote();
    if (chosen.empty()) return;
    const auto entry = chosen.front();

    QMenu menu(this);
    if (!entry.isDirectory()) {
        menu.addAction("Modifier localement", this, [this, entry] { model_->edit(entry); });
    }
    menu.addAction("Télécharger ici", this, &FileBrowserWidget::receiveSelection);
    menu.addSeparator();
    menu.addAction("Copier le chemin", this, [entry] {
        QApplication::clipboard()->setText(QString::fromStdString(entry.path));
    });
    menu.addAction("Renommer…", this, [this, entry] {
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, "Renommer", "Nom :", QLineEdit::Normal, QString::fromStdString(entry.name), &ok
        );
        if (!ok || name.trimmed().isEmpty()) return;
        model_->renameRemote(entry, name.trimmed().toStdString());
    });
    menu.addAction("Droits…", this, [this, entry] {
        bool ok = false;
        const QString mode = QInputDialog::getText(
            this, "Droits", "Mode octal :", QLineEdit::Normal,
            QString::number(entry.permissions & 07777, 8), &ok
        );
        if (!ok) return;
        bool valid = false;
        const auto value = mode.toUInt(&valid, 8);
        if (!valid) return;
        model_->setRemotePermissions(value, entry);
    });
    menu.addSeparator();
    menu.addAction("Supprimer…", this, [this, entry] {
        QMessageBox confirmation(this);
        confirmation.setWindowTitle("Supprimer");
        confirmation.setText(
            QString("Supprimer « %1 » sur l'hôte ?").arg(QString::fromStdString(entry.name))
        );
        auto* cancel = confirmation.addButton("Annuler", QMessageBox::RejectRole);
        auto* remove = confirmation.addButton("Supprimer", QMessageBox::DestructiveRole);
        confirmation.setDefaultButton(cancel);
        confirmation.exec();
        if (confirmation.clickedButton() != remove) return;
        model_->removeRemote(entry);
    });
    menu.exec(remote_.list->viewport()->mapToGlobal(position));
}

QWidget* FileBrowserWidget::buildTransfers() {
    auto* panel = new QWidget(this);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    auto* header = new QWidget(panel);
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel("Transferts", header);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    title->setFont(titleFont);
    headerLayout->addWidget(title);
    headerLayout->addStretch();
    clearCompleted_ = new QPushButton("Effacer les terminés", header);
    headerLayout->addWidget(clearCompleted_);
    layout->addWidget(header);

    connect(clearCompleted_, &QPushButton::clicked, this, [this] { model_->transfers().clearCompleted(); });

    transferList_ = new QTreeWidget(panel);
    transferList_->setColumnCount(3);
    transferList_->setHeaderLabels({"Fichier", "Destination", "État"});
    transferList_->setRootIsDecorated(false);
    transferList_->setMaximumHeight(140);
    transferList_->header()->setStretchLastSection(false);
    transferList_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    transferList_->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    transferList_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    transferList_->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(transferList_);

    connect(transferList_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& position) {
        auto* item = transferList_->itemAt(position);
        if (!item) return;
        const auto id = Uuid::parse(item->data(0, pathRole).toString().toStdString());
        if (!id) return;
        QMenu menu(this);
        menu.addAction("Annuler", this, [this, id] { model_->transfers().cancel(*id); });
        menu.exec(transferList_->viewport()->mapToGlobal(position));
    });

    return panel;
}

void FileBrowserWidget::refreshTransfers() {
    const auto& all = model_->transfers().transfers();
    transfers_->setVisible(!all.empty());
    transferList_->clear();

    for (const auto& transfer : all) {
        const QString state = [&] {
            switch (transfer.state) {
                case TransferQueue::State::Running:
                    return QString("%1 %").arg(static_cast<int>(transfer.progress * 100));
                case TransferQueue::State::Finished: return QString("terminé");
                case TransferQueue::State::Cancelled: return QString("annulé");
                case TransferQueue::State::Failed:
                    return QString::fromStdString(transfer.error);
            }
            return QString();
        }();

        auto* item = new QTreeWidgetItem(transferList_);
        item->setText(0, (transfer.direction == TransferQueue::Direction::Upload ? "↑ " : "↓ ") +
                             QString::fromStdString(transfer.name));
        item->setText(1, QString::fromStdString(transfer.destination));
        item->setText(2, state);
        item->setData(0, pathRole, QString::fromStdString(transfer.id.string()));

        if (transfer.state == TransferQueue::State::Failed) {
            item->setForeground(2, Theme::noticeColors(palette(), Theme::Severity::Error).text);
        }
    }
}

QWidget* FileBrowserWidget::buildEditSessions() {
    auto* panel = new QWidget(this);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    editList_ = panel;
    panel->setVisible(false);
    return panel;
}

void FileBrowserWidget::refreshEditSessions() {
    // Reconstruction complète : il n'y a jamais qu'une poignée de fichiers ouverts, et les états
    // changent trop pour qu'un rapiéçage soit plus simple à suivre.
    qDeleteAll(editList_->findChildren<QWidget*>(Qt::FindDirectChildrenOnly));

    auto* layout = qobject_cast<QVBoxLayout*>(editList_->layout());
    const auto& sessions = model_->editSessions();
    editSessions_->setVisible(!sessions.empty());

    for (auto* session : sessions) {
        auto* row = new QWidget(editList_);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);

        const auto severity = session->state() == RemoteEditSession::State::Failed
                                  ? Theme::Severity::Error
                              : session->state() == RemoteEditSession::State::Conflict
                                  ? Theme::Severity::Warning
                                  : Theme::Severity::Info;
        const auto colors = Theme::noticeColors(palette(), severity);
        row->setAutoFillBackground(true);
        QPalette rowPalette = row->palette();
        rowPalette.setColor(QPalette::Window, colors.background);
        row->setPalette(rowPalette);

        const QString status = [&] {
            switch (session->state()) {
                case RemoteEditSession::State::Editing: return QString("en cours d'édition");
                case RemoteEditSession::State::Uploading: return QString("envoi…");
                case RemoteEditSession::State::Conflict:
                    return QString("modifié sur le serveur depuis l'ouverture");
                case RemoteEditSession::State::Saved: return QString("enregistré");
                case RemoteEditSession::State::Failed:
                    return QString::fromStdString(session->error());
            }
            return QString();
        }();

        auto* label = new QLabel(
            QString::fromStdString(session->entry().name) + " — " + status, row
        );
        QPalette labelPalette = label->palette();
        labelPalette.setColor(QPalette::WindowText, colors.text);
        label->setPalette(labelPalette);
        rowLayout->addWidget(label, 1);

        if (session->state() == RemoteEditSession::State::Conflict) {
            // Les trois issues, côte à côte : écraser, reprendre, déposer une copie.
            auto* overwrite = new QPushButton("Écraser", row);
            auto* reload = new QPushButton("Recharger", row);
            auto* copy = new QPushButton("Copie", row);
            rowLayout->addWidget(overwrite);
            rowLayout->addWidget(reload);
            rowLayout->addWidget(copy);
            connect(overwrite, &QPushButton::clicked, session, [session] { session->overwrite(); });
            connect(reload, &QPushButton::clicked, session, [session] { session->reload(); });
            connect(copy, &QPushButton::clicked, session, [session] { session->saveAsCopy(); });
        }

        auto* close = new QPushButton("Fermer", row);
        rowLayout->addWidget(close);
        connect(close, &QPushButton::clicked, this, [this, session] { model_->closeEdit(session); });

        layout->addWidget(row);
    }
}

}  // namespace termix
