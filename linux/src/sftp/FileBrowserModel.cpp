#include "sftp/FileBrowserModel.hpp"

#include "support/NaturalOrder.hpp"

#include <QDir>
#include <QFileInfo>
#include <QTimer>

#include <algorithm>
#include <filesystem>

namespace termix {

FileBrowserModel::FileBrowserModel(TermixHost host, SFTPService* service, QObject* parent)
    : QObject(parent), host_(std::move(host)), service_(service), transfers_(this) {
    localPath_ = QDir::homePath().toStdString();
    reloadLocal();
}

std::string FileBrowserModel::remoteChild(const std::string& name) const {
    return remotePath_.ends_with("/") ? remotePath_ + name : remotePath_ + "/" + name;
}

// MARK: - Volet distant

void FileBrowserModel::connectToHost() {
    if (!remoteEntries_.empty() || !service_) return;

    service_->realPath(".", [this](auto resolved) {
        if (!resolved.ok()) {
            lastError_ = resolved.error().message();
            emit remoteChanged();
            return;
        }
        remotePath_ = resolved.value();
        reloadRemote();
    });
}

void FileBrowserModel::reloadRemote() {
    if (!service_) return;
    isLoading_ = true;
    emit remoteChanged();

    service_->listDirectory(remotePath_, [this](auto listed) {
        isLoading_ = false;
        if (!listed.ok()) {
            lastError_ = listed.error().message();
            emit remoteChanged();
            return;
        }

        remoteEntries_.clear();
        for (const auto& entry : listed.value()) {
            if (!showsHiddenFiles_ && entry.isHidden()) continue;
            remoteEntries_.push_back(entry);
        }
        lastError_.reset();
        emit remoteChanged();
    });
}

void FileBrowserModel::openRemote(const SFTPService::Entry& entry) {
    if (!entry.isDirectory() && !entry.isSymlink()) return;
    navigateRemote(entry.path);
}

void FileBrowserModel::navigateRemote(const std::string& path) {
    const auto previous = remotePath_;
    remotePath_ = path;

    if (!service_) return;
    isLoading_ = true;
    emit remoteChanged();

    service_->listDirectory(remotePath_, [this, previous](auto listed) {
        isLoading_ = false;
        if (!listed.ok()) {
            // Un lien symbolique vers un fichier, ou un dossier sans droit de lecture : on revient
            // plutôt que de laisser le volet vide sans explication.
            lastError_ = listed.error().message();
            remotePath_ = previous;
            emit remoteChanged();
            return;
        }

        remoteEntries_.clear();
        for (const auto& entry : listed.value()) {
            if (!showsHiddenFiles_ && entry.isHidden()) continue;
            remoteEntries_.push_back(entry);
        }
        lastError_.reset();
        emit remoteChanged();
    });
}

void FileBrowserModel::remoteParent() {
    const auto slash = remotePath_.find_last_of('/');
    if (slash == std::string::npos || slash == 0) return navigateRemote("/");
    navigateRemote(remotePath_.substr(0, slash));
}

void FileBrowserModel::createRemoteDirectory(const std::string& name) {
    if (!service_) return;
    service_->createDirectory(remoteChild(name), [this](auto created) {
        if (!created.ok()) {
            lastError_ = created.error().message();
            emit remoteChanged();
            return;
        }
        reloadRemote();
    });
}

void FileBrowserModel::renameRemote(const SFTPService::Entry& entry, const std::string& name) {
    if (!service_) return;
    service_->rename(entry.path, remoteChild(name), [this](auto renamed) {
        if (!renamed.ok()) {
            lastError_ = renamed.error().message();
            emit remoteChanged();
            return;
        }
        reloadRemote();
    });
}

void FileBrowserModel::removeRemote(const SFTPService::Entry& entry) {
    if (!service_) return;
    service_->remove(entry, [this](auto removed) {
        if (!removed.ok()) {
            lastError_ = removed.error().message();
            emit remoteChanged();
            return;
        }
        reloadRemote();
    });
}

void FileBrowserModel::setRemotePermissions(std::uint32_t mode, const SFTPService::Entry& entry) {
    if (!service_) return;
    service_->setPermissions(mode, entry.path, [this](auto changed) {
        if (!changed.ok()) {
            lastError_ = changed.error().message();
            emit remoteChanged();
            return;
        }
        reloadRemote();
    });
}

// MARK: - Volet local

void FileBrowserModel::setLocalPath(std::string path) {
    localPath_ = std::move(path);
    reloadLocal();
}

void FileBrowserModel::reloadLocal() {
    namespace fs = std::filesystem;
    localEntries_.clear();

    std::error_code code;
    for (const auto& item : fs::directory_iterator(localPath_, code)) {
        if (code) break;
        const QFileInfo info(QString::fromStdString(item.path().string()));
        LocalEntry entry;
        entry.name = item.path().filename().string();
        entry.path = item.path().string();
        entry.isDirectory = info.isDir();
        entry.size = entry.isDirectory ? 0 : static_cast<std::uint64_t>(info.size());
        entry.modified = static_cast<std::uint32_t>(info.lastModified().toSecsSinceEpoch());
        if (!showsHiddenFiles_ && entry.isHidden()) continue;
        localEntries_.push_back(std::move(entry));
    }

    // Même règle que le volet distant : les dossiers d'abord, puis l'ordre naturel.
    std::ranges::sort(localEntries_, [](const LocalEntry& left, const LocalEntry& right) {
        if (left.isDirectory != right.isDirectory) return left.isDirectory;
        return NaturalOrder::less(left.name, right.name);
    });
    emit localChanged();
}

void FileBrowserModel::localParent() {
    const QDir directory(QString::fromStdString(localPath_));
    QDir parent(directory);
    if (!parent.cdUp()) return;
    setLocalPath(parent.absolutePath().toStdString());
}

void FileBrowserModel::setShowsHiddenFiles(bool shown) {
    if (showsHiddenFiles_ == shown) return;
    showsHiddenFiles_ = shown;
    reloadLocal();
    reloadRemote();
}

// MARK: - Transferts

void FileBrowserModel::upload(const LocalEntry& entry) {
    if (!service_) return;
    const auto destination = remoteChild(entry.name);
    auto* service = service_.data();
    const auto source = entry.path;
    const bool isDirectory = entry.isDirectory;

    transfers_.enqueue(
        TransferQueue::Direction::Upload, entry.name, destination,
        [service, source, destination, isDirectory](auto progress, auto done, auto cancel) {
            if (isDirectory) {
                service->uploadDirectory(source, destination, progress, done, cancel);
            } else {
                service->upload(source, destination, progress, done, cancel);
            }
        }
    );
    refreshWhenIdle();
}

void FileBrowserModel::uploadPaths(const std::vector<std::string>& paths) {
    namespace fs = std::filesystem;
    for (const auto& path : paths) {
        std::error_code code;
        if (!fs::exists(path, code)) continue;
        LocalEntry entry;
        entry.name = fs::path(path).filename().string();
        entry.path = path;
        entry.isDirectory = fs::is_directory(path, code);
        upload(entry);
    }
}

void FileBrowserModel::download(const SFTPService::Entry& entry) {
    if (!service_) return;
    const auto destination = localPath_ + "/" + entry.name;
    auto* service = service_.data();
    const auto source = entry.path;
    const bool isDirectory = entry.isDirectory();

    transfers_.enqueue(
        TransferQueue::Direction::Download, entry.name, destination,
        [service, source, destination, isDirectory](auto progress, auto done, auto cancel) {
            if (isDirectory) {
                service->downloadDirectory(source, destination, progress, done, cancel);
            } else {
                service->download(source, destination, progress, done, cancel);
            }
        }
    );
    refreshWhenIdle();
}

void FileBrowserModel::refreshWhenIdle() {
    if (refreshPending_) return;
    refreshPending_ = true;

    // Un seul rafraîchissement à la fin, et non un par fichier : déposer trente fichiers ne doit pas
    // relister le dossier trente fois.
    auto* poll = new QTimer(this);
    poll->setInterval(400);
    connect(poll, &QTimer::timeout, this, [this, poll] {
        if (transfers_.hasActivity()) return;
        poll->stop();
        poll->deleteLater();
        refreshPending_ = false;
        reloadLocal();
        reloadRemote();
    });
    poll->start();
}

// MARK: - Édition distante

void FileBrowserModel::edit(const SFTPService::Entry& entry) {
    if (!service_) return;
    RemoteEditSession::open(entry, service_.data(), host_.id, [this](auto opened) {
        if (!opened.ok()) {
            lastError_ = opened.error().message();
            emit remoteChanged();
            return;
        }
        auto* session = opened.value();
        session->setParent(this);
        editSessions_.push_back(session);
        connect(session, &RemoteEditSession::stateChanged, this, &FileBrowserModel::editSessionsChanged);
        RemoteEditSession::openInEditor(session->localPath());
        emit editSessionsChanged();
    }, this);
}

void FileBrowserModel::closeEdit(RemoteEditSession* session) {
    const auto it = std::ranges::find(editSessions_, session);
    if (it == editSessions_.end()) return;
    (*it)->stop();
    (*it)->deleteLater();
    editSessions_.erase(it);
    emit editSessionsChanged();
}

}  // namespace termix
