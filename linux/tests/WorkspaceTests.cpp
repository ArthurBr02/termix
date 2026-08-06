#include "app/Workspace.hpp"

#include "grid/GridEngine.hpp"
#include "support/JsonStore.hpp"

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

struct Sample {
    Workspace workspace;
    Uuid hostID;
    std::vector<Uuid> cells;
};

Sample sample() {
    GridLayout layout = GridLayout::single("Trois");
    const Uuid first = layout.cells[0].id;
    const auto split = GridEngine::split(layout, first, GridAxis::Columns);
    REQUIRE(split.has_value());
    layout = split->layout;
    const auto second = GridEngine::split(layout, split->newCell, GridAxis::Rows);
    REQUIRE(second.has_value());
    layout = second->layout;

    const Uuid hostID = Uuid::random();

    PaneAssignment localShell;
    localShell.cellID = first;
    localShell.spec.content = PaneContent::localShell();
    localShell.spec.workingDirectory = "/Users/test/Projets";

    PaneAssignment ssh1;
    ssh1.cellID = split->newCell;
    ssh1.spec.content = PaneContent::ssh(hostID);

    PaneAssignment ssh2;
    ssh2.cellID = second->newCell;
    ssh2.spec.content = PaneContent::ssh(hostID);
    ssh2.spec.startupCommands = {"tail -f /var/log/syslog"};

    Workspace workspace;
    workspace.name = "Prod";
    workspace.layout = layout;
    workspace.assignments = {localShell, ssh1, ssh2};

    return Sample{workspace, hostID, {first, split->newCell, second->newCell}};
}

}  // namespace

TEST_CASE("La disposition d'un workspace reste valide", "[Workspace]") {
    const auto data = sample();
    REQUIRE(GridEngine::validate(data.workspace.layout).ok());
    REQUIRE(data.workspace.paneCount() == 3);
}

TEST_CASE("Retrouver le contenu d'une cellule", "[Workspace]") {
    const auto data = sample();
    const auto first = data.workspace.spec(data.cells[0]);
    REQUIRE(first.has_value());
    REQUIRE(first->content == PaneContent::localShell());
    const auto second = data.workspace.spec(data.cells[1]);
    REQUIRE(second.has_value());
    REQUIRE(second->content == PaneContent::ssh(data.hostID));
    REQUIRE_FALSE(data.workspace.spec(Uuid::random()).has_value());
}

TEST_CASE("Les hôtes référencés sont dédoublonnés", "[Workspace]") {
    const auto data = sample();
    REQUIRE(data.workspace.referencedHostIDs() == std::set<Uuid>{data.hostID});
}

TEST_CASE("Une cellule sans affectation reste vide", "[Workspace]") {
    auto data = sample();
    data.workspace.assignments.erase(data.workspace.assignments.begin());
    REQUIRE_FALSE(data.workspace.spec(data.cells[0]).has_value());
    REQUIRE(data.workspace.paneCount() == 3);
}

TEST_CASE("Aller-retour JSON", "[Workspace]") {
    const auto directory = temporaryDirectory();
    const auto data = sample();

    const JsonStore store(directory);
    WorkspacesDocument document;
    document.workspaces = {data.workspace};
    REQUIRE(store.save(document).ok());

    const auto reloaded = store.load<WorkspacesDocument>();
    REQUIRE(reloaded.ok());
    REQUIRE(reloaded.value().has_value());
    REQUIRE(reloaded.value()->schemaVersion == WorkspacesDocument::currentSchemaVersion);
    REQUIRE(reloaded.value()->workspaces == std::vector<Workspace>{data.workspace});
    REQUIRE(GridEngine::validate(reloaded.value()->workspaces.front().layout).ok());

    fs::remove_all(directory);
}

TEST_CASE("Le format de workspaces.json version 1 reste lisible", "[Workspace]") {
    // Contenu figé volontairement : c'est le contrat avec les fichiers déjà écrits. Le jour où ce
    // test casse, il faut une migration, pas un ajustement du JSON.
    const auto directory = temporaryDirectory();
    fs::create_directories(directory);
    std::ofstream file(directory / "workspaces.json", std::ios::binary);
    file << R"({
      "schemaVersion" : 1,
      "workspaces" : [
        {
          "assignments" : [
            {
              "cellID" : "AAAAAAAA-0000-4000-8000-000000000001",
              "spec" : {
                "content" : { "localShell" : {} },
                "startupCommands" : [],
                "workingDirectory" : "/Users/test"
              }
            },
            {
              "cellID" : "AAAAAAAA-0000-4000-8000-000000000002",
              "spec" : {
                "content" : {
                  "ssh" : { "hostID" : "BBBBBBBB-0000-4000-8000-000000000001" }
                },
                "startupCommands" : [ "htop" ]
              }
            }
          ],
          "id" : "CCCCCCCC-0000-4000-8000-000000000001",
          "layout" : {
            "cells" : [
              {
                "col" : 0, "colSpan" : 1,
                "id" : "AAAAAAAA-0000-4000-8000-000000000001",
                "row" : 0, "rowSpan" : 1
              },
              {
                "col" : 1, "colSpan" : 1,
                "id" : "AAAAAAAA-0000-4000-8000-000000000002",
                "row" : 0, "rowSpan" : 1
              }
            ],
            "columns" : [ 0.5, 0.5 ],
            "id" : "DDDDDDDD-0000-4000-8000-000000000001",
            "name" : "Deux colonnes",
            "rows" : [ 1 ]
          },
          "name" : "Prod"
        }
      ]
    })";
    file.close();

    const JsonStore store(directory);
    const auto document = store.load<WorkspacesDocument>();
    REQUIRE(document.ok());
    REQUIRE(document.value().has_value());
    const auto& workspace = document.value()->workspaces.front();
    REQUIRE(workspace.name == "Prod");
    REQUIRE(workspace.paneCount() == 2);
    REQUIRE_FALSE(workspace.lastOpened.has_value());
    REQUIRE(GridEngine::validate(workspace.layout).ok());

    const auto shell = workspace.spec(workspace.layout.cells[0].id);
    REQUIRE(shell.has_value());
    REQUIRE(shell->content == PaneContent::localShell());
    REQUIRE(shell->workingDirectory == "/Users/test");

    const auto remote = workspace.spec(workspace.layout.cells[1].id);
    REQUIRE(remote.has_value());
    REQUIRE(remote->content == PaneContent::ssh(*Uuid::parse("BBBBBBBB-0000-4000-8000-000000000001")));
    REQUIRE(remote->startupCommands == std::vector<std::string>{"htop"});
    REQUIRE_FALSE(remote->workingDirectory.has_value());

    fs::remove_all(directory);
}
