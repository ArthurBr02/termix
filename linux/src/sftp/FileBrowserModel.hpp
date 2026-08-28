#pragma once

#include "sftp/RemoteEditSession.hpp"
#include "sftp/SFTPService.hpp"
#include "sftp/TransferQueue.hpp"
#include "ssh/TermixHost.hpp"

#include <QObject>
#include <QPointer>
#include <QString>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace termix {

/// L'état des deux volets du navigateur de fichiers : le dossier local, le dossier distant, ce qui
/// est sélectionné de part et d'autre, et les transferts en cours.
///
/// Sans interface : c'est ce qui permet d'éprouver la navigation, les erreurs et les transferts
/// sans ouvrir de fenêtre.
class FileBrowserModel : public QObject {
    Q_OBJECT

public:
    struct LocalEntry {
        std::string name;
        std::string path;
        std::uint64_t size = 0;
        bool isDirectory = false;
        std::optional<std::uint32_t> modified;

        friend bool operator==(const LocalEntry&, const LocalEntry&) = default;

        [[nodiscard]] bool isHidden() const { return name.starts_with("."); }
    };

    FileBrowserModel(TermixHost host, SFTPService* service, QObject* parent = nullptr);

    [[nodiscard]] const TermixHost& host() const { return host_; }
    [[nodiscard]] TransferQueue& transfers() { return transfers_; }

    // Volet distant.
    [[nodiscard]] const std::string& remotePath() const { return remotePath_; }
    [[nodiscard]] const std::vector<SFTPService::Entry>& remoteEntries() const { return remoteEntries_; }
    [[nodiscard]] bool isLoading() const { return isLoading_; }
    [[nodiscard]] const std::optional<std::string>& lastError() const { return lastError_; }

    void connectToHost();
    void reloadRemote();
    void openRemote(const SFTPService::Entry& entry);
    void navigateRemote(const std::string& path);
    void remoteParent();
    void createRemoteDirectory(const std::string& name);
    void renameRemote(const SFTPService::Entry& entry, const std::string& name);
    void removeRemote(const SFTPService::Entry& entry);
    void setRemotePermissions(std::uint32_t mode, const SFTPService::Entry& entry);

    // Volet local.
    [[nodiscard]] const std::string& localPath() const { return localPath_; }
    [[nodiscard]] const std::vector<LocalEntry>& localEntries() const { return localEntries_; }
    void setLocalPath(std::string path);
    void reloadLocal();
    void localParent();

    [[nodiscard]] bool showsHiddenFiles() const { return showsHiddenFiles_; }
    void setShowsHiddenFiles(bool shown);

    // Transferts.
    void upload(const LocalEntry& entry);
    /// Dépôt venu du gestionnaire de fichiers : les chemins arrivent tout faits, sans passer par le
    /// volet local.
    void uploadPaths(const std::vector<std::string>& paths);
    void download(const SFTPService::Entry& entry);

    /// Ouvre un fichier distant dans l'éditeur, et garde la session pour trancher un conflit.
    void edit(const SFTPService::Entry& entry);
    [[nodiscard]] const std::vector<RemoteEditSession*>& editSessions() const { return editSessions_; }
    void closeEdit(RemoteEditSession* session);

signals:
    void remoteChanged();
    void localChanged();
    void editSessionsChanged();

private:
    /// Rafraîchit les deux volets quand la file se vide, plutôt qu'à chaque fichier.
    void refreshWhenIdle();
    [[nodiscard]] std::string remoteChild(const std::string& name) const;

    TermixHost host_;
    QPointer<SFTPService> service_;
    TransferQueue transfers_;

    std::string remotePath_ = ".";
    std::vector<SFTPService::Entry> remoteEntries_;
    bool isLoading_ = false;
    std::optional<std::string> lastError_;

    std::string localPath_;
    std::vector<LocalEntry> localEntries_;

    bool showsHiddenFiles_ = false;
    bool refreshPending_ = false;
    std::vector<RemoteEditSession*> editSessions_;
};

}  // namespace termix
