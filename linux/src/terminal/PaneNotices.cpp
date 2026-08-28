#include "terminal/PaneNotices.hpp"

#include <QTimer>

#include <algorithm>

namespace termix {

PaneNotices::PaneNotices(QObject* parent) : QObject(parent) {}

std::vector<PaneNotices::Notice> PaneNotices::in(const Uuid& cellID) const {
    const auto it = byCell_.find(cellID);
    return it == byCell_.end() ? std::vector<Notice>{} : it->second;
}

Uuid PaneNotices::post(
    QString message, Kind kind, const Uuid& cellID, std::optional<double> progress, Action action
) {
    const Notice notice{Uuid::random(), kind, std::move(message), progress, action};
    byCell_[cellID].push_back(notice);
    scheduleDismissal(notice, cellID);
    emit changed(cellID);
    return notice.id;
}

void PaneNotices::update(const Uuid& id, const Uuid& cellID, const QString& message, Kind kind) {
    const auto cell = byCell_.find(cellID);
    if (cell == byCell_.end()) return;
    const auto it = std::ranges::find_if(cell->second, [&](const Notice& n) { return n.id == id; });
    if (it == cell->second.end()) return;

    it->message = message;
    it->kind = kind;
    scheduleDismissal(*it, cellID);
    emit changed(cellID);
}

void PaneNotices::dismiss(const Uuid& id, const Uuid& cellID) {
    const auto cell = byCell_.find(cellID);
    if (cell == byCell_.end()) return;
    const auto removed = std::erase_if(cell->second, [&](const Notice& n) { return n.id == id; });
    if (removed > 0) emit changed(cellID);
}

void PaneNotices::clear(const Uuid& cellID) {
    if (byCell_.erase(cellID) > 0) emit changed(cellID);
}

void PaneNotices::scheduleDismissal(const Notice& notice, const Uuid& cellID) {
    if (notice.kind != Kind::Info && notice.kind != Kind::Success) return;
    QTimer::singleShot(transientLifetimeMs, this, [this, notice, cellID] {
        // Le bandeau a pu être remplacé entre-temps : on ne retire que celui qu'on a vu.
        const auto cell = byCell_.find(cellID);
        if (cell == byCell_.end()) return;
        if (std::ranges::find(cell->second, notice) == cell->second.end()) return;
        dismiss(notice.id, cellID);
    });
}

}  // namespace termix
