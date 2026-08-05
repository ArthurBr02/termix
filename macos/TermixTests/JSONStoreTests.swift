import Foundation
import Testing
@testable import Termix

@Suite("JSONStore")
struct JSONStoreTests {

    private func temporaryDirectory() -> URL {
        FileManager.default.temporaryDirectory.appending(path: "termix-tests-\(UUID().uuidString)")
    }

    private func write(_ json: String, as filename: String, in directory: URL) throws {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try json.write(to: directory.appending(path: filename), atomically: true, encoding: .utf8)
    }

    // MARK: - Aller-retour

    @Test("Un fichier absent n'est pas une erreur")
    func missingFileReturnsNil() async throws {
        let store = JSONStore(directory: temporaryDirectory())
        #expect(try await store.load(LayoutsDocument.self) == nil)
    }

    @Test("Écrire puis relire redonne les mêmes dispositions")
    func roundTrip() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = JSONStore(directory: directory)

        let base = GridLayout.single(name: "Deux")
        let split = try #require(GridEngine.split(base, cell: base.cells[0].id, axis: .columns))
        let document = LayoutsDocument(layouts: [.single(name: "Plein"), split.layout])
        try await store.save(document)

        let reloaded = try #require(try await store.load(LayoutsDocument.self))
        #expect(reloaded.schemaVersion == LayoutsDocument.currentSchemaVersion)
        #expect(reloaded.layouts.map(\.name) == ["Plein", "Deux"])
    }

    @Test("Le dossier de destination est créé au besoin")
    func createsDirectory() async throws {
        let directory = temporaryDirectory().appending(path: "profond/encore")
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = JSONStore(directory: directory)

        try await store.save(LayoutsDocument(layouts: [.single()]))
        #expect(FileManager.default.fileExists(atPath: directory.appending(path: "layouts.json").path))
    }

    // MARK: - Schéma

    @Test("Le format de layouts.json version 1 reste lisible")
    func decodesPinnedSchemaVersion1() async throws {
        // Contenu figé volontairement : c'est le contrat avec les fichiers déjà écrits chez les
        // utilisateurs. Le jour où ce test casse, il faut une migration, pas un ajustement du JSON.
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try write(
            """
            {
              "layouts" : [
                {
                  "cells" : [
                    {
                      "col" : 0,
                      "colSpan" : 1,
                      "id" : "8D2C5E1A-0000-4000-8000-000000000001",
                      "row" : 0,
                      "rowSpan" : 2
                    },
                    {
                      "col" : 1,
                      "colSpan" : 1,
                      "id" : "8D2C5E1A-0000-4000-8000-000000000002",
                      "row" : 0,
                      "rowSpan" : 1
                    },
                    {
                      "col" : 1,
                      "colSpan" : 1,
                      "id" : "8D2C5E1A-0000-4000-8000-000000000003",
                      "row" : 1,
                      "rowSpan" : 1
                    }
                  ],
                  "columns" : [ 0.5, 0.5 ],
                  "id" : "8D2C5E1A-0000-4000-8000-0000000000FF",
                  "name" : "Colonne et deux panes",
                  "rows" : [ 0.5, 0.5 ]
                }
              ],
              "schemaVersion" : 1
            }
            """,
            as: "layouts.json",
            in: directory
        )

        let store = JSONStore(directory: directory)
        let document = try #require(try await store.load(LayoutsDocument.self))
        let layout = try #require(document.layouts.first)

        #expect(layout.name == "Colonne et deux panes")
        // La disposition relue doit satisfaire les invariants, pas seulement se décoder.
        try GridEngine.validate(layout)
        #expect(layout.cells.first?.rowSpan == 2)
    }

    @Test("Un schéma plus récent est refusé, le fichier reste intact")
    func refusesFutureSchema() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let payload = #"{"schemaVersion": 99, "layouts": []}"#
        try write(payload, as: "layouts.json", in: directory)

        let store = JSONStore(directory: directory)
        await #expect(throws: StoreError.schemaTooRecent(filename: "layouts.json", found: 99, supported: 1)) {
            _ = try await store.load(LayoutsDocument.self)
        }

        let onDisk = try String(contentsOf: directory.appending(path: "layouts.json"), encoding: .utf8)
        #expect(onDisk == payload)
    }

    @Test("Un numéro de schéma absent est refusé")
    func refusesMissingSchemaVersion() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try write(#"{"layouts": []}"#, as: "layouts.json", in: directory)

        let store = JSONStore(directory: directory)
        await #expect(throws: StoreError.unreadable(filename: "layouts.json", reason: "numéro de schéma absent")) {
            _ = try await store.load(LayoutsDocument.self)
        }
    }

    @Test("Un fichier corrompu remonte une erreur présentable")
    func refusesCorruptFile() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try write("ceci n'est pas du JSON", as: "layouts.json", in: directory)

        let store = JSONStore(directory: directory)
        do {
            _ = try await store.load(LayoutsDocument.self)
            Issue.record("la lecture aurait dû échouer")
        } catch let error as StoreError {
            #expect(String(describing: error).contains("layouts.json"))
        }
    }
}
