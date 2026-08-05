#include "terminal/TypedLine.hpp"

namespace termix {

std::vector<std::string> TypedLine::consume(std::string_view input) {
    std::vector<std::string> completed;

    for (const char raw : input) {
        const auto byte = static_cast<std::uint8_t>(raw);

        if (isSkippingEscape_) {
            // Fin d'une séquence CSI ou SS3 ; `[` et `O` l'introduisent, ils ne la terminent pas.
            if (byte >= 0x40 && byte <= 0x7E && byte != 0x5B && byte != 0x4F) {
                isSkippingEscape_ = false;
            }
            continue;
        }

        switch (byte) {
        case 0x0D:
        case 0x0A:
            completed.push_back(bytes_);
            bytes_.clear();
            break;
        case 0x7F:
        case 0x08:
            removeLastCharacter();
            break;
        case 0x1B:
            isSkippingEscape_ = true;
            bytes_.clear();
            break;
        case 0x15:
        case 0x03:
        case 0x04:
            bytes_.clear();
            break;
        default:
            if (byte <= 0x1F) break;
            bytes_.push_back(raw);
            break;
        }
    }
    return completed;
}

void TypedLine::reset() {
    bytes_.clear();
    isSkippingEscape_ = false;
}

void TypedLine::removeLastCharacter() {
    while (!bytes_.empty() && (static_cast<std::uint8_t>(bytes_.back()) & 0xC0) == 0x80) {
        bytes_.pop_back();
    }
    if (!bytes_.empty()) bytes_.pop_back();
}

}  // namespace termix
