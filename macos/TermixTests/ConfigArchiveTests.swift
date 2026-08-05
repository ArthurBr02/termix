import Foundation
import Testing
@testable import Termix

@Suite("ConfigArchive")
struct ConfigArchiveTests {

    private let acme = UUID(uuidString: "11111111-1111-1111-1111-111111111111")!
    private let perso = UUID(uuidString: "22222222-2222-2222-2222-222222222222")!
    private let neuf = UUID(uuidString: "33333333-3333-3333-3333-333333333333")!

    private func documents(_ hosts: [TermixHost]) -> ConfigArchive.Documents {
        ConfigArchive.Documents(hosts: HostsDocument(hosts: hosts))
    }

    private func archive(_ documents: ConfigArchive.Documents) -> ConfigArchive {
        ConfigArchive(exportedAt: Date(timeIntervalSince1970: 1_700_000_000), documents: documents)
    }

    // MARK: - Codage

    @Test("Une archive complète fait l'aller-retour")
    func roundTrip() throws {
        let source = ConfigArchive(
            exportedAt: Date(timeIntervalSince1970: 1_700_000_000),
            documents: ConfigArchive.Documents(
                hosts: HostsDocument(hosts: [
                    TermixHost(id: acme, name: "PX1", hostName: "px1.example", category: "Acme"),
                ]),
                snippets: SnippetsDocument(snippets: [Snippet(name: "Logs", body: "tail -f")]),
                layouts: LayoutsDocument(layouts: [.single(name: "Plein")]),
                workspaces: WorkspacesDocument(workspaces: []),
                preferences: PreferencesDocument(),
                cronHistory: CronHistoryDocument(entries: [])
            )
        )

        let decoded = try ConfigArchive.decoded(from: source.encoded())
        #expect(decoded.schemaVersion == ConfigArchive.currentSchemaVersion)
        #expect(decoded.application == "Termix")
        #expect(decoded.documents.hosts?.hosts.first?.category == "Acme")
        #expect(decoded.documents.snippets?.snippets.count == 1)
        #expect(decoded.documents.layouts?.layouts.first?.name == "Plein")
    }

    @Test("La date d'export s'écrit en ISO-8601")
    func writesDateAsISO8601() throws {
        let data = try archive(documents([])).encoded()
        let text = try #require(String(data: data, encoding: .utf8))
        #expect(text.contains(#""exportedAt" : "2023-11-14T22:13:20Z""#))
    }

    @Test("Chaque section porte le numéro de schéma de son propre document")
    func embedsDocumentSchemaVersions() throws {
        let data = try archive(documents([])).encoded()
        let text = try #require(String(data: data, encoding: .utf8))
        // L'autre implémentation lit ce numéro-là, pas celui de l'archive.
        #expect(text.contains(#""schemaVersion" : \#(HostsDocument.currentSchemaVersion)"#))
    }

    // MARK: - Refus

    @Test("Une archive de schéma trop récent est refusée")
    func refusesFutureArchive() throws {
        let json = """
        { "application" : "Termix", "documents" : {},
          "exportedAt" : "2023-11-14T22:13:20Z", "schemaVersion" : 99 }
        """
        #expect(throws: ConfigArchive.ArchiveError.schemaTooRecent(found: 99, supported: 1)) {
            try ConfigArchive.decoded(from: Data(json.utf8))
        }
    }

    @Test("Une section de schéma trop récent fait refuser toute l'archive")
    func refusesFutureDocument() throws {
        let json = """
        {
          "application" : "Termix",
          "documents" : { "hosts" : { "hosts" : [], "schemaVersion" : 99 } },
          "exportedAt" : "2023-11-14T22:13:20Z",
          "schemaVersion" : 1
        }
        """
        let expected = ConfigArchive.ArchiveError.documentTooRecent(
            filename: "hosts.json", found: 99, supported: HostsDocument.currentSchemaVersion
        )
        #expect(throws: expected) { try ConfigArchive.decoded(from: Data(json.utf8)) }
    }

    @Test("Un JSON qui n'est pas une archive est refusé sans être confondu avec un fichier illisible")
    func refusesForeignJSON() throws {
        #expect(throws: ConfigArchive.ArchiveError.notAnArchive) {
            try ConfigArchive.decoded(from: Data(#"{"quelque":"chose"}"#.utf8))
        }
    }

    @Test("Une archive à sections manquantes reste lisible")
    func acceptsPartialArchive() throws {
        let json = """
        {
          "application" : "Termix",
          "documents" : { "hosts" : { "hosts" : [], "schemaVersion" : 3 } },
          "exportedAt" : "2023-11-14T22:13:20Z",
          "schemaVersion" : 1
        }
        """
        let decoded = try ConfigArchive.decoded(from: Data(json.utf8))
        #expect(decoded.documents.hosts != nil)
        #expect(decoded.documents.snippets == nil)
    }

    // MARK: - Fusion

    @Test("Fusionner met à jour l'existant, ajoute le nouveau, ne supprime rien")
    func mergeKeepsEverything() {
        let current = documents([
            TermixHost(id: acme, name: "PX1", hostName: "px1.example"),
            TermixHost(id: perso, name: "NAS", hostName: "nas.local"),
        ])
        let incoming = archive(documents([
            TermixHost(id: acme, name: "PX1", hostName: "px1.example", category: "Acme"),
            TermixHost(id: neuf, name: "DB", hostName: "db.example"),
        ]))

        let result = incoming.applied(to: current, mode: .merge)
        let hosts = result.hosts?.hosts ?? []
        #expect(hosts.count == 3)
        #expect(hosts.first { $0.id == acme }?.category == "Acme")
        #expect(hosts.contains { $0.id == perso })
        #expect(hosts.contains { $0.id == neuf })
    }

    @Test("Remplacer adopte l'archive telle quelle")
    func replaceAdoptsArchive() {
        let current = documents([
            TermixHost(id: acme, name: "PX1", hostName: "px1.example"),
            TermixHost(id: perso, name: "NAS", hostName: "nas.local"),
        ])
        let incoming = archive(documents([TermixHost(id: neuf, name: "DB", hostName: "db.example")]))

        let hosts = incoming.applied(to: current, mode: .replace).hosts?.hosts ?? []
        #expect(hosts.map(\.id) == [neuf])
    }

    @Test("Une section absente de l'archive laisse l'existant intact, même en remplacement")
    func absentSectionIsUntouched() {
        var current = documents([TermixHost(id: acme, name: "PX1", hostName: "px1.example")])
        current.snippets = SnippetsDocument(snippets: [Snippet(name: "Logs", body: "tail -f")])

        let incoming = ConfigArchive(
            exportedAt: Date(), documents: ConfigArchive.Documents(hosts: HostsDocument(hosts: []))
        )

        let result = incoming.applied(to: current, mode: .replace)
        #expect(result.hosts?.hosts.isEmpty == true)
        #expect(result.snippets?.snippets.count == 1)
    }

    @Test("Fusionner les préférences conserve les sections repliées des deux côtés")
    func mergesPreferences() {
        var current = ConfigArchive.Documents()
        current.preferences = PreferencesDocument(collapsedSidebarSections: ["hosts:Acme"])

        let incoming = ConfigArchive(
            exportedAt: Date(),
            documents: ConfigArchive.Documents(
                preferences: PreferencesDocument(collapsedSidebarSections: ["snippets"])
            )
        )

        let merged = incoming.applied(to: current, mode: .merge).preferences
        #expect(merged?.collapsedSidebarSections == ["hosts:Acme", "snippets"])
    }

    // MARK: - Résumé

    @Test("Le résumé compte ajouts, mises à jour et retraits")
    func summaryCounts() {
        let current = documents([
            TermixHost(id: acme, name: "PX1", hostName: "px1.example"),
            TermixHost(id: perso, name: "NAS", hostName: "nas.local"),
        ])
        let incoming = archive(documents([
            TermixHost(id: acme, name: "PX1", hostName: "px1.example", category: "Acme"),
            TermixHost(id: neuf, name: "DB", hostName: "db.example"),
        ]))

        let merge = incoming.summary(against: current, mode: .merge)
        let hosts = try? #require(merge.lines.first { $0.label == "Hôtes" })
        #expect(hosts?.added == 1)
        #expect(hosts?.updated == 1)
        #expect(hosts?.removed == 0)

        let replace = incoming.summary(against: current, mode: .replace)
        #expect(replace.lines.first { $0.label == "Hôtes" }?.removed == 1)
        #expect(replace.removedTotal == 1)
    }

    @Test("Les hôtes que le remplacement ferait disparaître sont identifiés")
    func reportsDisappearingHosts() {
        let current = documents([
            TermixHost(id: acme, name: "PX1", hostName: "px1.example"),
            TermixHost(id: perso, name: "NAS", hostName: "nas.local"),
        ])
        let incoming = archive(documents([TermixHost(id: acme, name: "PX1", hostName: "px1.example")]))
        #expect(incoming.disappearingHostIDs(against: current) == [perso])
    }

    @Test("Sans section hôtes, rien ne disparaît")
    func noHostsSectionRemovesNothing() {
        let current = documents([TermixHost(id: acme, name: "PX1", hostName: "px1.example")])
        let incoming = ConfigArchive(exportedAt: Date(), documents: ConfigArchive.Documents())
        #expect(incoming.disappearingHostIDs(against: current).isEmpty)
    }
}
