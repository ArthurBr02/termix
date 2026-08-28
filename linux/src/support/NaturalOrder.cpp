#include "support/NaturalOrder.hpp"

#include <cctype>
#include <cstdint>

namespace termix::NaturalOrder {

namespace {

/// Un caractère replié : minuscule, sans accent. Rend aussi le nombre d'octets consommés, l'entrée
/// étant de l'UTF-8.
struct Folded {
    char32_t value;
    std::size_t length;
};

/// Supplément Latin-1 (U+00C0–U+00FF), le seul dont les accents comptent pour une interface
/// française. Au-delà, le point de code passe tel quel.
char32_t foldLatin1(char32_t code) {
    static constexpr std::string_view table =
        "aaaaaaaceeeeiiii"   // U+00C0–U+00CF
        "dnooooo*ouuuuyps"   // U+00D0–U+00DF
        "aaaaaaaceeeeiiii"   // U+00E0–U+00EF
        "dnooooo/ouuuuypy";  // U+00F0–U+00FF
    if (code < 0x00C0 || code > 0x00FF) return code;
    return static_cast<unsigned char>(table[code - 0x00C0]);
}

Folded fold(std::string_view text, std::size_t index) {
    const auto first = static_cast<unsigned char>(text[index]);
    if (first < 0x80) {
        return Folded{static_cast<char32_t>(std::tolower(first)), 1};
    }
    // Deux octets suffisent pour le supplément Latin-1 ; le reste est laissé intact, octet par
    // octet, ce qui donne au moins un ordre stable.
    if ((first & 0xE0) == 0xC0 && index + 1 < text.size()) {
        const auto second = static_cast<unsigned char>(text[index + 1]);
        const auto code = static_cast<char32_t>(((first & 0x1F) << 6) | (second & 0x3F));
        return Folded{foldLatin1(code), 2};
    }
    return Folded{static_cast<char32_t>(first), 1};
}

bool isDigit(std::string_view text, std::size_t index) {
    return index < text.size() && std::isdigit(static_cast<unsigned char>(text[index])) != 0;
}

/// Compare deux suites de chiffres comme des nombres, zéros de tête ignorés.
int compareNumbers(std::string_view left, std::size_t& i, std::string_view right, std::size_t& j) {
    while (isDigit(left, i) && left[i] == '0') ++i;
    while (isDigit(right, j) && right[j] == '0') ++j;

    const std::size_t leftStart = i;
    const std::size_t rightStart = j;
    while (isDigit(left, i)) ++i;
    while (isDigit(right, j)) ++j;

    const auto leftDigits = left.substr(leftStart, i - leftStart);
    const auto rightDigits = right.substr(rightStart, j - rightStart);
    if (leftDigits.size() != rightDigits.size()) return leftDigits.size() < rightDigits.size() ? -1 : 1;
    if (leftDigits == rightDigits) return 0;
    return leftDigits < rightDigits ? -1 : 1;
}

}  // namespace

int compare(std::string_view left, std::string_view right) {
    std::size_t i = 0;
    std::size_t j = 0;

    while (i < left.size() && j < right.size()) {
        if (isDigit(left, i) && isDigit(right, j)) {
            if (const int order = compareNumbers(left, i, right, j); order != 0) return order;
            continue;
        }

        const auto a = fold(left, i);
        const auto b = fold(right, j);
        if (a.value != b.value) return a.value < b.value ? -1 : 1;
        i += a.length;
        j += b.length;
    }

    if (i < left.size()) return 1;
    if (j < right.size()) return -1;

    // Tout est égal une fois replié : on départage sur les octets bruts, pour que l'ordre reste
    // total et que `sort` ne dépende pas de l'ordre d'entrée.
    if (left == right) return 0;
    return left < right ? -1 : 1;
}

}  // namespace termix::NaturalOrder
