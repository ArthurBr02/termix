#include "app/SessionManager.hpp"

namespace termix {

SessionManager::SessionManager(QObject* parent) : QObject(parent) {}

TerminalSession* SessionManager::session(const Uuid& cellID) const {
    const auto it = sessions_.find(cellID);
    return it == sessions_.end() ? nullptr : it->second.get();
}

TerminalSession* SessionManager::start(PaneKind kind, const Uuid& cellID, std::optional<QString> directory) {
    if (const auto it = sessions_.find(cellID); it != sessions_.end()) {
        if (it->second->kind() == kind && it->second->state() == TerminalSession::State::Running) {
            return it->second.get();
        }
        it->second->terminate();
    }
    auto session = std::make_unique<TerminalSession>(std::move(kind));
    auto* raw = session.get();
    raw->widget()->setOptionAsMeta(optionAsMeta_);
    sessions_[cellID] = std::move(session);
    raw->start(std::move(directory));
    return raw;
}

void SessionManager::discard(const Uuid& cellID) {
    const auto it = sessions_.find(cellID);
    if (it == sessions_.end()) return;
    it->second->terminate();
    sessions_.erase(it);
}

void SessionManager::remap(const std::vector<Uuid>& previous, const std::vector<Uuid>& next) {
    std::vector<std::unique_ptr<TerminalSession>> carried;
    for (const auto& id : previous) {
        auto it = sessions_.find(id);
        if (it == sessions_.end()) continue;
        carried.push_back(std::move(it->second));
        sessions_.erase(it);
    }
    for (size_t i = next.size(); i < carried.size(); ++i) {
        if (carried[i]) carried[i]->terminate();
    }

    sessions_.clear();
    for (size_t i = 0; i < next.size() && i < carried.size(); ++i) {
        sessions_[next[i]] = std::move(carried[i]);
    }
}

void SessionManager::setOptionAsMeta(bool enabled) {
    optionAsMeta_ = enabled;
    for (auto& [id, session] : sessions_) session->widget()->setOptionAsMeta(enabled);
}

void SessionManager::discardAll() {
    for (auto& [id, session] : sessions_) session->terminate();
    sessions_.clear();
}

}  // namespace termix
