import Foundation

/// Répertoire de travail annoncé par une séquence OSC 7.
struct HostDirectory: Equatable, Sendable {
    /// Nom d'hôte annoncé. Vide quand le shell émet `file:///chemin`, ce qui est fréquent et légal.
    var host: String
    /// Chemin absolu, pourcent-décodé.
    var path: String

    init(host: String, path: String) {
        self.host = host
        self.path = path
    }
}

/// Décodeur de la charge utile d'un OSC 7 (`ESC ] 7 ; file://hôte/chemin BEL`).
///
/// SwiftTerm reconnaît nativement l'OSC 7 et expose la charge utile brute via
/// `Terminal.hostCurrentDirectory` / `TerminalViewDelegate.hostCurrentDirectoryUpdate`. Il reste à
/// notre charge de la valider et de la décoder : la lib la transmet telle quelle.
///
/// Ce type est volontairement strict. Le cwd sert de cible aux dépôts de fichiers (J3) ; un chemin
/// approximatif ferait atterrir un fichier au mauvais endroit sur un serveur. En cas de doute, on
/// renvoie `nil` et l'appelant retombe sur la feuille de destination explicite.
enum OSC7Parser {
    static func parse(_ payload: String) -> HostDirectory? {
        parse(Array(payload.utf8))
    }

    static func parse(_ payload: ArraySlice<UInt8>) -> HostDirectory? {
        parse(Array(payload))
    }

    static func parse(_ payload: [UInt8]) -> HostDirectory? {
        var bytes = payload[...]
        stripTerminators(&bytes)
        stripCommandPrefix(&bytes)
        guard let rest = dropSchemePrefix(bytes) else { return nil }

        // L'autorité court jusqu'à la première barre oblique ; celle-ci appartient au chemin.
        guard let slash = rest.firstIndex(of: UInt8(ascii: "/")) else { return nil }
        let hostBytes = rest[rest.startIndex..<slash]
        let pathBytes = rest[slash...]

        guard let host = percentDecode(hostBytes),
              let path = percentDecode(pathBytes, rejecting: [UInt8(ascii: "/")]),
              path.hasPrefix("/"),
              !path.utf8.contains(0)
        else { return nil }

        return HostDirectory(host: host, path: path)
    }

    // MARK: - Découpage

    /// Retire BEL, ST 8 bits, `ESC \` et les blancs de fin, au cas où l'appelant transmette la
    /// séquence complète plutôt que la seule charge utile.
    private static func stripTerminators(_ bytes: inout ArraySlice<UInt8>) {
        while let last = bytes.last {
            switch last {
            case 0x07, 0x9C, 0x1B, 0x0A, 0x0D, 0x20, 0x09:
                bytes = bytes.dropLast()
            case UInt8(ascii: "\\") where bytes.dropLast().last == 0x1B:
                bytes = bytes.dropLast(2)
            default:
                return
            }
        }
    }

    /// Accepte indifféremment `file://…` et `7;file://…`, les deux formes circulant selon qu'on
    /// lise `hostCurrentDirectory` ou un gestionnaire OSC brut.
    private static func stripCommandPrefix(_ bytes: inout ArraySlice<UInt8>) {
        let prefix = Array("7;".utf8)
        guard bytes.count > prefix.count, bytes.prefix(prefix.count).elementsEqual(prefix) else { return }
        bytes = bytes.dropFirst(prefix.count)
    }

    private static func dropSchemePrefix(_ bytes: ArraySlice<UInt8>) -> ArraySlice<UInt8>? {
        let scheme = Array("file://".utf8)
        guard bytes.count > scheme.count else { return nil }
        let candidate = bytes.prefix(scheme.count)
        guard candidate.elementsEqual(scheme, by: { asciiLowercased($0) == $1 }) else { return nil }
        return bytes.dropFirst(scheme.count)
    }

    private static func asciiLowercased(_ byte: UInt8) -> UInt8 {
        (byte >= UInt8(ascii: "A") && byte <= UInt8(ascii: "Z")) ? byte + 32 : byte
    }

    // MARK: - Pourcent-décodage

    /// Décode les échappements `%XX` puis interprète le résultat en UTF-8.
    ///
    /// - Parameter rejecting: octets dont la forme échappée est refusée. On s'en sert pour `/` :
    ///   un `%2F` dans un chemin décrirait un composant contenant une barre oblique, ce qu'aucun
    ///   nom de fichier POSIX ne peut faire. C'est le signe d'un émetteur cassé, et le décoder
    ///   silencieusement produirait un chemin plausible mais faux.
    private static func percentDecode(_ bytes: ArraySlice<UInt8>, rejecting: Set<UInt8> = []) -> String? {
        var out: [UInt8] = []
        out.reserveCapacity(bytes.count)

        var index = bytes.startIndex
        while index < bytes.endIndex {
            let byte = bytes[index]
            guard byte == UInt8(ascii: "%") else {
                out.append(byte)
                index = bytes.index(after: index)
                continue
            }
            // Une séquence tronquée en fin de charge utile (`%A`, `%`) invalide le tout.
            let high = bytes.index(after: index)
            let low = bytes.index(after: high)
            guard low < bytes.endIndex,
                  let hi = hexValue(bytes[high]),
                  let lo = hexValue(bytes[low])
            else { return nil }

            let decoded = hi << 4 | lo
            guard !rejecting.contains(decoded) else { return nil }
            out.append(decoded)
            index = bytes.index(after: low)
        }

        return String(bytes: out, encoding: .utf8)
    }

    private static func hexValue(_ byte: UInt8) -> UInt8? {
        switch byte {
        case UInt8(ascii: "0")...UInt8(ascii: "9"): byte - UInt8(ascii: "0")
        case UInt8(ascii: "a")...UInt8(ascii: "f"): byte - UInt8(ascii: "a") + 10
        case UInt8(ascii: "A")...UInt8(ascii: "F"): byte - UInt8(ascii: "A") + 10
        default: nil
        }
    }
}
