#include "support/FuzzyMatch.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <vector>

namespace termix {
namespace {

/// Caractères après lesquels commence un nouveau mot. Une lettre qui en suit un vaut beaucoup plus
/// qu'une lettre au milieu d'un mot : « db » doit d'abord proposer « docker-build ».
bool isSeparator(char32_t c) {
    switch (c) {
    case U' ':
    case U'-':
    case U'_':
    case U'.':
    case U'/':
    case U':':
    case U'@':
        return true;
    default:
        return false;
    }
}

/// Un libellé qui *commence* par la saisie est le cas le plus fréquent, et le plus attendu.
constexpr int kFirstWordStartBonus = 10;
constexpr int kWordStartBonus = 8;
/// Doit rester au-dessus du bonus de début de mot : sinon « web » classerait « w-e-b-serveur », qui
/// cumule trois débuts de mot, devant « web-01 ».
constexpr int kConsecutiveBonus = 9;
constexpr int kBaseScore = 2;
/// Pénalité par caractère sauté, plafonnée pour ne pas condamner les libellés longs.
constexpr int kGapPenalty = 1;
constexpr int kMaximumGapPenalty = 12;

/// Décode de l'UTF-8 en points de code. Une séquence invalide livre ses octets tels quels plutôt
/// que d'échouer : un libellé mal formé doit rester cherchable, pas disparaître de la palette.
std::vector<char32_t> decodeUtf8(const std::string& text) {
    std::vector<char32_t> out;
    out.reserve(text.size());

    std::size_t index = 0;
    while (index < text.size()) {
        const auto lead = static_cast<std::uint8_t>(text[index]);
        std::size_t length = 1;
        char32_t code = lead;

        if ((lead & 0x80) == 0x00) {
            length = 1;
            code = lead;
        } else if ((lead & 0xE0) == 0xC0 && index + 1 < text.size()) {
            length = 2;
            code = lead & 0x1Fu;
        } else if ((lead & 0xF0) == 0xE0 && index + 2 < text.size()) {
            length = 3;
            code = lead & 0x0Fu;
        } else if ((lead & 0xF8) == 0xF0 && index + 3 < text.size()) {
            length = 4;
            code = lead & 0x07u;
        } else {
            out.push_back(lead);
            index += 1;
            continue;
        }

        bool valid = true;
        for (std::size_t i = 1; i < length; ++i) {
            const auto continuation = static_cast<std::uint8_t>(text[index + i]);
            if ((continuation & 0xC0) != 0x80) {
                valid = false;
                break;
            }
            code = (code << 6) | (continuation & 0x3Fu);
        }

        if (!valid) {
            out.push_back(lead);
            index += 1;
            continue;
        }

        out.push_back(code);
        index += length;
    }
    return out;
}

/// Replie un point de code sur sa forme de base, casse et accent confondus.
///
/// Couvre l'ASCII, le Latin-1 Supplement et le Latin Extended-A — l'essentiel des alphabets
/// d'Europe de l'Ouest, ceux dans lesquels les noms d'hôtes et de snippets sont écrits en
/// pratique. Un point de code hors de ces blocs traverse inchangé : contrairement à
/// `String.folding` côté Swift, il n'y a pas ici de table Unicode complète — limite assumée.
char32_t fold(char32_t c) {
    if (c >= U'A' && c <= U'Z') return c - U'A' + U'a';
    if (c >= U'a' && c <= U'z') return c;

    switch (c) {
    // Latin-1 Supplement, majuscules puis minuscules.
    case U'À': case U'Á': case U'Â': case U'Ã': case U'Ä': case U'Å':
    case U'à': case U'á': case U'â': case U'ã': case U'ä': case U'å':
        return U'a';
    case U'Æ': case U'æ':
        return U'a';
    case U'Ç': case U'ç':
        return U'c';
    case U'È': case U'É': case U'Ê': case U'Ë':
    case U'è': case U'é': case U'ê': case U'ë':
        return U'e';
    case U'Ì': case U'Í': case U'Î': case U'Ï':
    case U'ì': case U'í': case U'î': case U'ï':
        return U'i';
    case U'Ð': case U'ð':
        return U'd';
    case U'Ñ': case U'ñ':
        return U'n';
    case U'Ò': case U'Ó': case U'Ô': case U'Õ': case U'Ö': case U'Ø':
    case U'ò': case U'ó': case U'ô': case U'õ': case U'ö': case U'ø':
        return U'o';
    case U'Ù': case U'Ú': case U'Û': case U'Ü':
    case U'ù': case U'ú': case U'û': case U'ü':
        return U'u';
    case U'Ý': case U'ý': case U'ÿ':
        return U'y';
    case U'Þ': case U'þ':
        return U't';
    case U'ß':
        return U's';

    // Latin Extended-A : les diacritiques qu'on rencontre encore en français, allemand, tchèque…
    case U'Ā': case U'ā': case U'Ă': case U'ă': case U'Ą': case U'ą':
        return U'a';
    case U'Ć': case U'ć': case U'Ĉ': case U'ĉ': case U'Ċ': case U'ċ': case U'Č': case U'č':
        return U'c';
    case U'Ď': case U'ď': case U'Đ': case U'đ':
        return U'd';
    case U'Ē': case U'ē': case U'Ĕ': case U'ĕ': case U'Ė': case U'ė': case U'Ę': case U'ę':
    case U'Ě': case U'ě':
        return U'e';
    case U'Ĝ': case U'ĝ': case U'Ğ': case U'ğ': case U'Ġ': case U'ġ': case U'Ģ': case U'ģ':
        return U'g';
    case U'Ĥ': case U'ĥ': case U'Ħ': case U'ħ':
        return U'h';
    case U'Ĩ': case U'ĩ': case U'Ī': case U'ī': case U'Ĭ': case U'ĭ': case U'Į': case U'į':
    case U'İ': case U'ı':
        return U'i';
    case U'Ĵ': case U'ĵ':
        return U'j';
    case U'Ķ': case U'ķ':
        return U'k';
    case U'Ĺ': case U'ĺ': case U'Ļ': case U'ļ': case U'Ľ': case U'ľ': case U'Ŀ': case U'ŀ':
    case U'Ł': case U'ł':
        return U'l';
    case U'Ń': case U'ń': case U'Ņ': case U'ņ': case U'Ň': case U'ň': case U'Ŋ': case U'ŋ':
        return U'n';
    case U'Ō': case U'ō': case U'Ŏ': case U'ŏ': case U'Ő': case U'ő': case U'Œ': case U'œ':
        return U'o';
    case U'Ŕ': case U'ŕ': case U'Ŗ': case U'ŗ': case U'Ř': case U'ř':
        return U'r';
    case U'Ś': case U'ś': case U'Ŝ': case U'ŝ': case U'Ş': case U'ş': case U'Š': case U'š':
        return U's';
    case U'Ţ': case U'ţ': case U'Ť': case U'ť': case U'Ŧ': case U'ŧ':
        return U't';
    case U'Ũ': case U'ũ': case U'Ū': case U'ū': case U'Ŭ': case U'ŭ': case U'Ů': case U'ů':
    case U'Ű': case U'ű': case U'Ų': case U'ų':
        return U'u';
    case U'Ŵ': case U'ŵ':
        return U'w';
    case U'Ŷ': case U'ŷ': case U'Ÿ':
        return U'y';
    case U'Ź': case U'ź': case U'Ż': case U'ż': case U'Ž': case U'ž':
        return U'z';

    default:
        return c;
    }
}

std::vector<char32_t> normalize(const std::string& text) {
    auto codepoints = decodeUtf8(text);
    for (auto& c : codepoints) c = fold(c);
    return codepoints;
}

}  // namespace

std::optional<int> FuzzyMatch::score(const std::string& query, const std::string& candidate) {
    const auto needle = normalize(query);
    if (needle.empty()) return 0;
    const auto haystack = normalize(candidate);
    if (haystack.empty()) return std::nullopt;

    int total = 0;
    int gaps = 0;
    std::optional<std::size_t> previousIndex;
    std::size_t position = 0;

    for (const auto character : needle) {
        const auto it = std::find(haystack.begin() + static_cast<std::ptrdiff_t>(position), haystack.end(), character);
        if (it == haystack.end()) return std::nullopt;
        const auto offset = static_cast<std::size_t>(std::distance(haystack.begin(), it));

        int bonus = 0;
        if (offset == 0) {
            bonus = kFirstWordStartBonus;
        } else if (isSeparator(haystack[offset - 1])) {
            bonus = kWordStartBonus;
        }
        if (previousIndex && offset == *previousIndex + 1) {
            bonus = std::max(bonus, kConsecutiveBonus);
        } else {
            gaps += static_cast<int>(offset - (previousIndex ? *previousIndex + 1 : 0));
        }
        total += kBaseScore + bonus;

        previousIndex = offset;
        position = offset + 1;
    }

    return total - std::min(gaps * kGapPenalty, kMaximumGapPenalty);
}

}  // namespace termix
