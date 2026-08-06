#pragma once

#include "app/Workspace.hpp"
#include "support/JsonStore.hpp"
#include "support/Uuid.hpp"

#include <QObject>
#include <QString>

#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Les workspaces enregistrés, partagés par toutes les fenêtres.
class WorkspaceStore : public QObject {
    Q_OBJECT

public:
    explicit WorkspaceStore(JsonStore store = JsonStore(), QObject* parent = nullptr);

    void load();

    [[nodiscard]] const std::vector<Workspace>& workspaces() const { return workspaces_; }
    [[nodiscard]] const std::optional<QString>& lastError() const { return lastError_; }
    [[nodiscard]] const Workspace* find(const Uuid& id) const;
    /// Le dernier workspace ouvert, proposé au lancement.
    [[nodiscard]] const Workspace* mostRecent() const;

    void save(Workspace workspace);
    void rename(const Uuid& id, const std::string& name);
    void remove(const Uuid& id);
    /// Note l'ouverture, pour pouvoir reproposer le dernier workspace au lancement suivant.
    void markOpened(const Uuid& id);

    [[nodiscard]] WorkspacesDocument snapshot() const;
    void adopt(WorkspacesDocument document);

signals:
    void workspacesChanged();

private:
    void sort();
    void persist();

    JsonStore store_;
    std::vector<Workspace> workspaces_;
    std::optional<QString> lastError_;
    bool hasLoaded_ = false;
};

}  // namespace termix
