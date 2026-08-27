import Foundation
import Testing
@testable import Termix

@Suite("TermixHost — relecture")
struct TermixHostTests {

    private func decode(_ json: String) throws -> HostsDocument {
        let decoder = JSONDecoder()
        decoder.dateDecodingStrategy = .iso8601
        return try decoder.decode(HostsDocument.self, from: Data(json.utf8))
    }

    @Test("Une fiche neuve transfère l'agent")
    func newHostForwardsAgent() {
        #expect(TermixHost(name: "Web", hostName: "10.0.0.1").forwardAgent)
    }

    @Test("Une fiche écrite avant l'option se relit avec le transfert coché")
    func historicalHostForwardsAgent() throws {
        let document = try decode(#"""
        {
          "schemaVersion" : 3,
          "hosts" : [
            {
              "id" : "1B4E28BA-2FA1-11D2-883F-0016D3CCA427",
              "name" : "Web",
              "hostName" : "10.0.0.1",
              "extraOptions" : [],
              "isProduction" : false
            }
          ]
        }
        """#)
        #expect(document.hosts.first?.forwardAgent == true)
    }

    @Test("Le champ ne force pas de nouvelle version de schéma")
    func schemaVersionIsUnchanged() {
        // Ajouté facultatif : une version qui l'ignore relit le fichier au lieu de le refuser.
        #expect(HostsDocument.currentSchemaVersion == 3)
    }

    @Test("Décoché, le champ survit à l'aller-retour sur disque", arguments: [true, false])
    func forwardAgentSurvivesRoundTrip(value: Bool) throws {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1", forwardAgent: value)
        let encoder = JSONEncoder()
        encoder.dateEncodingStrategy = .iso8601
        let data = try encoder.encode(HostsDocument(hosts: [host]))
        let document = try decode(String(decoding: data, as: UTF8.self))
        #expect(document.hosts.first?.forwardAgent == value)
    }

    @Test("Les autres champs facultatifs se relisent encore")
    func optionalFieldsStillDecode() throws {
        let document = try decode(#"""
        {
          "schemaVersion" : 3,
          "hosts" : [
            {
              "id" : "1B4E28BA-2FA1-11D2-883F-0016D3CCA427",
              "name" : "Web",
              "hostName" : "10.0.0.1",
              "user" : "deploy",
              "port" : 2222,
              "identityFile" : "~/.ssh/id_rsa",
              "extraOptions" : ["ServerAliveInterval=30"],
              "forwardAgent" : false,
              "isProduction" : true,
              "lastConnected" : "2026-08-27T08:13:50Z",
              "note" : "à migrer",
              "category" : "Prod"
            }
          ]
        }
        """#)
        let host = try #require(document.hosts.first)
        #expect(host.user == "deploy")
        #expect(host.port == 2222)
        #expect(host.identityFile == "~/.ssh/id_rsa")
        #expect(host.extraOptions == ["ServerAliveInterval=30"])
        #expect(!host.forwardAgent)
        #expect(host.isProduction)
        #expect(host.lastConnected == Date(timeIntervalSince1970: 1_787_818_430))
        #expect(host.note == "à migrer")
        #expect(host.category == "Prod")
    }
}
