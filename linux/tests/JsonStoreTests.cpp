#include "support/JsonStore.hpp"

#include "grid/GridEngine.hpp"
#include "grid/GridLayout.hpp"
#include "ssh/SSHCommandBuilder.hpp"
#include "ssh/TermixHost.hpp"
#include "support/Iso8601.hpp"

#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <random>
#include <sstream>

using namespace termix;
namespace fs = std::filesystem;

namespace {

fs::path temporaryDirectory() {
    std::random_device rd;
    return fs::temp_directory_path() / ("termix-tests-" + std::to_string(rd()) + "-" + std::to_string(rd()));
}

void write(const std::string& json, const std::string& filename, const fs::path& directory) {
    fs::create_directories(directory);
    std::ofstream file(directory / filename, std::ios::binary);
    file << json;
}

std::string readFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

}  // namespace

// MARK: - Aller-retour

TEST_CASE("Un fichier absent n'est pas une erreur", "[JsonStore]") {
    const JsonStore store(temporaryDirectory());
    const auto result = store.load<LayoutsDocument>();
    REQUIRE(result.ok());
    REQUIRE_FALSE(result.value().has_value());
}

TEST_CASE("Écrire puis relire redonne les mêmes dispositions", "[JsonStore]") {
    const auto directory = temporaryDirectory();
    const JsonStore store(directory);

    const auto base = GridLayout::single("Deux");
    const auto split = GridEngine::split(base, base.cells[0].id, GridAxis::Columns);
    REQUIRE(split.has_value());

    LayoutsDocument document;
    document.layouts = {GridLayout::single("Plein"), split->layout};
    REQUIRE(store.save(document).ok());

    const auto reloaded = store.load<LayoutsDocument>();
    REQUIRE(reloaded.ok());
    REQUIRE(reloaded.value().has_value());
    REQUIRE(reloaded.value()->schemaVersion == LayoutsDocument::currentSchemaVersion);
    REQUIRE(reloaded.value()->layouts.size() == 2);
    REQUIRE(reloaded.value()->layouts[0].name == "Plein");
    REQUIRE(reloaded.value()->layouts[1].name == "Deux");

    fs::remove_all(directory);
}

TEST_CASE("Le dossier de destination est créé au besoin", "[JsonStore]") {
    const auto directory = temporaryDirectory() / "profond" / "encore";
    const JsonStore store(directory);

    LayoutsDocument document;
    document.layouts = {GridLayout::single()};
    REQUIRE(store.save(document).ok());
    REQUIRE(fs::exists(directory / "layouts.json"));

    fs::remove_all(directory);
}

// MARK: - Schéma

TEST_CASE("Le format de layouts.json version 1 reste lisible", "[JsonStore]") {
    // Contenu figé volontairement : c'est le contrat avec les fichiers déjà écrits chez les
    // utilisateurs. Le jour où ce test casse, il faut une migration, pas un ajustement du JSON.
    const auto directory = temporaryDirectory();
    write(
        R"({
          "layouts" : [
            {
              "cells" : [
                { "col" : 0, "colSpan" : 1, "id" : "8D2C5E1A-0000-4000-8000-000000000001", "row" : 0, "rowSpan" : 2 },
                { "col" : 1, "colSpan" : 1, "id" : "8D2C5E1A-0000-4000-8000-000000000002", "row" : 0, "rowSpan" : 1 },
                { "col" : 1, "colSpan" : 1, "id" : "8D2C5E1A-0000-4000-8000-000000000003", "row" : 1, "rowSpan" : 1 }
              ],
              "columns" : [ 0.5, 0.5 ],
              "id" : "8D2C5E1A-0000-4000-8000-0000000000FF",
              "name" : "Colonne et deux panes",
              "rows" : [ 0.5, 0.5 ]
            }
          ],
          "schemaVersion" : 1
        })",
        "layouts.json", directory
    );

    const JsonStore store(directory);
    const auto result = store.load<LayoutsDocument>();
    REQUIRE(result.ok());
    REQUIRE(result.value().has_value());
    const auto& layout = result.value()->layouts.front();

    REQUIRE(layout.name == "Colonne et deux panes");
    // La disposition relue doit satisfaire les invariants, pas seulement se décoder.
    REQUIRE(GridEngine::validate(layout).ok());
    REQUIRE(layout.cells.front().rowSpan == 2);

    fs::remove_all(directory);
}

TEST_CASE("Un schéma plus récent est refusé, le fichier reste intact", "[JsonStore]") {
    const auto directory = temporaryDirectory();
    const std::string payload = R"({"schemaVersion": 99, "layouts": []})";
    write(payload, "layouts.json", directory);

    const JsonStore store(directory);
    const auto result = store.load<LayoutsDocument>();
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == StoreError::schemaTooRecent("layouts.json", 99, LayoutsDocument::currentSchemaVersion));
    REQUIRE(readFile(directory / "layouts.json") == payload);

    fs::remove_all(directory);
}

TEST_CASE("Un numéro de schéma absent est refusé", "[JsonStore]") {
    const auto directory = temporaryDirectory();
    write(R"({"layouts": []})", "layouts.json", directory);

    const JsonStore store(directory);
    const auto result = store.load<LayoutsDocument>();
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == StoreError::unreadable("layouts.json", "numéro de schéma absent"));

    fs::remove_all(directory);
}

TEST_CASE("Un fichier corrompu remonte une erreur présentable", "[JsonStore]") {
    const auto directory = temporaryDirectory();
    write("ceci n'est pas du JSON", "layouts.json", directory);

    const JsonStore store(directory);
    const auto result = store.load<LayoutsDocument>();
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.message().find("layouts.json") != std::string::npos);

    fs::remove_all(directory);
}

// MARK: - Dates

TEST_CASE("Une date s'écrit en ISO-8601, pas en nombre", "[JsonStore]") {
    const auto directory = temporaryDirectory();
    const JsonStore store(directory);

    TermixHost host;
    host.name = "PX1";
    host.hostName = "px1.example";
    host.lastConnected = Iso8601::format(1700000000);

    HostsDocument document;
    document.hosts = {host};
    REQUIRE(store.save(document).ok());

    const auto text = readFile(directory / "hosts.json");
    REQUIRE(text.find(R"("lastConnected": "2023-11-14T22:13:20Z")") != std::string::npos);

    fs::remove_all(directory);
}

TEST_CASE("Une date en nombre, écrite par le schéma 1, reste lisible", "[JsonStore]") {
    const auto directory = temporaryDirectory();
    // 721692800 secondes depuis le 1ᵉʳ janvier 2001 — l'époque de référence d'Apple, seule forme
    // qu'écrivait le schéma 1.
    write(
        R"({
          "hosts" : [
            {
              "extraOptions" : [],
              "hostName" : "px1.example",
              "id" : "33333333-3333-3333-3333-333333333333",
              "isProduction" : false,
              "lastConnected" : 721692800,
              "name" : "PX1"
            }
          ],
          "schemaVersion" : 1
        })",
        "hosts.json", directory
    );

    const JsonStore store(directory);
    const auto result = store.load<HostsDocument>();
    REQUIRE(result.ok());
    REQUIRE(result.value().has_value());
    const auto& host = result.value()->hosts.front();
    REQUIRE(host.lastConnected == Iso8601::format(Iso8601::appleReferenceDateOffset + 721692800));

    fs::remove_all(directory);
}

TEST_CASE("Un workspace de schéma 1 se relit et se réenregistre en schéma courante", "[JsonStore]") {
    // Équivalent réduit : côté C++, Workspace n'est pas encore porté (il vient avec
    // WorkspaceStore, en L2). Ce test couvre la même mécanique de migration par reconstruction avec
    // HostsDocument — peu importe que son schéma ait depuis avancé pour d'autres raisons
    // (`category`, v3) : c'est le mécanisme qui est sous test, pas le numéro.
    const auto directory = temporaryDirectory();
    write(
        R"({
          "hosts" : [
            {
              "extraOptions" : [],
              "hostName" : "10.0.0.1",
              "id" : "44444444-4444-4444-4444-444444444444",
              "isProduction" : false,
              "lastConnected" : 721692800,
              "name" : "Production"
            }
          ],
          "schemaVersion" : 1
        })",
        "hosts.json", directory
    );

    const JsonStore store(directory);
    const auto loaded = store.load<HostsDocument>();
    REQUIRE(loaded.ok());

    // Comme `HostStore.persist()` côté Swift : on reconstruit un document neuf à partir du
    // contenu lu, plutôt que de réenregistrer l'objet décodé tel quel — c'est ce second document,
    // avec son `schemaVersion` par défaut sur la version courante, qui porte la migration.
    HostsDocument migrated;
    migrated.hosts = loaded.value()->hosts;
    REQUIRE(store.save(migrated).ok());

    const auto text = readFile(directory / "hosts.json");
    REQUIRE(
        text.find(R"("schemaVersion": )" + std::to_string(HostsDocument::currentSchemaVersion)) !=
        std::string::npos
    );
    REQUIRE(text.find(R"("lastConnected": "2023-11-14T22:13:20Z")") != std::string::npos);

    fs::remove_all(directory);
}

TEST_CASE("Une date ISO-8601 illisible remonte une erreur présentable", "[JsonStore]") {
    const auto directory = temporaryDirectory();
    write(
        R"({"schemaVersion": 2, "hosts": [{"id": "33333333-3333-3333-3333-333333333333", )"
        R"("name": "PX1", "hostName": "px1", "extraOptions": [], "isProduction": false, )"
        R"("lastConnected": "hier"}]})",
        "hosts.json", directory
    );

    const JsonStore store(directory);
    const auto result = store.load<HostsDocument>();
    REQUIRE_FALSE(result.ok());

    fs::remove_all(directory);
}

TEST_CASE("Le format de hosts.json version 2 reste lisible, sans catégorie", "[JsonStore]") {
    const auto directory = temporaryDirectory();
    write(
        R"({
          "hosts" : [
            {
              "extraOptions" : [],
              "hostName" : "px1.example",
              "id" : "77777777-7777-7777-7777-777777777777",
              "isProduction" : true,
              "lastConnected" : "2023-11-14T22:13:20Z",
              "name" : "PX1",
              "user" : "root"
            }
          ],
          "schemaVersion" : 2
        })",
        "hosts.json", directory
    );

    const JsonStore store(directory);
    const auto document = store.load<HostsDocument>();
    REQUIRE(document.ok());
    REQUIRE(document.value().has_value());
    const auto& host = document.value()->hosts.front();
    REQUIRE_FALSE(host.category.has_value());
    REQUIRE(host.isProduction);
    REQUIRE(host.lastConnected == "2023-11-14T22:13:20Z");

    fs::remove_all(directory);
}

TEST_CASE("Un hosts.json de schéma 2 se relit et se réenregistre en schéma 3", "[JsonStore]") {
    const auto directory = temporaryDirectory();
    write(
        R"({
          "hosts" : [
            {
              "extraOptions" : [],
              "hostName" : "px1.example",
              "id" : "77777777-7777-7777-7777-777777777777",
              "isProduction" : false,
              "name" : "PX1"
            }
          ],
          "schemaVersion" : 2
        })",
        "hosts.json", directory
    );

    const JsonStore store(directory);
    const auto loaded = store.load<HostsDocument>();
    REQUIRE(loaded.ok());

    HostsDocument migrated;
    migrated.hosts = loaded.value()->hosts;
    REQUIRE(store.save(migrated).ok());

    const auto text = readFile(directory / "hosts.json");
    REQUIRE(text.find(R"("schemaVersion": 3)") != std::string::npos);
    // Un champ absent reste absent : `null` ne se lit pas de la même façon des deux côtés.
    REQUIRE(text.find("category") == std::string::npos);

    fs::remove_all(directory);
}

TEST_CASE("La catégorie d'un hôte fait l'aller-retour", "[JsonStore][TermixHost]") {
    const auto directory = temporaryDirectory();
    const JsonStore store(directory);

    TermixHost px1;
    px1.name = "PX1";
    px1.hostName = "px1.example";
    px1.category = "Acme";

    TermixHost nas;
    nas.name = "NAS";
    nas.hostName = "nas.local";

    HostsDocument document;
    document.hosts = {px1, nas};
    REQUIRE(store.save(document).ok());

    const auto text = readFile(directory / "hosts.json");
    REQUIRE(text.find(R"("category": "Acme")") != std::string::npos);

    const auto reloaded = store.load<HostsDocument>();
    REQUIRE(reloaded.ok());
    std::vector<std::optional<std::string>> categories;
    for (const auto& host : reloaded.value()->hosts) categories.push_back(host.category);
    REQUIRE(categories == std::vector<std::optional<std::string>>{"Acme", std::nullopt});

    fs::remove_all(directory);
}

// MARK: - Document des hôtes (SSHCommandBuilderTests.swift)

TEST_CASE("Aller-retour JSON des hôtes", "[JsonStore][TermixHost]") {
    const auto directory = temporaryDirectory();
    const JsonStore store(directory);

    TermixHost bastion;
    bastion.name = "Bastion";
    bastion.hostName = "b.example.net";
    bastion.user = "arthur";
    bastion.port = 2222;

    TermixHost web;
    web.name = "Web";
    web.hostName = "10.0.0.1";
    web.user = "deploy";
    web.identityFile = "~/.ssh/id_ed25519";
    web.proxyJumpID = bastion.id;
    web.extraOptions = {"ServerAliveInterval=30"};
    web.isProduction = true;
    web.note = "attention";

    HostsDocument document;
    document.hosts = {bastion, web};
    REQUIRE(store.save(document).ok());

    const auto reloaded = store.load<HostsDocument>();
    REQUIRE(reloaded.ok());
    REQUIRE(reloaded.value().has_value());
    REQUIRE(reloaded.value()->schemaVersion == HostsDocument::currentSchemaVersion);
    REQUIRE(reloaded.value()->hosts == std::vector<TermixHost>{bastion, web});

    fs::remove_all(directory);
}

TEST_CASE("Le format de hosts.json version 1 reste lisible", "[JsonStore][TermixHost]") {
    // Contenu figé volontairement : c'est le contrat avec les fichiers déjà écrits. Le jour où ce
    // test casse, il faut une migration, pas un ajustement du JSON.
    const auto directory = temporaryDirectory();
    write(
        R"({
          "hosts" : [
            {
              "extraOptions" : [ "ServerAliveInterval=30" ],
              "hostName" : "10.0.0.1",
              "id" : "1B4E28BA-2FA1-11D2-883F-000000000001",
              "identityFile" : "~/.ssh/id_ed25519",
              "isProduction" : true,
              "name" : "Serveur web",
              "port" : 2222,
              "user" : "deploy"
            }
          ],
          "schemaVersion" : 1
        })",
        "hosts.json", directory
    );

    const auto document = JsonStore(directory).load<HostsDocument>();
    REQUIRE(document.ok());
    REQUIRE(document.value().has_value());
    const auto& host = document.value()->hosts.front();

    REQUIRE(host.name == "Serveur web");
    REQUIRE(host.port == 2222);
    REQUIRE(host.isProduction);
    REQUIRE_FALSE(host.proxyJumpID.has_value());
    REQUIRE_FALSE(host.lastConnected.has_value());

    // La fiche relue doit produire une ligne de commande valide, pas seulement se décoder.
    const auto arguments = SSHCommandBuilder::arguments(host, [](const Uuid&) { return std::nullopt; });
    REQUIRE(arguments.ok());
    REQUIRE(arguments.value().back() == "deploy@10.0.0.1");
    REQUIRE(std::find(arguments.value().begin(), arguments.value().end(), "2222") != arguments.value().end());

    fs::remove_all(directory);
}
