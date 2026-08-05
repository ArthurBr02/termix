import Foundation

/// Recherche approximative d'une saisie dans un libellé.
///
/// Type pur, sans import d'interface : c'est ce qui permet d'éprouver le classement, qui est tout
/// l'intérêt d'une palette — trouver la bonne entrée en trois lettres.
enum FuzzyMatch {
    /// Caractères après lesquels commence un nouveau mot. Une lettre qui en suit un vaut beaucoup
    /// plus qu'une lettre au milieu d'un mot : « db » doit d'abord proposer « docker-build ».
    private static let separators: Set<Character> = [" ", "-", "_", ".", "/", ":", "@"]

    /// Un libellé qui *commence* par la saisie est le cas le plus fréquent, et le plus attendu.
    private static let firstWordStartBonus = 10
    private static let wordStartBonus = 8
    /// Doit rester au-dessus du bonus de début de mot : sinon « web » classerait
    /// « w-e-b-serveur », qui cumule trois débuts de mot, devant « web-01 ».
    private static let consecutiveBonus = 9
    private static let baseScore = 2
    /// Pénalité par caractère sauté, plafonnée pour ne pas condamner les libellés longs.
    private static let gapPenalty = 1
    private static let maximumGapPenalty = 12

    /// Score de correspondance, `nil` quand la saisie n'est pas une sous-suite du libellé.
    ///
    /// Une saisie vide correspond à tout, avec un score nul : la palette montre alors sa liste
    /// dans son ordre naturel.
    static func score(_ query: String, in candidate: String) -> Int? {
        let needle = normalize(query)
        guard !needle.isEmpty else { return 0 }
        let haystack = normalize(candidate)
        guard !haystack.isEmpty else { return nil }

        var score = 0
        var gaps = 0
        var previousIndex: Int?
        var position = haystack.startIndex

        for character in needle {
            guard let found = haystack[position...].firstIndex(of: character) else { return nil }
            let offset = haystack.distance(from: haystack.startIndex, to: found)

            var bonus = 0
            if offset == 0 {
                bonus = firstWordStartBonus
            } else if separators.contains(haystack[haystack.index(before: found)]) {
                bonus = wordStartBonus
            }
            if let previousIndex, offset == previousIndex + 1 {
                bonus = max(bonus, consecutiveBonus)
            } else {
                gaps += offset - (previousIndex.map { $0 + 1 } ?? 0)
            }
            score += baseScore + bonus

            previousIndex = offset
            position = haystack.index(after: found)
        }

        return score - min(gaps * gapPenalty, maximumGapPenalty)
    }

    /// Insensible à la casse **et** aux accents : personne ne tape « déploiement » avec l'accent
    /// quand il cherche vite.
    private static func normalize(_ text: String) -> String {
        text.folding(options: [.diacriticInsensitive, .caseInsensitive], locale: nil)
    }
}
