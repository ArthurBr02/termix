import Foundation
import Testing
@testable import Termix

@Suite("known_hosts")
struct KnownHostsTests {

    @Test("Le port 22 ne change pas le nom cherché")
    func plainNameOnDefaultPort() {
        #expect(KnownHosts.lookupName(host: "web.example.net", port: 22) == "web.example.net")
    }

    @Test("Hors du port 22, OpenSSH range sous [hôte]:port")
    func bracketedNameOnOtherPort() {
        #expect(KnownHosts.lookupName(host: "127.0.0.1", port: 32222) == "[127.0.0.1]:32222")
    }

    @Test("La clé est extraite de la ligne trouvée")
    func extractsKey() {
        let output = """
        # Host github.com found: line 1\u{20}
        github.com ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0
        """
        #expect(KnownHosts.publicKeys(fromLookup: output)
            == ["ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0"])
    }

    @Test("Plusieurs types de clés pour un même hôte ressortent tous")
    func extractsEveryKey() {
        let output = """
        # Host web found: line 1
        web ssh-ed25519 AAAAC3Nza
        # Host web found: line 2
        web ssh-rsa AAAAB3Nza
        """
        #expect(KnownHosts.publicKeys(fromLookup: output).count == 2)
    }

    @Test("Une autorité de certification n'est pas la clé de l'hôte")
    func ignoresCertAuthority() {
        // `@cert-authority` autorise une autorité à signer d'autres clés : la prendre pour la clé
        // de l'hôte reviendrait à faire confiance à tout ce qu'elle a signé.
        let output = """
        # Host web found: line 1
        @cert-authority web ssh-ed25519 AAAAC3Nza
        """
        #expect(KnownHosts.publicKeys(fromLookup: output).isEmpty)
    }

    @Test("Une clé révoquée n'est pas retenue")
    func ignoresRevoked() {
        let output = "@revoked web ssh-ed25519 AAAAC3Nza"
        #expect(KnownHosts.publicKeys(fromLookup: output).isEmpty)
    }

    @Test("Une ligne tronquée est ignorée sans planter")
    func ignoresTruncatedLine() {
        #expect(KnownHosts.publicKeys(fromLookup: "web ssh-ed25519").isEmpty)
        #expect(KnownHosts.publicKeys(fromLookup: "").isEmpty)
    }

    @Test("Un hôte inconnu est refusé, pas contourné")
    func unknownHostIsRefused() async {
        // Le refus est la bonne réponse : accepter une clé inconnue reviendrait à accepter
        // n'importe quel serveur qui se présente à cette adresse.
        await #expect(throws: KnownHosts.LookupError.self) {
            try await KnownHosts.keys(host: "termix-hote-inexistant.invalid", port: 22)
        }
    }
}

@Suite("Entrée SFTP")
struct SFTPEntryTests {

    private func entry(mode: UInt32, name: String = "fichier") -> SFTPService.Entry {
        SFTPService.Entry(name: name, path: "/tmp/\(name)", size: 0, permissions: mode)
    }

    @Test("Le type de fichier se lit dans le mode complet")
    func classifiesFromMode() {
        // Le serveur renvoie le mode entier, type compris : sans masque, un fichier 0755 passerait
        // pour un dossier et le navigateur essaierait d'y descendre.
        #expect(entry(mode: 0o040755).isDirectory)
        #expect(!entry(mode: 0o100755).isDirectory)
        #expect(entry(mode: 0o120777).isSymlink)
        #expect(!entry(mode: 0o040755).isSymlink)
    }

    @Test("Un mode absent ne fait pas passer un fichier pour un dossier")
    func missingModeIsNotADirectory() {
        #expect(!entry(mode: 0).isDirectory)
    }

    @Test("Les fichiers cachés se reconnaissent au point")
    func detectsHiddenFiles() {
        #expect(entry(mode: 0o100644, name: ".zshrc").isHidden)
        #expect(!entry(mode: 0o100644, name: "zshrc").isHidden)
    }
}
