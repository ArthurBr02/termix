import Foundation

/// Reconstitue la ligne en cours de frappe à partir des octets envoyés au terminal.
///
/// Termix ne relit pas l'écran : il n'a que ce que l'utilisateur tape. L'approximation est assumée
/// et bornée — dès qu'une séquence d'échappement passe (flèches, rappel d'historique, édition en
/// milieu de ligne), le tampon est vidé, faute de pouvoir suivre ce que le shell affiche. Une
/// commande rappelée de l'historique échappe donc au contrôle : mieux vaut ne rien dire que
/// prétendre lire une ligne qu'on ne connaît pas.
struct TypedLine: Equatable {
    private var bytes: [UInt8] = []
    /// Vrai tant qu'on traverse une séquence d'échappement, dont les octets ne sont pas du texte.
    private var isSkippingEscape = false

    init() {}

    var text: String { String(decoding: bytes, as: UTF8.self) }

    var isEmpty: Bool { bytes.isEmpty }

    /// Absorbe des octets tapés et renvoie les lignes que l'utilisateur vient de valider.
    ///
    /// Plusieurs lignes d'un coup n'est pas un cas théorique : un collage de bloc arrive en une
    /// seule fournée, retours compris.
    mutating func consume(_ input: some Sequence<UInt8>) -> [String] {
        var completed: [String] = []

        for byte in input {
            if isSkippingEscape {
                // Fin d'une séquence CSI ou SS3 ; `[` et `O` l'introduisent, ils ne la terminent pas.
                if (0x40...0x7e).contains(byte), byte != 0x5b, byte != 0x4f {
                    isSkippingEscape = false
                }
                continue
            }

            switch byte {
            case 0x0d, 0x0a:
                completed.append(text)
                bytes.removeAll()
            case 0x7f, 0x08:
                removeLastCharacter()
            case 0x1b:
                isSkippingEscape = true
                bytes.removeAll()
            case 0x15, 0x03, 0x04:
                bytes.removeAll()
            case 0x00...0x1f:
                break
            default:
                bytes.append(byte)
            }
        }
        return completed
    }

    mutating func reset() {
        bytes.removeAll()
        isSkippingEscape = false
    }

    /// Une frappe efface un caractère, pas un octet : sans ça, une lettre accentuée laisserait
    /// derrière elle un octet de tête qui rendrait le tampon indécodable.
    private mutating func removeLastCharacter() {
        while let last = bytes.last, last & 0b1100_0000 == 0b1000_0000 {
            bytes.removeLast()
        }
        _ = bytes.popLast()
    }
}
