#include "ssh/TermixHost.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <nlohmann/json.hpp>

#include <string>

using namespace termix;

namespace {

HostsDocument decode(const std::string& text) { return nlohmann::json::parse(text).get<HostsDocument>(); }

}  // namespace

TEST_CASE("Une fiche neuve transfère l'agent", "[TermixHost]") {
    TermixHost host;
    host.name = "Web";
    host.hostName = "10.0.0.1";
    REQUIRE(host.forwardAgent);
}

TEST_CASE("Une fiche écrite avant l'option se relit avec le transfert coché", "[TermixHost]") {
    const auto document = decode(R"({
      "schemaVersion" : 3,
      "hosts" : [
        {
          "id" : "1B4E28BA-2FA1-11D2-883F-0016D3CCA427",
          "name" : "Web",
          "hostName" : "10.0.0.1",
          "extraOptions" : [],
          "isProduction" : false
        }
      ]
    })");
    REQUIRE(document.hosts.size() == 1);
    REQUIRE(document.hosts.front().forwardAgent);
}

TEST_CASE("Le champ ne force pas de nouvelle version de schéma", "[TermixHost]") {
    // Ajouté facultatif : une version qui l'ignore relit le fichier au lieu de le refuser.
    REQUIRE(HostsDocument::currentSchemaVersion == 3);
}

TEST_CASE("Décoché, le champ survit à l'aller-retour sur disque", "[TermixHost]") {
    const bool value = GENERATE(true, false);

    TermixHost host;
    host.name = "Web";
    host.hostName = "10.0.0.1";
    host.forwardAgent = value;

    HostsDocument document;
    document.hosts = {host};

    const auto reread = decode(nlohmann::json(document).dump());
    REQUIRE(reread.hosts.size() == 1);
    REQUIRE(reread.hosts.front().forwardAgent == value);
}

TEST_CASE("Les autres champs facultatifs se relisent encore", "[TermixHost]") {
    const auto document = decode(R"({
      "schemaVersion" : 3,
      "hosts" : [
        {
          "id" : "1B4E28BA-2FA1-11D2-883F-0016D3CCA427",
          "name" : "Web",
          "hostName" : "10.0.0.1",
          "user" : "deploy",
          "port" : 2222,
          "identityFile" : "~/.ssh/id_rsa",
          "extraOptions" : ["ServerAliveInterval=30"],
          "forwardAgent" : false,
          "isProduction" : true,
          "lastConnected" : "2026-08-27T08:13:50Z",
          "note" : "à migrer",
          "category" : "Prod"
        }
      ]
    })");
    REQUIRE(document.hosts.size() == 1);
    const auto& host = document.hosts.front();
    REQUIRE(host.user == "deploy");
    REQUIRE(host.port == 2222);
    REQUIRE(host.identityFile == "~/.ssh/id_rsa");
    REQUIRE(host.extraOptions == std::vector<std::string>{"ServerAliveInterval=30"});
    REQUIRE_FALSE(host.forwardAgent);
    REQUIRE(host.isProduction);
    REQUIRE(host.lastConnected == "2026-08-27T08:13:50Z");
    REQUIRE(host.note == "à migrer");
    REQUIRE(host.category == "Prod");
}
