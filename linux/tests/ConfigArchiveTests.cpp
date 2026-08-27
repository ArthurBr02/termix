#include "support/ConfigArchive.hpp"

#include "support/Iso8601.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using termix::ArchiveError;
using termix::ConfigArchive;
using termix::CronHistoryDocument;
using termix::GridLayout;
using termix::HostsDocument;
using termix::LayoutsDocument;
using termix::PreferencesDocument;
using termix::Snippet;
using termix::SnippetsDocument;
using termix::TermixHost;
using termix::Uuid;
using termix::WorkspacesDocument;
using termix::decodeConfigArchive;

namespace {

const Uuid acme = *Uuid::parse("11111111-1111-1111-1111-111111111111");
const Uuid perso = *Uuid::parse("22222222-2222-2222-2222-222222222222");
const Uuid neuf = *Uuid::parse("33333333-3333-3333-3333-333333333333");

TermixHost hostNamed(Uuid id, std::string name, std::string hostName) {
    TermixHost host;
    host.id = id;
    host.name = std::move(name);
    host.hostName = std::move(hostName);
    return host;
}

ConfigArchive::Documents documentsOf(std::vector<TermixHost> hosts) {
    ConfigArchive::Documents documents;
    HostsDocument document;
    document.hosts = std::move(hosts);
    documents.hosts = std::move(document);
    return documents;
}

ConfigArchive archiveOf(ConfigArchive::Documents documents) {
    ConfigArchive archive;
    archive.exportedAt = termix::Iso8601::format(1'700'000'000);
    archive.documents = std::move(documents);
    return archive;
}

}  // namespace

// MARK: - Codage

TEST_CASE("Une archive complète fait l'aller-retour", "[ConfigArchive]") {
    ConfigArchive source;
    source.exportedAt = termix::Iso8601::format(1'700'000'000);

    TermixHost host = hostNamed(acme, "PX1", "px1.example");
    host.category = "Acme";
    HostsDocument hostsDoc;
    hostsDoc.hosts = {host};
    source.documents.hosts = hostsDoc;

    Snippet snippet;
    snippet.name = "Logs";
    snippet.body = "tail -f";
    SnippetsDocument snippetsDoc;
    snippetsDoc.snippets = {snippet};
    source.documents.snippets = snippetsDoc;

    LayoutsDocument layoutsDoc;
    layoutsDoc.layouts = {GridLayout::single("Plein")};
    source.documents.layouts = layoutsDoc;

    source.documents.workspaces = WorkspacesDocument{};
    source.documents.preferences = PreferencesDocument{};
    source.documents.cronHistory = CronHistoryDocument{};

    const auto decoded = decodeConfigArchive(source.encoded());
    REQUIRE(decoded.ok());
    REQUIRE(decoded.value().schemaVersion == ConfigArchive::currentSchemaVersion);
    REQUIRE(decoded.value().application == "Termix");
    REQUIRE(decoded.value().documents.hosts->hosts.front().category == "Acme");
    REQUIRE(decoded.value().documents.snippets->snippets.size() == 1);
    REQUIRE(decoded.value().documents.layouts->layouts.front().name == "Plein");
}

TEST_CASE("La date d'export s'écrit en ISO-8601", "[ConfigArchive]") {
    const auto text = archiveOf(documentsOf({})).encoded();
    REQUIRE(text.find(R"("exportedAt": "2023-11-14T22:13:20Z")") != std::string::npos);
}

TEST_CASE("Chaque section porte le numéro de schéma de son propre document", "[ConfigArchive]") {
    const auto text = archiveOf(documentsOf({})).encoded();
    // L'autre implémentation lit ce numéro-là, pas celui de l'archive.
    REQUIRE(
        text.find(R"("schemaVersion": )" + std::to_string(HostsDocument::currentSchemaVersion)) !=
        std::string::npos
    );
}

// MARK: - Refus

TEST_CASE("Une archive de schéma trop récent est refusée", "[ConfigArchive]") {
    const std::string json = R"({ "application": "Termix", "documents": {},
      "exportedAt": "2023-11-14T22:13:20Z", "schemaVersion": 99 })";
    const auto result = decodeConfigArchive(json);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == ArchiveError::schemaTooRecent(99, 1));
}

TEST_CASE("Une section de schéma trop récent fait refuser toute l'archive", "[ConfigArchive]") {
    const std::string json = R"({
      "application": "Termix",
      "documents": { "hosts": { "hosts": [], "schemaVersion": 99 } },
      "exportedAt": "2023-11-14T22:13:20Z",
      "schemaVersion": 1
    })";
    const auto result = decodeConfigArchive(json);
    REQUIRE_FALSE(result.ok());
    REQUIRE(
        result.error() ==
        ArchiveError::documentTooRecent("hosts.json", 99, HostsDocument::currentSchemaVersion)
    );
}

TEST_CASE("Un JSON qui n'est pas une archive est refusé sans être confondu avec un fichier illisible", "[ConfigArchive]") {
    const auto result = decodeConfigArchive(R"({"quelque":"chose"})");
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == ArchiveError::notAnArchive());
}

TEST_CASE("Une archive à sections manquantes reste lisible", "[ConfigArchive]") {
    const std::string json = R"({
      "application": "Termix",
      "documents": { "hosts": { "hosts": [], "schemaVersion": 3 } },
      "exportedAt": "2023-11-14T22:13:20Z",
      "schemaVersion": 1
    })";
    const auto result = decodeConfigArchive(json);
    REQUIRE(result.ok());
    REQUIRE(result.value().documents.hosts.has_value());
    REQUIRE_FALSE(result.value().documents.snippets.has_value());
}

// MARK: - Fusion

TEST_CASE("Fusionner met à jour l'existant, ajoute le nouveau, ne supprime rien", "[ConfigArchive]") {
    const auto current = documentsOf({
        hostNamed(acme, "PX1", "px1.example"),
        hostNamed(perso, "NAS", "nas.local"),
    });
    TermixHost updated = hostNamed(acme, "PX1", "px1.example");
    updated.category = "Acme";
    const auto incoming = archiveOf(documentsOf({updated, hostNamed(neuf, "DB", "db.example")}));

    const auto result = incoming.applied(current, ConfigArchive::ImportMode::merge);
    const auto& hosts = result.hosts->hosts;
    REQUIRE(hosts.size() == 3);
    const auto found = std::find_if(hosts.begin(), hosts.end(), [](const TermixHost& h) { return h.id == acme; });
    REQUIRE(found != hosts.end());
    REQUIRE(found->category == "Acme");
    REQUIRE(std::any_of(hosts.begin(), hosts.end(), [](const TermixHost& h) { return h.id == perso; }));
    REQUIRE(std::any_of(hosts.begin(), hosts.end(), [](const TermixHost& h) { return h.id == neuf; }));
}

TEST_CASE("Remplacer adopte l'archive telle quelle", "[ConfigArchive]") {
    const auto current = documentsOf({
        hostNamed(acme, "PX1", "px1.example"),
        hostNamed(perso, "NAS", "nas.local"),
    });
    const auto incoming = archiveOf(documentsOf({hostNamed(neuf, "DB", "db.example")}));

    const auto hosts = incoming.applied(current, ConfigArchive::ImportMode::replace).hosts->hosts;
    REQUIRE(hosts.size() == 1);
    REQUIRE(hosts.front().id == neuf);
}

TEST_CASE("Une section absente de l'archive laisse l'existant intact, même en remplacement", "[ConfigArchive]") {
    auto current = documentsOf({hostNamed(acme, "PX1", "px1.example")});
    Snippet logs;
    logs.name = "Logs";
    logs.body = "tail -f";
    SnippetsDocument snippetsDoc;
    snippetsDoc.snippets = {logs};
    current.snippets = snippetsDoc;

    ConfigArchive incoming;
    incoming.exportedAt = "2024-01-01T00:00:00Z";
    HostsDocument emptyHosts;
    incoming.documents.hosts = emptyHosts;

    const auto result = incoming.applied(current, ConfigArchive::ImportMode::replace);
    REQUIRE(result.hosts->hosts.empty());
    REQUIRE(result.snippets->snippets.size() == 1);
}

TEST_CASE("Fusionner les préférences conserve les sections repliées des deux côtés", "[ConfigArchive]") {
    ConfigArchive::Documents current;
    PreferencesDocument currentPreferences;
    currentPreferences.collapsedSidebarSections = std::vector<std::string>{"hosts:Acme"};
    current.preferences = currentPreferences;

    ConfigArchive incoming;
    incoming.exportedAt = "2024-01-01T00:00:00Z";
    PreferencesDocument incomingPreferences;
    incomingPreferences.collapsedSidebarSections = std::vector<std::string>{"snippets"};
    incoming.documents.preferences = incomingPreferences;

    const auto merged = incoming.applied(current, ConfigArchive::ImportMode::merge).preferences;
    REQUIRE(merged.has_value());
    REQUIRE(merged->collapsedSidebarSections == std::vector<std::string>{"hosts:Acme", "snippets"});
}

// MARK: - Résumé

TEST_CASE("Le résumé compte ajouts, mises à jour et retraits", "[ConfigArchive]") {
    const auto current = documentsOf({
        hostNamed(acme, "PX1", "px1.example"),
        hostNamed(perso, "NAS", "nas.local"),
    });
    TermixHost updated = hostNamed(acme, "PX1", "px1.example");
    updated.category = "Acme";
    const auto incoming = archiveOf(documentsOf({updated, hostNamed(neuf, "DB", "db.example")}));

    const auto mergeSummary = incoming.summary(current, ConfigArchive::ImportMode::merge);
    const auto mergeLine = std::find_if(
        mergeSummary.lines.begin(), mergeSummary.lines.end(),
        [](const auto& line) { return line.label == "Hôtes"; }
    );
    REQUIRE(mergeLine != mergeSummary.lines.end());
    REQUIRE(mergeLine->added == 1);
    REQUIRE(mergeLine->updated == 1);
    REQUIRE(mergeLine->removed == 0);

    const auto replaceSummary = incoming.summary(current, ConfigArchive::ImportMode::replace);
    const auto replaceLine = std::find_if(
        replaceSummary.lines.begin(), replaceSummary.lines.end(),
        [](const auto& line) { return line.label == "Hôtes"; }
    );
    REQUIRE(replaceLine != replaceSummary.lines.end());
    REQUIRE(replaceLine->removed == 1);
    REQUIRE(replaceSummary.removedTotal() == 1);
}

TEST_CASE("Les hôtes que le remplacement ferait disparaître sont identifiés", "[ConfigArchive]") {
    const auto current = documentsOf({
        hostNamed(acme, "PX1", "px1.example"),
        hostNamed(perso, "NAS", "nas.local"),
    });
    const auto incoming = archiveOf(documentsOf({hostNamed(acme, "PX1", "px1.example")}));
    REQUIRE(incoming.disappearingHostIDs(current) == std::set<Uuid>{perso});
}

TEST_CASE("Sans section hôtes, rien ne disparaît", "[ConfigArchive]") {
    const auto current = documentsOf({hostNamed(acme, "PX1", "px1.example")});
    ConfigArchive incoming;
    incoming.exportedAt = "2024-01-01T00:00:00Z";
    REQUIRE(incoming.disappearingHostIDs(current).empty());
}
