import Foundation
import Testing
@testable import Termix

/// Système de fichiers en mémoire. Aucun test de cette suite ne doit approcher d'un vrai `~/.ssh`.
private final class MemoryFileSystem: SSHFileSystem, @unchecked Sendable {
    // `@unchecked Sendable` assumé : instance confinée à un test, jamais partagée entre tâches.
    private let lock = NSLock()
    private var files: [String: String] = [:]
    private var directories: Set<String> = []
    private(set) var permissions: [String: Int] = [:]
    /// Chemins écrits, dans l'ordre — c'est ce qui permet d'affirmer qu'un fichier n'a pas bougé.
    private(set) var writes: [String] = []

    init(files: [String: String] = [:]) {
        self.files = files
    }

    func contents(of path: String) -> String? { lock.withLock { files[path] } }
    var writtenPaths: [String] { lock.withLock { writes } }
    var createdDirectories: Set<String> { lock.withLock { directories } }
    func permission(of path: String) -> Int? { lock.withLock { permissions[path] } }

    func fileExists(atPath path: String) -> Bool { lock.withLock { files[path] != nil } }

    func read(atPath path: String) throws -> String {
        try lock.withLock {
            guard let contents = files[path] else {
                throw CocoaError(.fileNoSuchFile)
            }
            return contents
        }
    }

    func write(_ text: String, atPath path: String, permissions: Int) throws {
        lock.withLock {
            files[path] = text
            self.permissions[path] = permissions
            writes.append(path)
        }
    }

    func createDirectory(atPath path: String, permissions: Int) throws {
        lock.withLock {
            directories.insert(path)
            self.permissions[path] = permissions
        }
    }

    func copy(from source: String, to destination: String) throws {
        try lock.withLock {
            guard let contents = files[source] else { throw CocoaError(.fileNoSuchFile) }
            files[destination] = contents
            writes.append(destination)
        }
    }
}

/// Lecteur d'`Include` adossé au même système de fichiers en mémoire.
private struct MemoryIncludeLoader: SSHConfigFileLoader {
    let fileSystem: MemoryFileSystem
    let knownPaths: [String]

    func contents(atPath path: String) -> String? { fileSystem.contents(of: path) }

    func expand(glob pattern: String) -> [String] {
        guard pattern.contains("*") || pattern.contains("?") else {
            return fileSystem.fileExists(atPath: pattern) ? [pattern] : []
        }
        let parts = Array(pattern)
        return knownPaths
            .filter { fileSystem.fileExists(atPath: $0) }
            .filter { SSHPattern.glob(pattern: parts, candidate: Array($0)) }
            .sorted()
    }
}

@Suite("SSHConfigRenderer")
struct SSHConfigRendererTests {
    private let epoch = Date(timeIntervalSince1970: 1_770_000_000)

    @Test("Rendu d'un hôte complet")
    func rendersCompleteHost() throws {
        let text = try SSHConfigRenderer.render([
            ManagedHost(
                alias: "prod-web",
                hostName: "10.0.0.1",
                user: "deploy",
                port: 2222,
                identityFiles: ["~/.ssh/deploy_ed25519"],
                proxyJump: "bastion"
            ),
        ], generatedAt: epoch)

        #expect(text.contains("Host prod-web"))
        #expect(text.contains("    HostName 10.0.0.1"))
        #expect(text.contains("    User deploy"))
        #expect(text.contains("    Port 2222"))
        #expect(text.contains("    IdentityFile ~/.ssh/deploy_ed25519"))
        #expect(text.contains("    ProxyJump bastion"))
    }

    @Test("Les champs vides ne produisent pas de ligne")
    func skipsEmptyFields() throws {
        let text = try SSHConfigRenderer.render([ManagedHost(alias: "web")], generatedAt: epoch)
        #expect(!text.contains("HostName"))
        #expect(!text.contains("User"))
        #expect(!text.contains("Port"))
    }

    @Test("Le fichier se termine par un Host * qui rétablit le contexte global")
    func endsWithGlobalContextGuard() throws {
        // Sans ce bloc, les réglages globaux écrits sous l'Include dans ~/.ssh/config seraient
        // rattachés au dernier Host du fichier généré. Vérifié plus bas de bout en bout.
        let text = try SSHConfigRenderer.render([ManagedHost(alias: "web")], generatedAt: epoch)
        let hostLines = text.split(separator: "\n").filter { $0.hasPrefix("Host ") }
        #expect(hostLines.last == "Host *")
    }

    @Test("Le garde-fou de contexte global fonctionne réellement")
    func globalContextGuardWorks() throws {
        // Test de bout en bout du piège : on simule le ~/.ssh/config de l'utilisateur, avec
        // l'Include en tête suivi de ses réglages globaux.
        let managed = try SSHConfigRenderer.render([
            ManagedHost(alias: "geree", hostName: "10.0.0.1"),
        ], generatedAt: epoch)

        let loader = MemoryIncludeLoader(
            fileSystem: MemoryFileSystem(files: ["/ssh/config.d/termix.conf": managed]),
            knownPaths: ["/ssh/config.d/termix.conf"]
        )
        let config = SSHConfigParser.parse(
            text: """
            Include /ssh/config.d/termix.conf
            ServerAliveInterval 60
            Host perso
              HostName 192.168.1.1
            """,
            path: "/ssh/config",
            loader: loader,
            includeBase: "/ssh"
        )

        // Le réglage global de l'utilisateur doit rester global, pas devenir une option de
        // l'hôte géré par Termix.
        #expect(config.resolve(alias: "perso", localUser: "arthur")
            .first("serveraliveinterval") == "60")
        #expect(config.resolve(alias: "n-importe-quoi", localUser: "arthur")
            .first("serveraliveinterval") == "60")
        #expect(config.resolve(alias: "geree", localUser: "arthur").hostName == "10.0.0.1")
    }

    @Test("Une valeur à espaces est mise entre guillemets")
    func quotesValuesWithSpaces() throws {
        let text = try SSHConfigRenderer.render([
            ManagedHost(alias: "web", identityFiles: ["~/.ssh/ma clé"]),
        ], generatedAt: epoch)
        #expect(text.contains(#"IdentityFile "~/.ssh/ma clé""#))
    }

    @Test("Un saut de ligne dans une valeur est refusé")
    func rejectsNewlineInValue() {
        // Le scénario à empêcher : un champ de l'éditeur d'hôte qui injecte des directives.
        #expect(throws: SSHConfigRenderError.invalidValue(
            keyword: "HostName", value: "10.0.0.1\n    ProxyCommand rm -rf /"
        )) {
            try SSHConfigRenderer.render([
                ManagedHost(alias: "web", hostName: "10.0.0.1\n    ProxyCommand rm -rf /"),
            ])
        }
    }

    @Test("Alias interdits", arguments: [" ", "\t", "\n", "\"", "#", "*", "?", "!", ",", "="])
    func rejectsInvalidAlias(character: String) {
        #expect(throws: SSHConfigRenderError.self) {
            try SSHConfigRenderer.render([ManagedHost(alias: "web\(character)01")])
        }
    }

    @Test("Alias vide refusé")
    func rejectsEmptyAlias() {
        #expect(throws: SSHConfigRenderError.emptyAlias) {
            try SSHConfigRenderer.render([ManagedHost(alias: "")])
        }
    }

    @Test("Alias en double refusé, casse comprise")
    func rejectsDuplicateAlias() {
        #expect(throws: SSHConfigRenderError.duplicateAlias("WEB")) {
            try SSHConfigRenderer.render([ManagedHost(alias: "web"), ManagedHost(alias: "WEB")])
        }
    }

    @Test("Include, Host et Match sont refusés comme options libres", arguments: ["Include", "host", "MATCH"])
    func rejectsReservedKeywords(keyword: String) {
        #expect(throws: SSHConfigRenderError.reservedKeyword(keyword)) {
            try SSHConfigRenderer.render([
                ManagedHost(alias: "web", extraOptions: [
                    ManagedOption(keyword: keyword, arguments: ["/etc/passwd"]),
                ]),
            ])
        }
    }

    @Test("Aller-retour : ce qui est écrit se relit à l'identique")
    func roundTrip() throws {
        let hosts = [
            ManagedHost(
                alias: "bastion", hostName: "bastion.example.net", user: "arthur", port: 2222
            ),
            ManagedHost(
                alias: "prod-web",
                hostName: "10.0.0.1",
                user: "deploy",
                identityFiles: ["~/.ssh/a", "~/.ssh/b"],
                proxyJump: "bastion",
                extraOptions: [ManagedOption(keyword: "StrictHostKeyChecking", arguments: ["yes"])]
            ),
        ]

        let text = try SSHConfigRenderer.render(hosts, generatedAt: epoch)
        let config = SSHConfigParser.parse(text: text, path: "/ssh/config.d/termix.conf")
        #expect(config.diagnostics.isEmpty)
        #expect(SSHConfigRenderer.hosts(from: config) == hosts)
    }
}

@Suite("SSHConfigWriter")
struct SSHConfigWriterTests {
    private let epoch = Date(timeIntervalSince1970: 1_770_000_000)

    private func writer(_ fileSystem: MemoryFileSystem) -> SSHConfigWriter {
        SSHConfigWriter(fileSystem: fileSystem, sshDirectory: "/ssh")
    }

    private func loader(_ fileSystem: MemoryFileSystem) -> MemoryIncludeLoader {
        MemoryIncludeLoader(
            fileSystem: fileSystem,
            knownPaths: ["/ssh/config.d/termix.conf", "/ssh/config.d/autre.conf"]
        )
    }

    @Test("N'écrit que termix.conf")
    func writesOnlyManagedFile() async throws {
        let fileSystem = MemoryFileSystem(files: ["/ssh/config": "Host perso\n  Port 22\n"])
        try await writer(fileSystem).write(hosts: [ManagedHost(alias: "web")], generatedAt: epoch)

        #expect(fileSystem.writtenPaths == ["/ssh/config.d/termix.conf"])
        #expect(fileSystem.contents(of: "/ssh/config") == "Host perso\n  Port 22\n")
    }

    @Test("Permissions restreintes sur le dossier et le fichier")
    func setsRestrictivePermissions() async throws {
        let fileSystem = MemoryFileSystem()
        try await writer(fileSystem).write(hosts: [ManagedHost(alias: "web")], generatedAt: epoch)
        #expect(fileSystem.permission(of: "/ssh/config.d") == 0o700)
        #expect(fileSystem.permission(of: "/ssh/config.d/termix.conf") == 0o600)
    }

    @Test("La ligne Include est ajoutée en tête, le contenu d'origine intact en dessous")
    func prependsIncludeLine() async throws {
        let original = "# ma config\nHost perso\n  HostName 192.168.1.1\n"
        let fileSystem = MemoryFileSystem(files: ["/ssh/config": original])
        let subject = writer(fileSystem)

        try await subject.write(hosts: [ManagedHost(alias: "web")], generatedAt: epoch)
        let status = try await subject.ensureIncludeLine(loader: loader(fileSystem), at: epoch)

        guard case let .added(backupPath) = status else {
            Issue.record("la ligne Include aurait dû être ajoutée, obtenu \(status)")
            return
        }

        let updated = try #require(fileSystem.contents(of: "/ssh/config"))
        #expect(updated.hasSuffix(original), "le contenu d'origine doit être recopié tel quel")
        #expect(updated.contains("Include /ssh/config.d/termix.conf"))
        // La sauvegarde contient exactement le fichier d'avant.
        #expect(fileSystem.contents(of: backupPath) == original)
        #expect(backupPath.hasPrefix("/ssh/config.termix-backup-"))
    }

    @Test("La sauvegarde est écrite avant la modification")
    func backupHappensBeforeWrite() async throws {
        let fileSystem = MemoryFileSystem(files: ["/ssh/config": "Host perso\n"])
        let subject = writer(fileSystem)
        try await subject.write(hosts: [ManagedHost(alias: "web")], generatedAt: epoch)
        _ = try await subject.ensureIncludeLine(loader: loader(fileSystem), at: epoch)

        let paths = fileSystem.writtenPaths
        let backupIndex = try #require(paths.firstIndex { $0.contains("termix-backup") })
        let configIndex = try #require(paths.lastIndex(of: "/ssh/config"))
        #expect(backupIndex < configIndex)
    }

    @Test("Une seule ligne Include, même appelé deux fois")
    func doesNotDuplicateIncludeLine() async throws {
        let fileSystem = MemoryFileSystem(files: ["/ssh/config": "Host perso\n"])
        let subject = writer(fileSystem)
        try await subject.write(hosts: [ManagedHost(alias: "web")], generatedAt: epoch)

        _ = try await subject.ensureIncludeLine(loader: loader(fileSystem), at: epoch)
        let second = try await subject.ensureIncludeLine(loader: loader(fileSystem), at: epoch)

        guard case .alreadyCovered = second else {
            Issue.record("le second appel aurait dû détecter l'Include existant, obtenu \(second)")
            return
        }
        let updated = try #require(fileSystem.contents(of: "/ssh/config"))
        #expect(updated.components(separatedBy: "Include /ssh/config.d/termix.conf").count - 1 == 1)
    }

    @Test("Un Include à joker déjà présent suffit")
    func detectsExistingGlobInclude() async throws {
        let fileSystem = MemoryFileSystem(files: ["/ssh/config": "Include config.d/*.conf\nHost perso\n"])
        let subject = writer(fileSystem)
        try await subject.write(hosts: [ManagedHost(alias: "web")], generatedAt: epoch)

        let status = try await subject.ensureIncludeLine(loader: loader(fileSystem), at: epoch)
        guard case let .alreadyCovered(origin) = status else {
            Issue.record("l'Include à joker existant aurait dû être reconnu, obtenu \(status)")
            return
        }
        #expect(origin.line == 1)
        #expect(fileSystem.contents(of: "/ssh/config") == "Include config.d/*.conf\nHost perso\n")
    }

    @Test("Un ~/.ssh/config absent est créé avec la seule ligne Include")
    func createsMissingMainConfig() async throws {
        let fileSystem = MemoryFileSystem()
        let subject = writer(fileSystem)
        try await subject.write(hosts: [ManagedHost(alias: "web")], generatedAt: epoch)

        let status = try await subject.ensureIncludeLine(loader: loader(fileSystem), at: epoch)
        #expect(status == .mainConfigCreated)
        let created = try #require(fileSystem.contents(of: "/ssh/config"))
        #expect(created.contains("Include /ssh/config.d/termix.conf"))
        #expect(fileSystem.permission(of: "/ssh/config") == 0o600)
    }

    @Test("Un rendu invalide n'écrit rien du tout")
    func invalidRenderWritesNothing() async throws {
        let fileSystem = MemoryFileSystem(files: ["/ssh/config": "Host perso\n"])
        await #expect(throws: SSHConfigWriterError.self) {
            try await writer(fileSystem).write(hosts: [ManagedHost(alias: "web perso")])
        }
        #expect(fileSystem.writtenPaths.isEmpty)
    }

    @Test("Relecture des hôtes gérés")
    func readsBackManagedHosts() async throws {
        let fileSystem = MemoryFileSystem()
        let subject = writer(fileSystem)
        let hosts = [
            ManagedHost(alias: "bastion", hostName: "b.example.net", user: "arthur", port: 2222),
            ManagedHost(alias: "web", hostName: "10.0.0.1", proxyJump: "bastion"),
        ]
        try await subject.write(hosts: hosts, generatedAt: epoch)
        #expect(try await subject.readManagedHosts() == hosts)
    }

    @Test("Aucun fichier géré : liste vide, pas d'erreur")
    func readsEmptyWhenMissing() async throws {
        #expect(try await writer(MemoryFileSystem()).readManagedHosts().isEmpty)
    }
}
