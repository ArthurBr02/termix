#include "ssh/HostStore.hpp"

#include "ssh/ControlSocket.hpp"
#include "support/Iso8601.hpp"
#include "support/NaturalOrder.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <set>
#include <unordered_set>

namespace termix {

namespace {

std::string trimmed(const std::string& text) {
    const auto isBlank = [](unsigned char c) { return std::isspace(c) != 0; };
    const auto first = std::find_if_not(text.begin(), text.end(), isBlank);
    const auto last = std::find_if_not(text.rbegin(), text.rend(), isBlank).base();
    return first < last ? std::string(first, last) : std::string{};
}

}  // namespace

HostStore::HostStore(JsonStore store) : store_(std::move(store)) {}

void HostStore::setOnChange(std::function<void()> onChange) { onChange_ = std::move(onChange); }

void HostStore::notify() const {
    if (onChange_) onChange_();
}

const TermixHost* HostStore::find(const Uuid& id) const {
    const auto it = std::ranges::find_if(hosts_, [&](const TermixHost& host) { return host.id == id; });
    return it == hosts_.end() ? nullptr : &*it;
}

SSHCommandBuilder::Resolve HostStore::resolver() const {
    return [this](const Uuid& id) -> std::optional<TermixHost> {
        const auto* host = find(id);
        if (!host) return std::nullopt;
        return *host;
    };
}

void HostStore::load() {
    if (hasLoaded_) return;
    hasLoaded_ = true;

    const auto result = store_.load<HostsDocument>();
    if (!result.ok()) {
        // Un fichier illisible ne doit pas empêcher l'app de servir de terminal : on signale, et
        // surtout on ne réécrit jamais par-dessus.
        hosts_.clear();
        lastError_ = result.error().message();
        notify();
        return;
    }
    hosts_ = result.value() ? result.value()->hosts : std::vector<TermixHost>{};
    lastError_.reset();
    sort();
    notify();
}

bool HostStore::save(TermixHost host) {
    host.category = normalized(host.category);

    const auto* existing = find(host.id);
    const std::optional<TermixHost> previous = existing ? std::optional<TermixHost>{*existing} : std::nullopt;

    const auto it = std::ranges::find_if(hosts_, [&](const TermixHost& h) { return h.id == host.id; });
    if (it != hosts_.end()) {
        *it = host;
    } else {
        hosts_.push_back(host);
    }
    sort();
    persist();

    if (!previous) return false;
    return SSHCommandBuilder::requiresFreshControlMaster(*previous, host, resolver());
}

void HostStore::remove(const Uuid& id) {
    std::erase_if(hosts_, [&](const TermixHost& host) { return host.id == id; });
    // Un rebond qui pointait vers l'hôte supprimé rendrait ses hôtes injoignables avec une erreur
    // obscure ; on préfère le retirer et le dire dans la fiche.
    for (auto& host : hosts_) {
        if (host.proxyJumpID == id) host.proxyJumpID.reset();
    }
    persist();
}

void HostStore::markConnected(const Uuid& id) {
    const auto it = std::ranges::find_if(hosts_, [&](const TermixHost& host) { return host.id == id; });
    if (it == hosts_.end()) return;
    it->lastConnected = Iso8601::format(std::time(nullptr));
    persist();
}

void HostStore::setProduction(bool isProduction, const Uuid& id) {
    const auto it = std::ranges::find_if(hosts_, [&](const TermixHost& host) { return host.id == id; });
    if (it == hosts_.end()) return;
    it->isProduction = isProduction;
    persist();
}

std::vector<std::string> HostStore::categories() const {
    std::set<std::string, decltype(&NaturalOrder::less)> unique(&NaturalOrder::less);
    for (const auto& host : hosts_) {
        if (host.category && !host.category->empty()) unique.insert(*host.category);
    }
    return {unique.begin(), unique.end()};
}

std::vector<TermixHost> HostStore::hostsIn(const std::optional<std::string>& category) const {
    std::vector<TermixHost> matching;
    for (const auto& host : hosts_) {
        if (host.category == category) matching.push_back(host);
    }
    return matching;
}

void HostStore::setCategory(std::optional<std::string> category, const Uuid& id) {
    const auto it = std::ranges::find_if(hosts_, [&](const TermixHost& host) { return host.id == id; });
    if (it == hosts_.end()) return;
    it->category = normalized(category);
    persist();
}

void HostStore::renameCategory(const std::string& category, const std::string& newName) {
    const auto target = normalized(newName);
    if (!target || *target == category) return;

    bool changed = false;
    for (auto& host : hosts_) {
        if (host.category != category) continue;
        host.category = target;
        changed = true;
    }
    if (changed) persist();
}

void HostStore::clearCategory(const std::string& category) {
    bool changed = false;
    for (auto& host : hosts_) {
        if (host.category != category) continue;
        host.category.reset();
        changed = true;
    }
    if (changed) persist();
}

std::optional<std::string> HostStore::normalized(const std::optional<std::string>& category) {
    if (!category) return std::nullopt;
    const auto clean = trimmed(*category);
    if (clean.empty()) return std::nullopt;
    return clean;
}

std::vector<TermixHost> HostStore::possibleJumpHosts(const TermixHost& host) const {
    const auto chainFrom = [this](const Uuid& start) {
        std::unordered_set<Uuid> visited;
        std::optional<Uuid> next = start;
        while (next && visited.insert(*next).second) {
            const auto* current = find(*next);
            next = current ? current->proxyJumpID : std::nullopt;
        }
        return visited;
    };

    std::vector<TermixHost> candidates;
    for (const auto& candidate : hosts_) {
        if (candidate.id == host.id) continue;
        if (chainFrom(candidate.id).contains(host.id)) continue;
        candidates.push_back(candidate);
    }
    return candidates;
}

Result<SSHTarget, SSHCommandBuilder::BuildError> HostStore::target(
    const Uuid& id, std::optional<std::string> initialDirectory
) {
    const auto* host = find(id);
    if (!host) return fail(SSHCommandBuilder::BuildError::unknownHost());

    auto arguments =
        SSHCommandBuilder::arguments(*host, resolver(), std::move(initialDirectory), controlPath());
    if (!arguments.ok()) return fail(arguments.error());

    return SSHTarget{id, host->name, std::move(arguments.value())};
}

std::optional<ControlEndpoint> HostStore::controlEndpoint(const Uuid& id) {
    const auto* host = find(id);
    if (!host) return std::nullopt;
    const auto path = controlPath();
    if (!path) return std::nullopt;

    auto endpoint = SSHCommandBuilder::controlEndpoint(*host, *path);
    if (!endpoint.ok()) return std::nullopt;
    return endpoint.value();
}

std::optional<std::string> HostStore::controlPath() {
    const auto prepared = ControlSocket::prepared();
    if (!prepared.ok()) {
        multiplexingError_ = "canal de contrôle indisponible : " + prepared.error().message();
        return std::nullopt;
    }
    multiplexingError_.reset();
    return prepared.value();
}

HostsDocument HostStore::snapshot() const {
    HostsDocument document;
    document.hosts = hosts_;
    return document;
}

void HostStore::adopt(HostsDocument document) {
    hosts_ = std::move(document.hosts);
    for (auto& host : hosts_) host.category = normalized(host.category);
    sort();
    persist();
}

void HostStore::sort() {
    std::ranges::sort(hosts_, [](const TermixHost& a, const TermixHost& b) {
        return NaturalOrder::less(a.name, b.name);
    });
}

void HostStore::persist() {
    const auto result = store_.save(snapshot());
    if (!result.ok()) {
        lastError_ = result.error().message();
    } else {
        lastError_.reset();
    }
    notify();
}

}  // namespace termix
