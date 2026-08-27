#include "support/Base64.hpp"

#include <algorithm>
#include <array>

namespace termix {

namespace {

constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

constexpr std::array<int8_t, 256> makeDecodeTable() {
    std::array<int8_t, 256> table{};
    for (auto& entry : table) entry = -1;
    for (int i = 0; i < 64; ++i) {
        table[static_cast<unsigned char>(kAlphabet[i])] = static_cast<int8_t>(i);
    }
    return table;
}

constexpr std::array<int8_t, 256> kDecodeTable = makeDecodeTable();

}  // namespace

std::string base64Encode(std::span<const uint8_t> data) {
    std::string result;
    result.reserve(((data.size() + 2) / 3) * 4);

    size_t i = 0;
    for (; i + 3 <= data.size(); i += 3) {
        const uint32_t chunk = (static_cast<uint32_t>(data[i]) << 16) |
                                (static_cast<uint32_t>(data[i + 1]) << 8) | data[i + 2];
        result.push_back(kAlphabet[(chunk >> 18) & 0x3f]);
        result.push_back(kAlphabet[(chunk >> 12) & 0x3f]);
        result.push_back(kAlphabet[(chunk >> 6) & 0x3f]);
        result.push_back(kAlphabet[chunk & 0x3f]);
    }

    const size_t remaining = data.size() - i;
    if (remaining == 1) {
        const uint32_t chunk = static_cast<uint32_t>(data[i]) << 16;
        result.push_back(kAlphabet[(chunk >> 18) & 0x3f]);
        result.push_back(kAlphabet[(chunk >> 12) & 0x3f]);
        result.push_back('=');
        result.push_back('=');
    } else if (remaining == 2) {
        const uint32_t chunk = (static_cast<uint32_t>(data[i]) << 16) | (static_cast<uint32_t>(data[i + 1]) << 8);
        result.push_back(kAlphabet[(chunk >> 18) & 0x3f]);
        result.push_back(kAlphabet[(chunk >> 12) & 0x3f]);
        result.push_back(kAlphabet[(chunk >> 6) & 0x3f]);
        result.push_back('=');
    }

    return result;
}

std::optional<std::vector<uint8_t>> base64Decode(std::string_view text) {
    if (text.empty()) return std::vector<uint8_t>{};
    const size_t length = text.size();
    if (length % 4 != 0) return std::nullopt;

    std::vector<uint8_t> result;
    result.reserve((length / 4) * 3);

    for (size_t i = 0; i < length; i += 4) {
        std::array<int32_t, 4> values{};
        int validCount = 4;
        for (int j = 0; j < 4; ++j) {
            const char c = text[i + static_cast<size_t>(j)];
            if (c == '=') {
                values[static_cast<size_t>(j)] = 0;
                validCount = std::min(validCount, j);
            } else {
                if (validCount < 4) return std::nullopt;  // `=` ne peut qu'être en toute fin.
                const int8_t decoded = kDecodeTable[static_cast<unsigned char>(c)];
                if (decoded < 0) return std::nullopt;
                values[static_cast<size_t>(j)] = decoded;
            }
        }
        if (i + 4 < length && validCount < 4) return std::nullopt;  // `=` seulement au dernier bloc.

        const uint32_t chunk = (static_cast<uint32_t>(values[0]) << 18) |
                                (static_cast<uint32_t>(values[1]) << 12) |
                                (static_cast<uint32_t>(values[2]) << 6) | static_cast<uint32_t>(values[3]);
        result.push_back(static_cast<uint8_t>((chunk >> 16) & 0xff));
        if (validCount >= 3) result.push_back(static_cast<uint8_t>((chunk >> 8) & 0xff));
        if (validCount >= 4) result.push_back(static_cast<uint8_t>(chunk & 0xff));
    }

    return result;
}

}  // namespace termix
