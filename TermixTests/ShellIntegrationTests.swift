import Foundation
import Testing
@testable import Termix

@Suite("Intégration shell")
struct ShellIntegrationTests {

    /// Fait évaluer une citation par un vrai shell et renvoie ce qu'il en a compris.
    ///
    /// Compter les apostrophes ne prouve rien — `'\''` en consomme une hors citation, donc le
    /// total peut légitimement être impair. La seule preuve qui vaille est que `/bin/sh` restitue
    /// exactement la chaîne d'origine, sans rien exécuter au passage.
    private func shellInterpretation(of quoted: String) throws -> String {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/bin/sh")
        process.arguments = ["-c", "printf '%s' \(quoted)"]
        let pipe = Pipe()
        process.standardOutput = pipe
        process.standardError = Pipe()
        try process.run()
        let data = pipe.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        return String(decoding: data, as: UTF8.self)
    }

    // MARK: - Citation

    @Test("Une valeur ordinaire est simplement encadrée")
    func quotesPlainValue() {
        #expect(ShellIntegration.singleQuoted("/var/www") == "'/var/www'")
    }

    @Test("Espaces et caractères spéciaux du shell sont neutralisés",
          arguments: ["/tmp/mon dossier", "/tmp/a;rm -rf /", "/tmp/$(id)", "/tmp/`id`",
                      "/tmp/a&b", "/tmp/a|b", "/tmp/a>b", "/tmp/*"])
    func neutralisesShellMetacharacters(path: String) {
        let quoted = ShellIntegration.singleQuoted(path)
        // Entre apostrophes simples, le shell POSIX n'interprète strictement rien.
        #expect(quoted == "'\(path)'")
        #expect(quoted.hasPrefix("'"))
        #expect(quoted.hasSuffix("'"))
    }

    @Test("Une apostrophe dans le chemin ne casse pas la citation")
    func handlesEmbeddedSingleQuote() {
        // Le seul caractère dangereux : il faut fermer, échapper, rouvrir. Sans ça,
        // « /tmp/l'été;rm -rf / » sortirait de la citation et exécuterait la suite.
        #expect(ShellIntegration.singleQuoted("/tmp/l'été") == "'/tmp/l'\\''été'")
    }

    @Test("Un vrai shell restitue le chemin à l'identique", arguments: [
        "/var/www",
        "/tmp/mon dossier",
        "/tmp/l'été",
        "/tmp/a;rm -rf /",
        "/tmp/$(id)",
        "/tmp/`id`",
        "/tmp/x'; rm -rf / #",
        "/tmp/'''",
        "/tmp/a\"b",
        "/tmp/*",
        "/tmp/${HOME}",
        "",
    ])
    func shellRestoresPathExactly(path: String) throws {
        // Le test qui compte : ce que `/bin/sh` comprend doit être exactement ce qu'on lui a donné.
        // Si une évasion réussissait, la sortie différerait — ou la commande injectée s'exécuterait.
        let interpreted = try shellInterpretation(of: ShellIntegration.singleQuoted(path))
        #expect(interpreted == path, "le shell a compris « \(interpreted) » au lieu de « \(path) »")
    }

    @Test("Une injection ne laisse aucune trace d'exécution")
    func injectionDoesNotExecute() throws {
        let marker = FileManager.default.temporaryDirectory
            .appending(path: "termix-injection-\(UUID().uuidString)")
        defer { try? FileManager.default.removeItem(at: marker) }

        // Un chemin qui, mal cité, créerait le fichier témoin.
        let attack = "/tmp/x'; touch \(marker.path) #"
        _ = try shellInterpretation(of: ShellIntegration.singleQuoted(attack))
        #expect(!FileManager.default.fileExists(atPath: marker.path),
                "la commande injectée a été exécutée")
    }

    // MARK: - Commande de reprise

    @Test("La commande de reprise se place puis rend la main au shell")
    func resumeCommand() {
        let command = ShellIntegration.resumeCommand(in: "/var/www")
        #expect(command.hasPrefix("cd -- '/var/www'"))
        #expect(command.contains("exec"))
        // Sans repli, un hôte sans SHELL défini se retrouverait sans shell du tout.
        #expect(command.contains("${SHELL:-/bin/sh}"))
    }

    @Test("Le répertoire de reprise est cité dans la commande distante")
    func resumeCommandQuotesDirectory() {
        let command = ShellIntegration.resumeCommand(in: "/tmp/a;rm -rf /")
        #expect(command.hasPrefix("cd -- '/tmp/a;rm -rf /'"))
    }

    @Test("Le répertoire de reprise arrive en dernier argument de ssh")
    func resumeCommandIsLastArgument() throws {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1", user: "deploy")
        let arguments = try SSHCommandBuilder.arguments(
            for: host, initialDirectory: "/var/www"
        ) { _ in nil }

        #expect(arguments.last == ShellIntegration.resumeCommand(in: "/var/www"))
        // La destination reste juste après le `--`, la commande distante après elle.
        let dash = try #require(arguments.firstIndex(of: "--"))
        #expect(arguments[dash + 1] == "deploy@10.0.0.1")
    }

    @Test("Sans répertoire, aucune commande distante n'est ajoutée")
    func noResumeCommandWithoutDirectory() throws {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1")
        let arguments = try SSHCommandBuilder.arguments(for: host) { _ in nil }
        #expect(arguments.last == "10.0.0.1")
    }

    @Test("Un répertoire à caractère de contrôle est refusé")
    func rejectsControlCharactersInDirectory() {
        let host = TermixHost(name: "Web", hostName: "10.0.0.1")
        #expect(throws: SSHCommandBuilder.BuildError.self) {
            try SSHCommandBuilder.arguments(
                for: host, initialDirectory: "/tmp\nrm -rf /"
            ) { _ in nil }
        }
    }

    // MARK: - Écriture atomique

    /// Joue la commande d'écriture dans un vrai shell, contenu passé par l'entrée standard.
    @discardableResult
    private func write(_ content: String, to path: String) throws -> Int32 {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/bin/sh")
        process.arguments = ["-c", ShellIntegration.atomicWriteCommand(to: path)]
        let input = Pipe()
        process.standardInput = input
        process.standardOutput = Pipe()
        process.standardError = Pipe()
        try process.run()
        try input.fileHandleForWriting.write(contentsOf: Data(content.utf8))
        try input.fileHandleForWriting.close()
        process.waitUntilExit()
        return process.terminationStatus
    }

    private func makeDirectory() throws -> URL {
        let directory = FileManager.default.temporaryDirectory
            .appending(path: "termix-write-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        return directory
    }

    @Test("Un fichier neuf est créé, fermé aux autres")
    func writesNewFile() throws {
        let directory = try makeDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let file = directory.appending(path: "notes.txt").path

        #expect(try write("bonjour\n", to: file) == 0)
        #expect(try String(contentsOfFile: file, encoding: .utf8) == "bonjour\n")

        let attributes = try FileManager.default.attributesOfItem(atPath: file)
        let mode = (attributes[.posixPermissions] as? NSNumber)?.uint16Value ?? 0
        #expect(mode & 0o077 == 0)
    }

    @Test("Les droits d'un fichier existant sont préservés")
    func preservesExistingPermissions() throws {
        // Le cas qui motive tout ça : un `/etc/cron.d/…` réécrit en 0600 serait silencieusement
        // ignoré par cron, sans un message nulle part.
        let directory = try makeDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let file = directory.appending(path: "certbot").path

        #expect(FileManager.default.createFile(
            atPath: file, contents: Data("avant\n".utf8), attributes: [.posixPermissions: 0o644]
        ))
        #expect(try write("après\n", to: file) == 0)

        #expect(try String(contentsOfFile: file, encoding: .utf8) == "après\n")
        let mode = try FileManager.default.attributesOfItem(atPath: file)[.posixPermissions] as? NSNumber
        #expect(mode?.uint16Value == 0o644)
    }

    @Test("Aucun temporaire ne reste derrière")
    func leavesNoTemporaryFile() throws {
        let directory = try makeDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let file = directory.appending(path: "crontab").path

        try write("* * * * * true\n", to: file)
        let contents = try FileManager.default.contentsOfDirectory(atPath: directory.path)
        #expect(contents == ["crontab"])
    }

    @Test("Un chemin biscornu passe sans être interprété",
          arguments: ["mon fichier", "l'été", "a;rm -rf .", "$(id)", "a b'c\"d"])
    func handlesAwkwardPaths(name: String) throws {
        let directory = try makeDirectory()
        defer { try? FileManager.default.removeItem(at: directory) }
        let file = directory.appending(path: name).path

        #expect(try write("contenu\n", to: file) == 0)
        #expect(try String(contentsOfFile: file, encoding: .utf8) == "contenu\n")
    }

    @Test("Un échec laisse la cible intacte plutôt que tronquée")
    func failureLeavesTargetUntouched() throws {
        // C'est la raison d'être du temporaire : un `cat > fichier` tronque dès l'ouverture, et
        // une coupure au milieu du transfert laisserait une crontab amputée que le démon lira
        // dans la minute.
        let directory = try makeDirectory()
        defer {
            try? FileManager.default.setAttributes(
                [.posixPermissions: 0o755], ofItemAtPath: directory.path
            )
            try? FileManager.default.removeItem(at: directory)
        }
        let file = directory.appending(path: "crontab").path
        #expect(FileManager.default.createFile(atPath: file, contents: Data("avant\n".utf8)))

        // Dossier en lecture seule : le temporaire ne peut pas être créé.
        try FileManager.default.setAttributes(
            [.posixPermissions: 0o500], ofItemAtPath: directory.path
        )
        #expect(try write("après\n", to: file) != 0)
        #expect(try String(contentsOfFile: file, encoding: .utf8) == "avant\n")
    }

    // MARK: - Snippet

    @Test("Le snippet est encadré par ses marqueurs")
    func snippetIsDelimited() {
        #expect(ShellIntegration.snippet.hasPrefix(ShellIntegration.beginMarker))
        #expect(ShellIntegration.snippet.hasSuffix(ShellIntegration.endMarker))
    }

    @Test("Le snippet couvre zsh et bash")
    func snippetCoversBothShells() {
        #expect(ShellIntegration.snippet.contains("ZSH_VERSION"))
        #expect(ShellIntegration.snippet.contains("BASH_VERSION"))
        #expect(ShellIntegration.snippet.contains("add-zsh-hook"))
        #expect(ShellIntegration.snippet.contains("PROMPT_COMMAND"))
    }

    @Test("Le snippet émet bien un OSC 7 et pourcent-encode le chemin")
    func snippetEmitsOSC7() {
        #expect(ShellIntegration.snippet.contains("]7;file://"))
        // Sans encodage, un répertoire à espace ou à accent produirait une URL que notre propre
        // OSC7Parser rejetterait — à raison.
        #expect(ShellIntegration.snippet.contains("%%%02X"))
    }

    @Test("Le snippet ne s'exécute pas hors terminal")
    func snippetIsGuarded() {
        // Sans ce garde-fou, un `ssh hôte commande` non interactif verrait la séquence polluer
        // sa sortie standard.
        #expect(ShellIntegration.snippet.contains("[ -t 1 ] || return"))
    }

    @Test("La commande d'installation sauvegarde avant d'écrire")
    func installCommandBacksUp() {
        let command = ShellIntegration.installCommand(files: ["~/.zshrc"])
        #expect(command.contains("cp \"$f\" \"$f.termix-backup\""))
    }

    @Test("Réinstaller remplace le bloc au lieu de l'empiler")
    func installCommandIsIdempotent() {
        let command = ShellIntegration.installCommand(files: ["~/.zshrc"])
        // Le `sed` supprime l'ancien bloc entre marqueurs avant que le nouveau soit ajouté.
        #expect(command.contains("sed -i.bak"))
        #expect(command.contains("termix osc7"))
    }

    @Test("La commande d'installation ignore un fichier absent")
    func installCommandSkipsMissingFiles() {
        #expect(ShellIntegration.installCommand().contains("[ -e \"$f\" ] || continue"))
    }
}
