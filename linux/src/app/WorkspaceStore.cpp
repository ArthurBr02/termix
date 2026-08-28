#include "app/WorkspaceStore.hpp"

#include "support/Iso8601.hpp"
#include "support/NaturalOrder.hpp"

#include <algorithm>
#include <ctime>

namespace termix {

WorkspaceStore::WorkspaceStore(JsonStore store, QObject* parent) : QObject(parent), store_(std::move(store)) {}

const Workspace* WorkspaceStore::find(const Uuid& id) const {
    const auto it = std::find_if(workspaces_.begin(), workspaces_.end(), [&](const Workspace& w) { return w.id == id; });
    return it == workspaces_.end() ? nullptr : &*it;
}

const Workspace* WorkspaceStore::mostRecent() const {
    const Workspace* best = nullptr;
    for (const auto& workspace : workspaces_) {
        if (!workspace.lastOpened) continue;
        // Format ISO-8601 à largeur fixe : l'ordre lexicographique est l'ordre chronologique.
        if (!best || *workspace.lastOpened > *best->lastOpened) best = &workspace;
    }
    return best;
}

void WorkspaceStore::load() {
    if (hasLoaded_) return;
    hasLoaded_ = true;

    const auto result = store_.load<WorkspacesDocument>();
    if (!result.ok()) {
        workspaces_.clear();
        lastError_ = QString::fromStdString(result.error().message());
        emit workspacesChanged();
        return;
    }
    workspaces_ = result.value() ? result.value()->workspaces : std::vector<Workspace>{};
    lastError_.reset();
    sort();
    emit workspacesChanged();
}

void WorkspaceStore::save(Workspace workspace) {
    const auto it = std::find_if(workspaces_.begin(), workspaces_.end(), [&](const Workspace& w) { return w.id == workspace.id; });
    if (it != workspaces_.end()) {
        *it = std::move(workspace);
    } else {
        workspaces_.push_back(std::move(workspace));
    }
    sort();
    persist();
}

void WorkspaceStore::rename(const Uuid& id, const std::string& name) {
    const auto it = std::find_if(workspaces_.begin(), workspaces_.end(), [&](const Workspace& w) { return w.id == id; });
    if (it == workspaces_.end()) return;
    it->name = name;
    sort();
    persist();
}

void WorkspaceStore::remove(const Uuid& id) {
    std::erase_if(workspaces_, [&](const Workspace& w) { return w.id == id; });
    persist();
}

void WorkspaceStore::markOpened(const Uuid& id) {
    const auto it = std::find_if(workspaces_.begin(), workspaces_.end(), [&](const Workspace& w) { return w.id == id; });
    if (it == workspaces_.end()) return;
    it->lastOpened = Iso8601::format(std::time(nullptr));
    persist();
}

WorkspacesDocument WorkspaceStore::snapshot() const {
    WorkspacesDocument document;
    document.workspaces = workspaces_;
    return document;
}

void WorkspaceStore::adopt(WorkspacesDocument document) {
    workspaces_ = std::move(document.workspaces);
    sort();
    persist();
}

void WorkspaceStore::sort() {
    std::ranges::sort(workspaces_, [](const Workspace& a, const Workspace& b) {
        return NaturalOrder::less(a.name, b.name);
    });
}

void WorkspaceStore::persist() {
    WorkspacesDocument document;
    document.workspaces = workspaces_;
    const auto result = store_.save(document);
    if (!result.ok()) {
        lastError_ = QString::fromStdString(result.error().message());
    } else {
        lastError_.reset();
    }
    emit workspacesChanged();
}

}  // namespace termix
