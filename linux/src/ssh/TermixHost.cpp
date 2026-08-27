#include "ssh/TermixHost.hpp"

#include "support/JsonDate.hpp"
#include "support/JsonOptional.hpp"

#include <nlohmann/json.hpp>

namespace termix {

std::string TermixHost::subtitle() const {
    std::string result;
    if (user && !user->empty()) result += *user + " · ";
    result += hostName;
    if (port && *port != 22) result += " · port " + std::to_string(*port);
    return result;
}

void to_json(nlohmann::json& json, const TermixHost& host) {
    json = nlohmann::json{
        {"id", host.id},
        {"name", host.name},
        {"hostName", host.hostName},
        {"extraOptions", host.extraOptions},
        {"forwardAgent", host.forwardAgent},
        {"isProduction", host.isProduction},
    };
    setIfPresent(json, "user", host.user);
    setIfPresent(json, "port", host.port);
    setIfPresent(json, "identityFile", host.identityFile);
    setIfPresent(json, "proxyJumpID", host.proxyJumpID);
    setIfPresent(json, "symbolName", host.symbolName);
    setIfPresent(json, "lastConnected", host.lastConnected);
    setIfPresent(json, "note", host.note);
    setIfPresent(json, "category", host.category);
}

void from_json(const nlohmann::json& json, TermixHost& host) {
    host.id = json.at("id").get<Uuid>();
    host.name = json.at("name").get<std::string>();
    host.hostName = json.at("hostName").get<std::string>();
    host.extraOptions = json.value("extraOptions", std::vector<std::string>{});
    // Défaut à `true` et non `false` : une fiche d'avant l'option transférait déjà l'agent par le
    // `Host *` du `ssh_config`, la relire décochée le lui retirerait sans prévenir.
    host.forwardAgent = json.value("forwardAgent", true);
    host.isProduction = json.value("isProduction", false);
    host.user = getIfPresent<std::string>(json, "user");
    host.port = getIfPresent<int>(json, "port");
    host.identityFile = getIfPresent<std::string>(json, "identityFile");
    host.proxyJumpID = getIfPresent<Uuid>(json, "proxyJumpID");
    host.symbolName = getIfPresent<std::string>(json, "symbolName");
    host.lastConnected = readOptionalDate(json, "lastConnected");
    host.note = getIfPresent<std::string>(json, "note");
    host.category = getIfPresent<std::string>(json, "category");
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
