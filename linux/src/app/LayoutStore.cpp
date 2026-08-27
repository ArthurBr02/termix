#include "app/LayoutStore.hpp"

#include <algorithm>
#include <cctype>

namespace termix {

namespace {

std::string trimmed(const std::string& text) {
    const auto begin = std::find_if(text.begin(), text.end(), [](unsigned char c) { return !std::isspace(c); });
    const auto end =
        std::find_if(text.rbegin(), text.rend(), [](unsigned char c) { return !std::isspace(c); }).base();
    return begin < end ? std::string(begin, end) : std::string{};
}

}  // namespace

LayoutStore::LayoutStore(JsonStore store, QObject* parent) : QObject(parent), store_(std::move(store)) {}

void LayoutStore::load() {
    if (hasLoaded_) return;
    hasLoaded_ = true;

    const auto result = store_.load<LayoutsDocument>();
    // Un fichier illisible ne doit pas empêcher l'app de servir de terminal : on signale et on
    // continue avec une liste vide, sans jamais réécrire par-dessus.
    if (!result.ok()) {
        layouts_.clear();
        lastError_ = QString::fromStdString(result.error().message());
        emit layoutsChanged();
        return;
    }
    layouts_ = result.value() ? result.value()->layouts : std::vector<GridLayout>{};
    lastError_.reset();
    emit layoutsChanged();
}

void LayoutStore::save(GridLayout layout, const std::string& name) {
    layout.id = Uuid::random();
    layout.name = trimmed(name);
    if (layout.name.empty()) layout.name = "Disposition " + std::to_string(layouts_.size() + 1);

    layouts_.push_back(std::move(layout));
    persist();
}

void LayoutStore::rename(const Uuid& layoutID, const std::string& name) {
    const auto it = std::find_if(layouts_.begin(), layouts_.end(), [&](const GridLayout& l) { return l.id == layoutID; });
    if (it == layouts_.end()) return;
    it->name = name;
    persist();
}

void LayoutStore::remove(const Uuid& layoutID) {
    std::erase_if(layouts_, [&](const GridLayout& l) { return l.id == layoutID; });
    persist();
}

LayoutsDocument LayoutStore::snapshot() const {
    LayoutsDocument document;
    document.layouts = layouts_;
    return document;
}

void LayoutStore::adopt(LayoutsDocument document) {
    layouts_ = std::move(document.layouts);
    persist();
}

void LayoutStore::persist() {
    LayoutsDocument document;
    document.layouts = layouts_;
    const auto result = store_.save(document);
    if (!result.ok()) {
        lastError_ = QString::fromStdString(result.error().message());
    } else {
        lastError_.reset();
    }
    emit layoutsChanged();
}

}  // namespace termix
