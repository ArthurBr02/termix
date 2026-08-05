import Foundation
import Testing
@testable import Termix

/// Ces tests lancent un vrai `/usr/bin/ssh`, mais **ne touchent jamais au réseau** : sans maître de
/// multiplexage, le `ProxyCommand=/usr/bin/false` de l'endpoint fait échouer la connexion sur place.
/// C'est précisément la propriété qu'on veut éprouver.
@Suite("Canal de contrôle")
struct ControlChannelTests {

    /// Adresse de documentation (TEST-NET-2, RFC 5737) : non routable, donc si jamais le
    /// `ProxyCommand` cessait de jouer son rôle, le test le dirait en s'éternisant.
    private static let unreachable = "198.51.100.7"

    private func channel(socketDirectory: String = "/tmp/termix-tests-absent") throws -> ControlChannel {
        let host = TermixHost(name: "Fantôme", hostName: Self.unreachable)
        let endpoint = try SSHCommandBuilder.controlEndpoint(
            for: host, controlPath: "\(socketDirectory)/%C"
        )
        return ControlChannel(endpoint: endpoint)
    }

    @Test("Sans maître, la sonde répond non")
    func probeFailsWithoutMaster() async throws {
        let channel = try channel()
        #expect(await channel.probe() == false)
    }

    @Test("Sans maître, une commande répond « indisponible » sans se connecter")
    func runReportsUnavailable() async throws {
        // Le point non négociable du canal : pas de connexion de secours. Une connexion neuve
        // rejouerait la 2FA ou ferait clignoter une clé FIDO sur un simple clic dans l'app.
        let started = ContinuousClock.now
        await #expect(throws: ControlChannel.ChannelError.unavailable) {
            try await channel().run("uptime")
        }
        // Un aller-retour réseau vers une adresse non routable prendrait des dizaines de secondes.
        #expect(started.duration(to: .now) < .seconds(3))
    }

    @Test("Une écriture sans maître échoue avant d'avoir touché quoi que ce soit")
    func writeReportsUnavailable() async throws {
        await #expect(throws: ControlChannel.ChannelError.unavailable) {
            try await channel().write(Data("contenu".utf8), to: "/etc/cron.d/termix")
        }
    }

    @Test("Le message d'erreur explique quoi faire")
    func unavailableIsExplained() {
        // Il apparaît tel quel dans l'interface : « code 255 » n'aiderait personne.
        let message = String(describing: ControlChannel.ChannelError.unavailable)
        #expect(message.contains("session"))
    }
}
