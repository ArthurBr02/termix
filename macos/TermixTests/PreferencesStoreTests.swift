import Foundation
import Testing
@testable import Termix

@Suite("PreferencesStore")
@MainActor
struct PreferencesStoreTests {

    private func temporaryDirectory() -> URL {
        FileManager.default.temporaryDirectory.appending(path: "termix-tests-\(UUID().uuidString)")
    }

    private func write(_ json: String, in directory: URL) throws {
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try json.write(
            to: directory.appending(path: "preferences.json"), atomically: true, encoding: .utf8
        )
    }

    @Test("Sans fichier, les motifs livrés s'appliquent")
    func defaultsWithoutFile() async {
        let store = PreferencesStore(store: JSONStore(directory: temporaryDirectory()))
        await store.load()
        #expect(store.dangerRules.map(\.key) == DangerRule.builtIn.map(\.key))
    }

    /// Contenu figé volontairement : c'est le contrat avec les fichiers déjà écrits chez les
    /// utilisateurs. Le jour où ce test casse, il faut une migration.
    @Test("Le format de preferences.json version 1 reste lisible")
    func decodesPinnedSchemaVersion1() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try write(
            """
            {
              "dangerRules" : [
                {
                  "id" : "11111111-1111-1111-1111-111111111111",
                  "isEnabled" : false,
                  "key" : "rm-recursive-force",
                  "name" : "Suppression récursive forcée",
                  "pattern" : "\\\\brm\\\\s+-rf\\\\b"
                },
                {
                  "id" : "22222222-2222-2222-2222-222222222222",
                  "isEnabled" : true,
                  "name" : "Déploiement",
                  "pattern" : "deploy --prod"
                }
              ],
              "schemaVersion" : 1
            }
            """,
            in: directory
        )

        let store = PreferencesStore(store: JSONStore(directory: directory))
        await store.load()

        let custom = try #require(store.dangerRules.first { $0.name == "Déploiement" })
        #expect(custom.isBuiltIn == false)
        let stored = try #require(store.dangerRules.first { $0.key == "rm-recursive-force" })
        // L'état désactivé vient du fichier, pas des valeurs livrées.
        #expect(stored.isEnabled == false)
    }

    @Test("Une règle livrée absente du fichier est ajoutée sans écraser les autres")
    func mergesNewBuiltInRules() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try write(
            """
            {
              "dangerRules" : [
                {
                  "id" : "11111111-1111-1111-1111-111111111111",
                  "isEnabled" : false,
                  "key" : "rm-recursive-force",
                  "name" : "Suppression récursive forcée",
                  "pattern" : "\\\\brm\\\\s+-rf\\\\b"
                }
              ],
              "schemaVersion" : 1
            }
            """,
            in: directory
        )

        let store = PreferencesStore(store: JSONStore(directory: directory))
        await store.load()

        #expect(store.dangerRules.count == DangerRule.builtIn.count)
        #expect(store.dangerRules.first { $0.key == "rm-recursive-force" }?.isEnabled == false)
        #expect(store.dangerRules.first { $0.key == "mkfs" }?.isEnabled == true)
    }

    @Test("Une règle livrée ne se supprime pas, elle se désactive")
    func builtInRulesCannotBeDeleted() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = PreferencesStore(store: JSONStore(directory: directory))
        await store.load()

        let builtIn = try #require(store.dangerRules.first)
        await store.delete(builtIn.id)
        #expect(store.dangerRules.contains { $0.id == builtIn.id })

        await store.setEnabled(false, for: builtIn.id)
        #expect(store.dangerRules.first { $0.id == builtIn.id }?.isEnabled == false)
    }

    @Test("Une règle de l'utilisateur s'ajoute, se modifie et se supprime")
    func customRuleLifecycle() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = PreferencesStore(store: JSONStore(directory: directory))
        await store.load()

        var rule = DangerRule(name: "Déploiement", pattern: "deploy --prod")
        await store.save(rule)
        #expect(store.dangerRules.contains { $0.id == rule.id })

        rule.name = "Déploiement production"
        await store.save(rule)
        #expect(store.dangerRules.first { $0.id == rule.id }?.name == "Déploiement production")

        await store.delete(rule.id)
        #expect(!store.dangerRules.contains { $0.id == rule.id })
    }

    @Test("Rétablir les motifs livrés conserve ceux de l'utilisateur")
    func restoreKeepsCustomRules() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = PreferencesStore(store: JSONStore(directory: directory))
        await store.load()

        let custom = DangerRule(name: "Déploiement", pattern: "deploy --prod")
        await store.save(custom)
        let builtIn = try #require(store.dangerRules.first { $0.isBuiltIn })
        await store.setEnabled(false, for: builtIn.id)

        await store.restoreBuiltInRules()
        #expect(store.dangerRules.first { $0.key == builtIn.key }?.isEnabled == true)
        #expect(store.dangerRules.contains { $0.id == custom.id })
    }

    @Test("Un fichier sans optionAsMeta garde le comportement Meta")
    func optionAsMetaDefaultsWhenAbsent() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try write(#"{ "dangerRules" : [], "schemaVersion" : 1 }"#, in: directory)

        let store = PreferencesStore(store: JSONStore(directory: directory))
        await store.load()
        #expect(store.optionAsMeta)
    }

    @Test("Le comportement de la touche Option se relit")
    func optionAsMetaRoundTrip() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }

        let first = PreferencesStore(store: JSONStore(directory: directory))
        await first.load()
        await first.setOptionAsMeta(false)

        let second = PreferencesStore(store: JSONStore(directory: directory))
        await second.load()
        #expect(second.optionAsMeta == false)
    }

    @Test("Ce qui est enregistré se relit à l'identique")
    func roundTrip() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }

        let first = PreferencesStore(store: JSONStore(directory: directory))
        await first.load()
        await first.save(DangerRule(name: "Déploiement", pattern: "deploy --prod"))

        let second = PreferencesStore(store: JSONStore(directory: directory))
        await second.load()
        #expect(second.dangerRules.map(\.name) == first.dangerRules.map(\.name))
    }
}
