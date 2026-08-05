import Foundation
import Testing
@testable import Termix

@Suite("Workspace")
struct WorkspaceTests {

    private func sample() throws -> (workspace: Workspace, hostID: UUID, cells: [UUID]) {
        var layout = GridLayout.single(name: "Trois")
        let first = layout.cells[0].id
        let split = try #require(GridEngine.split(layout, cell: first, axis: .columns))
        layout = split.layout
        let second = try #require(GridEngine.split(layout, cell: split.newCell, axis: .rows))
        layout = second.layout

        let hostID = UUID()
        let workspace = Workspace(
            name: "Prod",
            layout: layout,
            assignments: [
                PaneAssignment(cellID: first, spec: PaneSpec(
                    content: .localShell, workingDirectory: "/Users/test/Projets"
                )),
                PaneAssignment(cellID: split.newCell, spec: PaneSpec(content: .ssh(hostID: hostID))),
                PaneAssignment(cellID: second.newCell, spec: PaneSpec(
                    content: .ssh(hostID: hostID), startupCommands: ["tail -f /var/log/syslog"]
                )),
            ]
        )
        return (workspace, hostID, [first, split.newCell, second.newCell])
    }

    @Test("La disposition d'un workspace reste valide")
    func layoutStaysValid() throws {
        let sample = try sample()
        try GridEngine.validate(sample.workspace.layout)
        #expect(sample.workspace.paneCount == 3)
    }

    @Test("Retrouver le contenu d'une cellule")
    func specLookup() throws {
        let sample = try sample()
        #expect(sample.workspace.spec(for: sample.cells[0])?.content == .localShell)
        #expect(sample.workspace.spec(for: sample.cells[1])?.content == .ssh(hostID: sample.hostID))
        #expect(sample.workspace.spec(for: UUID()) == nil)
    }

    @Test("Les hôtes référencés sont dédoublonnés")
    func referencedHosts() throws {
        let sample = try sample()
        #expect(sample.workspace.referencedHostIDs == [sample.hostID])
    }

    @Test("Une cellule sans affectation reste vide")
    func unassignedCellStaysEmpty() throws {
        var sample = try sample()
        sample.workspace.assignments.removeFirst()
        #expect(sample.workspace.spec(for: sample.cells[0]) == nil)
        #expect(sample.workspace.paneCount == 3, "la grille garde ses trois cellules")
    }

    @Test("Aller-retour JSON")
    func roundTrip() async throws {
        let directory = FileManager.default.temporaryDirectory
            .appending(path: "termix-ws-\(UUID().uuidString)")
        defer { try? FileManager.default.removeItem(at: directory) }

        let sample = try sample()
        let store = JSONStore(directory: directory)
        try await store.save(WorkspacesDocument(workspaces: [sample.workspace]))

        let reloaded = try #require(try await store.load(WorkspacesDocument.self))
        #expect(reloaded.schemaVersion == WorkspacesDocument.currentSchemaVersion)
        #expect(reloaded.workspaces == [sample.workspace])
        try GridEngine.validate(try #require(reloaded.workspaces.first).layout)
    }

    @Test("Le format de workspaces.json version 1 reste lisible")
    func decodesPinnedSchemaVersion1() async throws {
        // Contenu figé volontairement : c'est le contrat avec les fichiers déjà écrits. Le jour où
        // ce test casse, il faut une migration, pas un ajustement du JSON.
        let directory = FileManager.default.temporaryDirectory
            .appending(path: "termix-ws-\(UUID().uuidString)")
        defer { try? FileManager.default.removeItem(at: directory) }
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try """
        {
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
        }
        """.write(to: directory.appending(path: "workspaces.json"), atomically: true, encoding: .utf8)

        let document = try #require(
            try await JSONStore(directory: directory).load(WorkspacesDocument.self)
        )
        let workspace = try #require(document.workspaces.first)
        #expect(workspace.name == "Prod")
        #expect(workspace.paneCount == 2)
        #expect(workspace.lastOpened == nil)
        try GridEngine.validate(workspace.layout)

        let shell = try #require(workspace.spec(for: workspace.layout.cells[0].id))
        #expect(shell.content == .localShell)
        #expect(shell.workingDirectory == "/Users/test")

        let remote = try #require(workspace.spec(for: workspace.layout.cells[1].id))
        #expect(remote.content == .ssh(hostID: UUID(uuidString: "BBBBBBBB-0000-4000-8000-000000000001")!))
        #expect(remote.startupCommands == ["htop"])
        #expect(remote.workingDirectory == nil)
    }
}
