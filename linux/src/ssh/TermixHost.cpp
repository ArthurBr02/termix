#include "ssh/TermixHost.hpp"

#include "support/JsonDate.hpp"

#include <nlohmann/json.hpp>

namespace termix {

std::string TermixHost::subtitle() const {
    std::string result;
    if (user && !user->empty()) result += *user + " · ";
    result += hostName;
    if (port && *port != 22) result += " · port " + std::to_string(*port);
    return result;
}

namespace {

/// Comme `encodeIfPresent` / `decodeIfPresent` côté Swift : une clé absente pour un champ
/// optionnel vide, jamais une valeur `null` — c'est ainsi que macOS écrit ses propres fichiers, et
/// ce que ses tests figés attendent en lecture.
template <typename T>
void setIfPresent(nlohmann::json& json, const char* key, const std::optional<T>& value) {
    if (value) json[key] = *value;
}

template <typename T>
std::optional<T> getIfPresent(const nlohmann::json& json, const char* key) {
    if (!json.contains(key) || json.at(key).is_null()) return std::nullopt;
    return json.at(key).get<T>();
}

}  // namespace

void to_json(nlohmann::json& json, const TermixHost& host) {
    json = nlohmann::json{
        {"id", host.id},
        {"name", host.name},
        {"hostName", host.hostName},
        {"extraOptions", host.extraOptions},
        {"isProduction", host.isProduction},
    };
    setIfPresent(json, "user", host.user);
    setIfPresent(json, "port", host.port);
    setIfPresent(json, "identityFile", host.identityFile);
    setIfPresent(json, "proxyJumpID", host.proxyJumpID);
    setIfPresent(json, "symbolName", host.symbolName);
    setIfPresent(json, "lastConnected", host.lastConnected);
    setIfPresent(json, "note", host.note);
}

void from_json(const nlohmann::json& json, TermixHost& host) {
    host.id = json.at("id").get<Uuid>();
    host.name = json.at("name").get<std::string>();
    host.hostName = json.at("hostName").get<std::string>();
    host.extraOptions = json.value("extraOptions", std::vector<std::string>{});
    host.isProduction = json.value("isProduction", false);
    host.user = getIfPresent<std::string>(json, "user");
    host.port = getIfPresent<int>(json, "port");
    host.identityFile = getIfPresent<std::string>(json, "identityFile");
    host.proxyJumpID = getIfPresent<Uuid>(json, "proxyJumpID");
    host.symbolName = getIfPresent<std::string>(json, "symbolName");
    host.lastConnected = readOptionalDate(json, "lastConnected");
    host.note = getIfPresent<std::string>(json, "note");
}

void to_json(nlohmann::json& json, const HostsDocument& document) {
    json = nlohmann::json{
        {"schemaVersion", document.schemaVersion},
        {"hosts", document.hosts},
    };
}

void from_json(const nlohmann::json& json, HostsDocument& document) {
    document.schemaVersion = json.at("schemaVersion").get<int>();
    document.hosts = json.at("hosts").get<std::vector<TermixHost>>();
}

}  // namespace termix
