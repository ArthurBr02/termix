import Foundation
import Testing
@testable import Termix

@Suite("SSHCommandBuilder")
struct SSHCommandBuilderTests {

    private func build(
        _ host: TermixHost, others: [TermixHost] = []
    ) throws -> [String] {
        let index = Dictionary(uniqueKeysWithValues: others.map { ($0.id, $0) })
        return try SSHCommandBuilder.arguments(for: host) { index[$0] }
    }

    // MARK: - Cas nominaux

    @Test("Le minimum : un pseudo-terminal et une destination")
    func minimalHost() throws {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1")
        #expect(try build(host) == ["-tt", "-o", "ForwardAgent=yes", "--", "10.0.0.1"])
    }

    @Test("Utilisateur collé à l'adresse")
    func userIsPrefixed() throws {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1", user: "deploy")
        #expect(try build(host) == ["-tt", "-o", "ForwardAgent=yes", "--", "deploy@10.0.0.1"])
    }

    @Test("Fiche complète")
    func fullHost() throws {
        let host = TermixHost(
            name: "Web",
            hostName: "web.example.net",
            user: "deploy",
            port: 2222,
            identityFile: "/keys/id_ed25519",
            extraOptions: ["ServerAliveInterval=30", "StrictHostKeyChecking=yes"]
        )
        #expect(try build(host) == [
            "-tt",
            "-p", "2222",
            "-i", "/keys/id_ed25519",
            "-o", "ServerAliveInterval=30",
            "-o", "StrictHostKeyChecking=yes",
            "-o", "ForwardAgent=yes",
            "--", "deploy@web.example.net",
        ])
    }

    @Test("Le port 22 n'est pas écrit : c'est déjà celui de ssh")
    func defaultPortIsOmitted() throws {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1", port: nil)
        #expect(!(try build(host).contains("-p")))
    }

    @Test("Le tilde de la clé est développé — ssh ne le fait pas lui-même")
    func identityFileTildeIsExpanded() throws {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1", identityFile: "~/.ssh/id_ed25519")
        let arguments = try build(host)
        let key = try #require(arguments.last { $0.contains("id_ed25519") })
        #expect(key.hasPrefix("/"))
        #expect(!key.contains("~"))
    }

    // MARK: - Rebonds

    @Test("Rebond simple")
    func singleJump() throws {
        let bastion = TermixHost(name: "Bastion", hostName: "bastion.example.net", user: "arthur")
        let web = TermixHost(
            name: "Web", hostName: "10.0.0.1", user: "deploy", proxyJumpID: bastion.id
        )
        #expect(try build(web, others: [bastion]) == [
            "-tt", "-J", "arthur@bastion.example.net",
            "-o", "ForwardAgent=yes", "--", "deploy@10.0.0.1",
        ])
    }

    @Test("Le port du rebond est collé au format hôte:port")
    func jumpCarriesItsPort() throws {
        let bastion = TermixHost(name: "Bastion", hostName: "b.example.net", user: "a", port: 2222)
        let web = TermixHost(name: "Web", hostName: "10.0.0.1", proxyJumpID: bastion.id)
        let arguments = try build(web, others: [bastion])
        #expect(arguments.contains("a@b.example.net:2222"))
    }

    @Test("Chaîne de rebonds, dans l'ordre de traversée")
    func chainedJumps() throws {
        let outer = TermixHost(name: "Externe", hostName: "outer.example.net")
        let inner = TermixHost(name: "Interne", hostName: "inner.local", proxyJumpID: outer.id)
        let web = TermixHost(name: "Web", hostName: "10.0.0.1", proxyJumpID: inner.id)

        let arguments = try build(web, others: [outer, inner])
        let jumpIndex = try #require(arguments.firstIndex(of: "-J"))
        #expect(arguments[jumpIndex + 1] == "inner.local,outer.example.net")
    }

    @Test("Un rebond qui tourne en rond est refusé")
    func jumpCycleIsRejected() throws {
        var first = TermixHost(name: "Un", hostName: "un.example.net")
        var second = TermixHost(name: "Deux", hostName: "deux.example.net")
        first.proxyJumpID = second.id
        second.proxyJumpID = first.id

        #expect(throws: SSHCommandBuilder.BuildError.self) {
            try build(first, others: [first, second])
        }
    }

    @Test("Un rebond supprimé entre-temps est signalé")
    func missingJumpIsRejected() {
        let web = TermixHost(name: "Web", hostName: "10.0.0.1", proxyJumpID: UUID())
        #expect(throws: SSHCommandBuilder.BuildError.unknownProxyJump) {
            try build(web)
        }
    }

    // MARK: - Injection d'argument

    @Test("Le `--` ferme l'analyse d'options avant la destination")
    func doubleDashPrecedesDestination() throws {
        let arguments = try build(TermixHost(name: "Web", hostName: "10.0.0.1"))
        let dash = try #require(arguments.firstIndex(of: "--"))
        #expect(dash == arguments.count - 2)
    }

    @Test("Une adresse commençant par un tiret est refusée")
    func rejectsDashLeadingHostName() {
        // Sans ça, `ssh` lirait la destination comme une option : le scénario d'attaque est
        // exactement celui-là, un ProxyCommand glissé dans un champ de la fiche.
        let host = TermixHost(name: "Piège", hostName: "-oProxyCommand=touch /tmp/pwned")
        #expect(throws: SSHCommandBuilder.BuildError.self) { try build(host) }
    }

    @Test("Un utilisateur commençant par un tiret est refusé")
    func rejectsDashLeadingUser() {
        let host = TermixHost(name: "Piège", hostName: "10.0.0.1", user: "-oProxyCommand=id")
        #expect(throws: SSHCommandBuilder.BuildError.self) { try build(host) }
    }

    @Test("Espaces et caractères de contrôle refusés dans l'adresse",
          arguments: [" ", "\t", "\n", "\r", "\u{0}"])
    func rejectsWhitespaceAndControls(character: String) {
        let host = TermixHost(name: "Piège", hostName: "10.0.0.1\(character)suite")
        #expect(throws: SSHCommandBuilder.BuildError.self) { try build(host) }
    }

    @Test("Une option avancée à espaces est acceptée : ProxyCommand en a besoin")
    func allowsSpacesInExtraOptions() throws {
        // `-o` consomme son argument entier, il n'y a ni shell ni redécoupage. Refuser les espaces
        // ici rendrait inutilisables les hôtes derrière un ProxyCommand — OrbStack, par exemple.
        let host = TermixHost(
            name: "Orb",
            hostName: "127.0.0.1",
            extraOptions: ["ProxyCommand=/Applications/Mon App.app/helper ssh-proxy 501"]
        )
        let arguments = try build(host)
        #expect(arguments.contains("ProxyCommand=/Applications/Mon App.app/helper ssh-proxy 501"))
    }

    @Test("Un chemin de clé à espaces est accepté")
    func allowsSpacesInIdentityFile() throws {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1", identityFile: "/keys/ma clé")
        #expect(try build(host).contains("/keys/ma clé"))
    }

    @Test("Une adresse vide est refusée")
    func rejectsEmptyHostName() {
        #expect(throws: SSHCommandBuilder.BuildError.emptyHostName) {
            try build(TermixHost(name: "Vide", hostName: "   "))
        }
    }

    @Test("Port hors bornes refusé", arguments: [0, -1, 65536, 100_000])
    func rejectsInvalidPort(port: Int) {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1", port: port)
        #expect(throws: SSHCommandBuilder.BuildError.invalidPort(port)) { try build(host) }
    }

    @Test("Une option avancée à saut de ligne est refusée")
    func rejectsNewlineInExtraOption() {
        let host = TermixHost(
            name: "Web", hostName: "10.0.0.1", extraOptions: ["A=b\nProxyCommand=id"]
        )
        #expect(throws: SSHCommandBuilder.BuildError.self) { try build(host) }
    }

    @Test("Un rebond invalide contamine l'hôte qui s'en sert")
    func invalidJumpIsRejected() {
        let bastion = TermixHost(name: "Piège", hostName: "-oProxyCommand=id")
        let web = TermixHost(name: "Web", hostName: "10.0.0.1", proxyJumpID: bastion.id)
        #expect(throws: SSHCommandBuilder.BuildError.self) { try build(web, others: [bastion]) }
    }

    // MARK: - Transfert d'agent

    @Test("Le transfert d'agent est posé explicitement, et coché par défaut")
    func forwardAgentIsExplicitAndOnByDefault() throws {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1")
        #expect(host.forwardAgent)
        #expect(try build(host).contains("ForwardAgent=yes"))
    }

    @Test("Décoché, l'option est posée à `no` — pas simplement omise")
    func forwardAgentOffIsStated() throws {
        // L'omettre laisserait le `ssh_config` décider, et le maître de multiplexage figerait ce
        // choix pour toutes les sessions suivantes.
        let host = TermixHost(name: "Web", hostName: "10.0.0.1", forwardAgent: false)
        let arguments = try build(host)
        #expect(arguments.contains("ForwardAgent=no"))
        #expect(!arguments.contains("ForwardAgent=yes"))
    }

    @Test("Un ForwardAgent écrit dans la fiche l'emporte sur le nôtre")
    func extraOptionWinsOverForwardAgent() throws {
        let host = TermixHost(
            name: "Web", hostName: "10.0.0.1", extraOptions: ["ForwardAgent=no"]
        )
        let arguments = try build(host)
        let theirs = try #require(arguments.firstIndex(of: "ForwardAgent=no"))
        let ours = try #require(arguments.firstIndex(of: "ForwardAgent=yes"))
        #expect(theirs < ours)
    }

    // MARK: - Renouvellement du maître

    @Test("Une option figée par le maître exige d'en ouvrir un neuf", arguments: [0, 1, 2, 3])
    func freezingChangesRequireFreshMaster(field: Int) {
        let jump = TermixHost(name: "Bastion", hostName: "b.example.net")
        let before = TermixHost(name: "Web", hostName: "10.0.0.1", user: "deploy")
        var after = before
        switch field {
        case 0: after.forwardAgent = false
        case 1: after.identityFile = "/keys/id_ed25519"
        case 2: after.proxyJumpID = jump.id
        default: after.extraOptions = ["ServerAliveInterval=30"]
        }
        #expect(SSHCommandBuilder.requiresFreshControlMaster(from: before, to: after) {
            $0 == jump.id ? jump : nil
        })
    }

    @Test("Ce que le maître ne fige pas le laisse en place")
    func cosmeticChangesKeepTheMaster() {
        let before = TermixHost(name: "Web", hostName: "10.0.0.1", user: "deploy")
        var after = before
        after.name = "Serveur web"
        after.note = "à migrer"
        after.category = "Prod"
        after.isProduction = true
        after.lastConnected = Date()
        #expect(!SSHCommandBuilder.requiresFreshControlMaster(from: before, to: after) { _ in nil })
    }

    @Test("Changer de destination ne demande rien : le socket n'est déjà plus le même")
    func newDestinationNeedsNoExit() {
        let before = TermixHost(name: "Web", hostName: "10.0.0.1", user: "deploy")
        var after = before
        after.hostName = "10.0.0.2"
        after.forwardAgent = false
        #expect(!SSHCommandBuilder.requiresFreshControlMaster(from: before, to: after) { _ in nil })
    }

    // MARK: - Multiplexage

    @Test("Sans chemin de socket, aucune option de multiplexage")
    func noControlPathNoOptions() throws {
        #expect(!(try build(TermixHost(name: "Web", hostName: "10.0.0.1")).contains { $0.hasPrefix("Control") }))
    }

    @Test("Les trois options de multiplexage sont posées, avant le --")
    func multiplexingOptionsArePlaced() throws {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1")
        let arguments = try SSHCommandBuilder.arguments(
            for: host, controlPath: "/tmp/cm/%C"
        ) { _ in nil }

        #expect(arguments == [
            "-tt",
            "-o", "ForwardAgent=yes",
            "-o", "ControlMaster=auto",
            "-o", "ControlPath=/tmp/cm/%C",
            "-o", "ControlPersist=60",
            "--", "10.0.0.1",
        ])
    }

    @Test("Les options de la fiche précèdent celles du multiplexage")
    func hostOptionsWinOverMultiplexing() throws {
        // `ssh` retient la **première** valeur obtenue pour une option : c'est ce qui permet à un
        // `ControlMaster=no` écrit dans la fiche de désactiver le multiplexage pour un serveur qui
        // le supporte mal, sans code dédié.
        let host = TermixHost(
            name: "Vieux", hostName: "10.0.0.1", extraOptions: ["ControlMaster=no"]
        )
        let arguments = try SSHCommandBuilder.arguments(
            for: host, controlPath: "/tmp/cm/%C"
        ) { _ in nil }

        let theirs = try #require(arguments.firstIndex(of: "ControlMaster=no"))
        let ours = try #require(arguments.firstIndex(of: "ControlMaster=auto"))
        #expect(theirs < ours)
    }

    @Test("Le cd de reprise reste le tout dernier argument")
    func resumeCommandStaysLast() throws {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1")
        let arguments = try SSHCommandBuilder.arguments(
            for: host, initialDirectory: "/srv/app", controlPath: "/tmp/cm/%C"
        ) { _ in nil }

        #expect(arguments.last?.hasPrefix("cd -- '/srv/app'") == true)
        #expect(arguments[arguments.count - 2] == "10.0.0.1")
    }
}

@Suite("Endpoint du canal de contrôle")
struct ControlEndpointTests {

    private func endpoint(_ host: TermixHost, path: String = "/tmp/cm/%C") throws -> ControlEndpoint {
        try SSHCommandBuilder.controlEndpoint(for: host, controlPath: path)
    }

    @Test("Les options interdisent toute connexion neuve")
    func neverOpensAFreshConnection() throws {
        // Le cœur du canal : sans maître vivant, `ssh` retomberait sur une connexion complète,
        // donc 2FA rejouée et clé FIDO qui clignote pour un simple clic dans l'app.
        let options = try endpoint(TermixHost(name: "Web", hostName: "10.0.0.1")).options
        #expect(options.contains("ProxyCommand=/usr/bin/false"))
        #expect(options.contains("ControlMaster=no"))
        #expect(options.contains("BatchMode=yes"))
        #expect(options.contains("ControlPath=/tmp/cm/%C"))
    }

    @Test("Le port suit, parce que %C en dépend")
    func portIsCarried() throws {
        // `%C` est le condensé de `%l%h%p%r` : oublier le port désignerait un autre socket, donc
        // aucun, et le canal se croirait indisponible alors qu'une session est ouverte.
        let host = TermixHost(name: "Web", hostName: "10.0.0.1", user: "deploy", port: 2222)
        let endpoint = try endpoint(host)
        #expect(endpoint.options.contains("2222"))
        #expect(endpoint.destination == "deploy@10.0.0.1")
    }

    @Test("Ni clé ni rebond : ils n'entrent pas dans %C et le canal ne se connecte pas")
    func connectionDetailsAreLeftOut() throws {
        let bastion = TermixHost(name: "Bastion", hostName: "b.example.net")
        let host = TermixHost(
            name: "Web",
            hostName: "10.0.0.1",
            identityFile: "/keys/id_ed25519",
            proxyJumpID: bastion.id,
            extraOptions: ["ServerAliveInterval=30"]
        )
        let options = try endpoint(host).options
        #expect(!options.contains("-i"))
        #expect(!options.contains("-J"))
        #expect(!options.contains("ServerAliveInterval=30"))
    }

    @Test("Une commande part sans tty, après un --")
    func commandArgumentsCloseOptionParsing() throws {
        let arguments = try endpoint(TermixHost(name: "Web", hostName: "10.0.0.1"))
            .arguments(running: "uptime")
        #expect(arguments.contains("-T"))
        let dash = try #require(arguments.firstIndex(of: "--"))
        #expect(Array(arguments[dash...]) == ["--", "10.0.0.1", "uptime"])
    }

    @Test("Le verbe de multiplexage ne porte pas de commande")
    func verbArguments() throws {
        let arguments = try endpoint(TermixHost(name: "Web", hostName: "10.0.0.1"))
            .arguments(verb: "check")
        #expect(arguments.suffix(4) == ["-O", "check", "--", "10.0.0.1"])
    }

    @Test("Une fiche piégée est refusée ici aussi")
    func rejectsHostileHost() {
        let host = TermixHost(name: "Piège", hostName: "-oProxyCommand=touch /tmp/pwned")
        #expect(throws: SSHCommandBuilder.BuildError.self) { try endpoint(host) }
    }
}

@Suite("Document des hôtes")
struct HostsDocumentTests {
    @Test("Aller-retour JSON")
    func roundTrip() async throws {
        let directory = FileManager.default.temporaryDirectory
            .appending(path: "termix-hosts-\(UUID().uuidString)")
        defer { try? FileManager.default.removeItem(at: directory) }

        let bastion = TermixHost(name: "Bastion", hostName: "b.example.net", user: "arthur", port: 2222)
        let web = TermixHost(
            name: "Web",
            hostName: "10.0.0.1",
            user: "deploy",
            identityFile: "~/.ssh/id_ed25519",
            proxyJumpID: bastion.id,
            extraOptions: ["ServerAliveInterval=30"],
            isProduction: true,
            note: "attention"
        )

        let store = JSONStore(directory: directory)
        try await store.save(HostsDocument(hosts: [bastion, web]))
        let reloaded = try #require(try await store.load(HostsDocument.self))

        #expect(reloaded.schemaVersion == HostsDocument.currentSchemaVersion)
        #expect(reloaded.hosts == [bastion, web])
    }

    @Test("Le format de hosts.json version 1 reste lisible")
    func decodesPinnedSchemaVersion1() async throws {
        // Contenu figé volontairement : c'est le contrat avec les fichiers déjà écrits. Le jour où
        // ce test casse, il faut une migration, pas un ajustement du JSON.
        let directory = FileManager.default.temporaryDirectory
            .appending(path: "termix-hosts-\(UUID().uuidString)")
        defer { try? FileManager.default.removeItem(at: directory) }
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try """
        {
          "hosts" : [
            {
              "extraOptions" : [ "ServerAliveInterval=30" ],
              "hostName" : "10.0.0.1",
              "id" : "1B4E28BA-2FA1-11D2-883F-000000000001",
              "identityFile" : "~/.ssh/id_ed25519",
              "isProduction" : true,
              "name" : "Serveur web",
              "port" : 2222,
              "user" : "deploy"
            }
          ],
          "schemaVersion" : 1
        }
        """.write(to: directory.appending(path: "hosts.json"), atomically: true, encoding: .utf8)

        let document = try #require(try await JSONStore(directory: directory).load(HostsDocument.self))
        let host = try #require(document.hosts.first)
        #expect(host.name == "Serveur web")
        #expect(host.port == 2222)
        #expect(host.isProduction)
        #expect(host.proxyJumpID == nil)
        #expect(host.lastConnected == nil)

        // La fiche relue doit produire une ligne de commande valide, pas seulement se décoder.
        let arguments = try SSHCommandBuilder.arguments(for: host) { _ in nil }
        #expect(arguments.last == "deploy@10.0.0.1")
        #expect(arguments.contains("2222"))
    }
}
