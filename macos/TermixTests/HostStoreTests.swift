import Foundation
import Testing
@testable import Termix

@Suite("HostStore — catégories")
@MainActor
struct HostStoreTests {

    private func temporaryDirectory() -> URL {
        FileManager.default.temporaryDirectory.appending(path: "termix-tests-\(UUID().uuidString)")
    }

    private func makeStore(_ hosts: [TermixHost]) async -> (HostStore, URL) {
        let directory = temporaryDirectory()
        let store = HostStore(store: JSONStore(directory: directory))
        await store.load()
        for host in hosts { await store.save(host) }
        return (store, directory)
    }

    @Test("Les catégories se déduisent des hôtes, dédupliquées et triées")
    func derivesCategories() async {
        let (store, directory) = await makeStore([
            TermixHost(name: "b", hostName: "b.example", category: "Perso"),
            TermixHost(name: "a", hostName: "a.example", category: "Acme"),
            TermixHost(name: "c", hostName: "c.example", category: "Acme"),
            TermixHost(name: "d", hostName: "d.example"),
        ])
        defer { try? FileManager.default.removeItem(at: directory) }

        #expect(store.categories == ["Acme", "Perso"])
        #expect(store.hosts(in: "Acme").map(\.name) == ["a", "c"])
        #expect(store.hosts(in: nil).map(\.name) == ["d"])
    }

    @Test("Une catégorie vide ou en blanc n'existe pas")
    func ignoresBlankCategories() async {
        let (store, directory) = await makeStore([
            TermixHost(name: "a", hostName: "a.example", category: ""),
            TermixHost(name: "b", hostName: "b.example", category: "   "),
        ])
        defer { try? FileManager.default.removeItem(at: directory) }

        #expect(store.categories.isEmpty)

        // La saisie est rognée à l'enregistrement ; le blanc pur vaut « aucune ».
        await store.setCategory("  Acme  ", for: store.hosts[0].id)
        await store.setCategory("   ", for: store.hosts[1].id)
        #expect(store.categories == ["Acme"])
    }

    @Test("Renommer une catégorie déplace tous ses hôtes, et eux seuls")
    func renamesCategory() async {
        let (store, directory) = await makeStore([
            TermixHost(name: "a", hostName: "a.example", category: "Acme"),
            TermixHost(name: "b", hostName: "b.example", category: "Acme"),
            TermixHost(name: "c", hostName: "c.example", category: "Perso"),
        ])
        defer { try? FileManager.default.removeItem(at: directory) }

        await store.rename(category: "Acme", to: "Acme SA")
        #expect(store.categories == ["Acme SA", "Perso"])
        #expect(store.hosts(in: "Acme SA").map(\.name) == ["a", "b"])
        #expect(store.hosts(in: "Perso").map(\.name) == ["c"])
    }

    @Test("Dissoudre une catégorie ne supprime aucun hôte")
    func clearingCategoryKeepsHosts() async {
        let (store, directory) = await makeStore([
            TermixHost(name: "a", hostName: "a.example", category: "Acme"),
            TermixHost(name: "b", hostName: "b.example", category: "Acme"),
            TermixHost(name: "c", hostName: "c.example", category: "Perso"),
        ])
        defer { try? FileManager.default.removeItem(at: directory) }

        await store.clearCategory("Acme")
        #expect(store.hosts.count == 3)
        #expect(store.categories == ["Perso"])
        #expect(store.hosts(in: nil).map(\.name) == ["a", "b"])
    }

    @Test("La dernière catégorie quittée disparaît d'elle-même")
    func lastMemberLeavingRemovesCategory() async {
        let (store, directory) = await makeStore([
            TermixHost(name: "a", hostName: "a.example", category: "Acme"),
        ])
        defer { try? FileManager.default.removeItem(at: directory) }

        let identifier = store.hosts[0].id
        await store.setCategory(nil, for: identifier)
        #expect(store.categories.isEmpty)
        #expect(store.hosts.count == 1)
    }

    @Test("La catégorie survit à un aller-retour sur disque")
    func persistsCategory() async {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }

        let first = HostStore(store: JSONStore(directory: directory))
        await first.load()
        await first.save(TermixHost(name: "a", hostName: "a.example", category: "Acme"))

        let second = HostStore(store: JSONStore(directory: directory))
        await second.load()
        #expect(second.categories == ["Acme"])
    }
}
