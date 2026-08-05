import Foundation
import Testing
@testable import Termix

@Suite("CronHistoryStore")
@MainActor
struct CronHistoryStoreTests {

    private func temporaryDirectory() -> URL {
        FileManager.default.temporaryDirectory.appending(path: "termix-tests-\(UUID().uuidString)")
    }

    private func entry(
        hostID: UUID, branchID: String = "user", at date: Date = Date(), content: String = "x"
    ) -> CronHistoryEntry {
        CronHistoryEntry(
            hostID: hostID, hostName: "PX1", branchID: branchID, branchTitle: "Ma crontab",
            savedAt: date, content: Data(content.utf8)
        )
    }

    @Test("Ce qui est rangé se relit à l'identique, octet pour octet")
    func roundTrip() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let hostID = UUID()

        let first = CronHistoryStore(store: JSONStore(directory: directory))
        await first.load()
        await first.record(entry(hostID: hostID, content: "15 3 * * * /bin/true\n"))

        let second = CronHistoryStore(store: JSONStore(directory: directory))
        await second.load()
        let restored = try #require(second.versions(hostID: hostID, branchID: "user").first)
        #expect(String(decoding: restored.content, as: UTF8.self) == "15 3 * * * /bin/true\n")
    }

    @Test("Les versions sont rendues de la plus récente à la plus ancienne")
    func newestFirst() async {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let hostID = UUID()
        let store = CronHistoryStore(store: JSONStore(directory: directory))
        await store.load()

        let old = Date(timeIntervalSince1970: 1_000_000)
        await store.record(entry(hostID: hostID, at: old, content: "ancien"))
        await store.record(entry(hostID: hostID, at: old.addingTimeInterval(60), content: "récent"))

        let versions = store.versions(hostID: hostID, branchID: "user")
        #expect(versions.map { String(decoding: $0.content, as: UTF8.self) } == ["récent", "ancien"])
    }

    @Test("Le nombre de versions par fichier est plafonné, la plus ancienne part")
    func capped() async {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let hostID = UUID()
        let store = CronHistoryStore(store: JSONStore(directory: directory))
        await store.load()

        let base = Date(timeIntervalSince1970: 1_000_000)
        for index in 0...CronHistoryStore.versionsPerBranch {
            await store.record(entry(
                hostID: hostID, at: base.addingTimeInterval(Double(index) * 60),
                content: "v\(index)"
            ))
        }

        let versions = store.versions(hostID: hostID, branchID: "user")
        #expect(versions.count == CronHistoryStore.versionsPerBranch)
        #expect(!versions.contains { String(decoding: $0.content, as: UTF8.self) == "v0" })
    }

    @Test("Les branches et les hôtes ne se mélangent pas")
    func isolatedPerBranchAndHost() async {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let first = UUID()
        let second = UUID()
        let store = CronHistoryStore(store: JSONStore(directory: directory))
        await store.load()

        await store.record(entry(hostID: first, branchID: "user"))
        await store.record(entry(hostID: first, branchID: "/etc/crontab"))
        await store.record(entry(hostID: second, branchID: "user"))

        #expect(store.versions(hostID: first, branchID: "user").count == 1)
        #expect(store.versions(hostID: first, branchID: "/etc/crontab").count == 1)
        #expect(store.versions(hostID: second, branchID: "user").count == 1)
    }

    /// Contenu figé volontairement : c'est le contrat avec les fichiers déjà écrits.
    @Test("Le format de cron-history.json version 1 reste lisible")
    func decodesPinnedSchemaVersion1() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try """
        {
          "entries" : [
            {
              "branchID" : "user",
              "branchTitle" : "Ma crontab",
              "content" : "MTUgMyAqICogKiAvYmluL3RydWUK",
              "hostID" : "11111111-1111-1111-1111-111111111111",
              "hostName" : "PX1",
              "id" : "22222222-2222-2222-2222-222222222222",
              "savedAt" : 776000000
            }
          ],
          "schemaVersion" : 1
        }
        """.write(
            to: directory.appending(path: "cron-history.json"), atomically: true, encoding: .utf8
        )

        let store = CronHistoryStore(store: JSONStore(directory: directory))
        await store.load()
        let hostID = try #require(UUID(uuidString: "11111111-1111-1111-1111-111111111111"))
        let restored = try #require(store.versions(hostID: hostID, branchID: "user").first)
        #expect(String(decoding: restored.content, as: UTF8.self) == "15 3 * * * /bin/true\n")
        // Le schéma 1 écrivait la date en secondes depuis l'époque de référence d'Apple.
        #expect(restored.savedAt == Date(timeIntervalSinceReferenceDate: 776_000_000))
    }

    /// Contenu figé volontairement : c'est le contrat avec les fichiers écrits depuis la bascule.
    @Test("Le format de cron-history.json version 2 porte la date en ISO-8601")
    func decodesPinnedSchemaVersion2() async throws {
        let directory = temporaryDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try """
        {
          "entries" : [
            {
              "branchID" : "user",
              "branchTitle" : "Ma crontab",
              "content" : "MTUgMyAqICogKiAvYmluL3RydWUK",
              "hostID" : "11111111-1111-1111-1111-111111111111",
              "hostName" : "PX1",
              "id" : "22222222-2222-2222-2222-222222222222",
              "savedAt" : "2025-08-04T11:33:20Z"
            }
          ],
          "schemaVersion" : 2
        }
        """.write(
            to: directory.appending(path: "cron-history.json"), atomically: true, encoding: .utf8
        )

        let store = CronHistoryStore(store: JSONStore(directory: directory))
        await store.load()
        let hostID = try #require(UUID(uuidString: "11111111-1111-1111-1111-111111111111"))
        let restored = try #require(store.versions(hostID: hostID, branchID: "user").first)
        #expect(restored.savedAt == Date(timeIntervalSinceReferenceDate: 776_000_000))
    }
}
