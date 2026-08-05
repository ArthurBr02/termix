import Foundation
import Testing
@testable import Termix

@Suite("Socket de contrôle")
struct ControlSocketTests {

    // MARK: - Choix de l'emplacement

    @Test("Le dossier personnel est préféré")
    func homeIsPreferred() throws {
        let candidate = try ControlSocket.candidate(home: "/Users/arthur", uid: 501)
        #expect(candidate.directory == "/Users/arthur/.termix/cm")
        #expect(candidate.socketPath == "/Users/arthur/.termix/cm/%C")
    }

    @Test("Un chemin personnel trop long bascule sur /tmp")
    func longHomeFallsBackToTmp() throws {
        // Un nom d'utilisateur à rallonge suffit à faire dépasser `sun_path` : c'est exactement le
        // cas qu'on ne veut pas découvrir à l'exécution, avec un `ssh` refusant de créer le socket.
        let home = "/Users/jean-baptiste.de-la-tour-du-pin-tres-tres-long"
        let candidate = try ControlSocket.candidate(home: home, uid: 501)
        #expect(candidate.directory == "/tmp/.termix-501/cm")
    }

    @Test("Tout emplacement retenu tient dans sun_path")
    func chosenCandidateFits() throws {
        for home in ["/Users/a", "/Users/arthur", String(repeating: "/x", count: 60)] {
            let candidate = try ControlSocket.candidate(home: home, uid: 501)
            #expect(candidate.fits)
            #expect(candidate.expandedLength <= ControlSocket.maximumPathLength)
        }
    }

    @Test("La longueur compte %C développé, pas les deux caractères du jeton")
    func expandedLengthAccountsForToken() {
        let candidate = ControlSocket.Candidate(root: "/tmp", components: ["a"])
        #expect(candidate.expandedLength == "/tmp/a".utf8.count + 1 + ControlSocket.tokenLength)
    }

    @Test("Le repli /tmp isole par uid")
    func tmpFallbackIsPerUser() {
        let candidates = ControlSocket.candidates(home: "/Users/arthur", uid: 42)
        #expect(candidates.last?.directory == "/tmp/.termix-42/cm")
    }

    // MARK: - Mise en place

    @Test("Le dossier est créé en 0700")
    func createsPrivateDirectory() throws {
        let home = try temporaryHome()
        defer { try? FileManager.default.removeItem(atPath: home) }

        let path = try ControlSocket.prepared(home: home, uid: getuid())
        #expect(path == "\(home)/.termix/cm/%C")
        #expect(try mode(of: "\(home)/.termix") == 0o700)
        #expect(try mode(of: "\(home)/.termix/cm") == 0o700)
    }

    @Test("Rejouable sans dommage")
    func isIdempotent() throws {
        let home = try temporaryHome()
        defer { try? FileManager.default.removeItem(atPath: home) }

        let first = try ControlSocket.prepared(home: home, uid: getuid())
        let second = try ControlSocket.prepared(home: home, uid: getuid())
        #expect(first == second)
    }

    @Test("Un dossier devenu lisible par les autres est refermé")
    func tightensLoosePermissions() throws {
        // Le cas qui compte : quiconque atteint ce socket ouvre une session sur l'hôte sans
        // authentification. Un dossier ouvert entre deux lancements doit être refermé, pas subi.
        let home = try temporaryHome()
        defer { try? FileManager.default.removeItem(atPath: home) }

        _ = try ControlSocket.prepared(home: home, uid: getuid())
        try FileManager.default.setAttributes(
            [.posixPermissions: 0o755], ofItemAtPath: "\(home)/.termix/cm"
        )

        _ = try ControlSocket.prepared(home: home, uid: getuid())
        #expect(try mode(of: "\(home)/.termix/cm") == 0o700)
    }

    @Test("Un fichier à la place du dossier est signalé, pas contourné")
    func rejectsFileInPlaceOfDirectory() throws {
        let home = try temporaryHome()
        defer { try? FileManager.default.removeItem(atPath: home) }
        #expect(FileManager.default.createFile(atPath: "\(home)/.termix", contents: nil))

        #expect(throws: ControlSocket.SocketError.notADirectory("\(home)/.termix")) {
            try ControlSocket.prepared(home: home, uid: getuid())
        }
    }

    @Test("Un dossier appartenant à quelqu'un d'autre est refusé")
    func rejectsForeignOwner() throws {
        let home = try temporaryHome()
        defer { try? FileManager.default.removeItem(atPath: home) }
        _ = try ControlSocket.prepared(home: home, uid: getuid())

        // On ne peut pas donner un dossier à un autre utilisateur sans être root ; on inverse donc
        // le test en prétendant être quelqu'un d'autre. Le dossier existant n'est alors plus « à
        // nous », et c'est précisément ce que la vérification doit voir.
        #expect(throws: ControlSocket.SocketError.foreignOwner("\(home)/.termix")) {
            try ControlSocket.prepared(home: home, uid: getuid() + 1)
        }
    }

    // MARK: - Utilitaires

    /// Faux dossier personnel, volontairement **court** : le `TMPDIR` d'un test Xcode fait à lui
    /// seul 80 caractères, de quoi faire basculer le choix sur le repli et ne rien tester du tout.
    private func temporaryHome() throws -> String {
        let path = "/tmp/tx-\(UUID().uuidString.prefix(8))"
        try FileManager.default.createDirectory(atPath: path, withIntermediateDirectories: true)
        return path
    }

    private func mode(of path: String) throws -> UInt16 {
        let attributes = try FileManager.default.attributesOfItem(atPath: path)
        return (attributes[.posixPermissions] as? NSNumber)?.uint16Value ?? 0
    }
}
