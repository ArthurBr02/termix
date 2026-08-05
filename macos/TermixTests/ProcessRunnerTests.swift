import Foundation
import Testing
@testable import Termix

@Suite("Exécution de processus")
struct ProcessRunnerTests {

    @Test("Code de sortie et sortie standard")
    func capturesOutputAndStatus() async throws {
        let output = try await ProcessRunner.run(
            executable: "/bin/sh", arguments: ["-c", "printf 'bonjour'; exit 3"]
        )
        #expect(output.status == 3)
        #expect(output.outputText == "bonjour")
        #expect(!output.isSuccess)
    }

    @Test("Les deux sorties restent séparées")
    func separatesStreams() async throws {
        let output = try await ProcessRunner.run(
            executable: "/bin/sh", arguments: ["-c", "printf 'sortie'; printf 'erreur' >&2"]
        )
        #expect(output.outputText == "sortie")
        #expect(output.errorText == "erreur")
    }

    @Test("L'entrée standard est alimentée")
    func feedsStandardInput() async throws {
        let output = try await ProcessRunner.run(
            executable: "/bin/cat", arguments: [], input: Data("contenu\n".utf8)
        )
        #expect(output.outputText == "contenu\n")
    }

    @Test("Sans entrée fournie, un lecteur ne reste pas bloqué")
    func closedStandardInputDoesNotHang() async throws {
        // Branché sur /dev/null : `cat` voit une fin de fichier immédiate. Sans ça, il hériterait
        // de l'entrée de l'app et attendrait indéfiniment.
        let output = try await ProcessRunner.run(executable: "/bin/cat", arguments: [])
        #expect(output.isSuccess)
        #expect(output.standardOutput.isEmpty)
    }

    @Test("Une grosse sortie ne bloque pas l'exécution")
    func largeOutputDoesNotDeadlock() async throws {
        // La régression que cherche ce test : avec des `Pipe` non lus pendant qu'on attend la mort
        // du processus, le tampon du noyau se remplit (64 Kio), le fils se suspend, et la commande
        // ne se termine jamais. D'où les fichiers de travail à la place des pipes.
        let output = try await ProcessRunner.run(
            executable: "/bin/sh",
            arguments: ["-c", "yes 0123456789 | head -100000"],
            timeout: .seconds(20)
        )
        #expect(output.isSuccess)
        #expect(output.standardOutput.count == 100_000 * 11)
    }

    @Test("Une commande qui traîne est coupée")
    func timesOut() async throws {
        let started = ContinuousClock.now
        await #expect(throws: ProcessRunner.RunError.timedOut) {
            try await ProcessRunner.run(
                executable: "/bin/sleep", arguments: ["30"], timeout: .milliseconds(300)
            )
        }
        #expect(started.duration(to: .now) < .seconds(5))
    }

    @Test("Un exécutable absent est signalé, pas fatal")
    func reportsLaunchFailure() async {
        await #expect(throws: ProcessRunner.RunError.self) {
            try await ProcessRunner.run(
                executable: "/usr/bin/termix-nexiste-pas", arguments: []
            )
        }
    }

    @Test("Les arguments ne passent par aucun shell")
    func argumentsAreNotInterpreted() async throws {
        // `Process` exécute directement : un point-virgule ou une substitution reste du texte.
        let output = try await ProcessRunner.run(
            executable: "/bin/echo", arguments: ["a; touch /tmp/termix-pwned", "$(id)"]
        )
        #expect(output.outputText == "a; touch /tmp/termix-pwned $(id)\n")
        #expect(!FileManager.default.fileExists(atPath: "/tmp/termix-pwned"))
    }
}
