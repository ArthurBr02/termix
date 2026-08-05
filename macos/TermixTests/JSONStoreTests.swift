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

    // MARK: - Dates

    @Test("Une date s'écrit en ISO-8601, pas en nombre")
    func writesDatesAsISO8601() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = JSONStore(directory: directory)

        let host = TermixHost(
            name: "PX1", hostName: "px1.example", lastConnected: Date(timeIntervalSince1970: 1_700_000_000)
        )
        try await store.save(HostsDocument(hosts: [host]))

        let text = try String(contentsOf: directory.appending(path: "hosts.json"), encoding: .utf8)
        #expect(text.contains(#""lastConnected" : "2023-11-14T22:13:20Z""#))
    }

    @Test("Une date en nombre, écrite par le schéma 1, reste lisible")
    func decodesNumericDateFromSchemaVersion1() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        // 721_692_800 secondes depuis le 1ᵉʳ janvier 2001 — l'époque de référence d'Apple, seule
        // forme qu'écrivait le schéma 1.
        try write(
            """
            {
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
            }
            """,
            as: "hosts.json",
            in: directory
        )

        let store = JSONStore(directory: directory)
        let document = try #require(try await store.load(HostsDocument.self))
        let host = try #require(document.hosts.first)
        #expect(host.lastConnected == Date(timeIntervalSinceReferenceDate: 721_692_800))
    }

    @Test("Le format de hosts.json version 2 reste lisible, sans catégorie")
    func decodesPinnedHostsSchemaVersion2() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try write(
            """
            {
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
            }
            """,
            as: "hosts.json",
            in: directory
        )

        let store = JSONStore(directory: directory)
        let document = try #require(try await store.load(HostsDocument.self))
        let host = try #require(document.hosts.first)
        #expect(host.category == nil)
        #expect(host.isProduction)
        #expect(host.lastConnected == Date(timeIntervalSince1970: 1_700_000_000))
    }

    @Test("Un hosts.json de schéma 2 se relit et se réenregistre en schéma 3")
    func migratesHostsToSchemaVersion3() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try write(
            """
            {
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
            }
            """,
            as: "hosts.json",
            in: directory
        )

        let store = JSONStore(directory: directory)
        let loaded = try #require(try await store.load(HostsDocument.self))
        try await store.save(HostsDocument(hosts: loaded.hosts))

        let text = try String(contentsOf: directory.appending(path: "hosts.json"), encoding: .utf8)
        #expect(text.contains(#""schemaVersion" : 3"#))
        // Un champ absent reste absent : `null` ne se lit pas de la même façon des deux côtés.
        #expect(!text.contains("category"))
    }

    @Test("La catégorie d'un hôte fait l'aller-retour")
    func roundTripsHostCategory() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = JSONStore(directory: directory)

        try await store.save(HostsDocument(hosts: [
            TermixHost(name: "PX1", hostName: "px1.example", category: "Acme"),
            TermixHost(name: "NAS", hostName: "nas.local"),
        ]))

        let text = try String(contentsOf: directory.appending(path: "hosts.json"), encoding: .utf8)
        #expect(text.contains(#""category" : "Acme""#))

        let reloaded = try #require(try await store.load(HostsDocument.self))
        #expect(reloaded.hosts.map(\.category) == ["Acme", nil])
    }

    @Test("Un workspace de schéma 1 se relit et se réenregistre en schéma 2")
    func migratesWorkspacesToSchemaVersion2() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try write(
            """
            {
              "schemaVersion" : 1,
              "workspaces" : [
                {
                  "assignments" : [],
                  "id" : "44444444-4444-4444-4444-444444444444",
                  "lastOpened" : 721692800,
                  "layout" : {
                    "cells" : [
                      {
                        "col" : 0,
                        "colSpan" : 1,
                        "id" : "55555555-5555-5555-5555-555555555555",
                        "row" : 0,
                        "rowSpan" : 1
                      }
                    ],
                    "columns" : [ 1 ],
                    "id" : "66666666-6666-6666-6666-666666666666",
                    "name" : "Plein",
                    "rows" : [ 1 ]
                  },
                  "name" : "Production"
                }
              ]
            }
            """,
            as: "workspaces.json",
            in: directory
        )

        let store = JSONStore(directory: directory)
        let loaded = try #require(try await store.load(WorkspacesDocument.self))
        let workspace = try #require(loaded.workspaces.first)
        #expect(workspace.lastOpened == Date(timeIntervalSinceReferenceDate: 721_692_800))

        // Réenregistrer fait passer le fichier en schéma 2, avec la date en toutes lettres.
        try await store.save(WorkspacesDocument(workspaces: loaded.workspaces))
        let text = try String(contentsOf: directory.appending(path: "workspaces.json"), encoding: .utf8)
        #expect(text.contains(#""schemaVersion" : 2"#))
        #expect(text.contains(#""lastOpened" : "2023-11-14T22:13:20Z""#))
    }

    @Test("Une date ISO-8601 illisible remonte une erreur présentable")
    func refusesMalformedDate() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try write(
            #"{"schemaVersion": 2, "hosts": [{"id": "33333333-3333-3333-3333-333333333333", "name": "PX1", "hostName": "px1", "extraOptions": [], "isProduction": false, "lastConnected": "hier"}]}"#,
            as: "hosts.json",
            in: directory
        )

        let store = JSONStore(directory: directory)
        await #expect(throws: StoreError.self) {
            _ = try await store.load(HostsDocument.self)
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
