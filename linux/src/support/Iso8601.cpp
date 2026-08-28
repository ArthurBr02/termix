#include "support/Iso8601.hpp"

#include <cstdio>
#include <cstring>

namespace termix {

std::string Iso8601::format(std::time_t unixSeconds) {
    std::tm parts{};
    gmtime_r(&unixSeconds, &parts);
    // 64 et non 32 : GCC ne sait pas borner `tm_year` et avertit d'une troncature possible.
    char buffer[64];
    std::snprintf(
        buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02dZ", parts.tm_year + 1900, parts.tm_mon + 1,
        parts.tm_mday, parts.tm_hour, parts.tm_min, parts.tm_sec
    );
    return buffer;
}

std::optional<std::time_t> Iso8601::parse(std::string_view text) {
    // Forme stricte "YYYY-MM-DDTHH:MM:SSZ", 20 caractères — celle que produit `format`.
    if (text.size() != 20) return std::nullopt;
    if (text[4] != '-' || text[7] != '-' || text[10] != 'T' || text[13] != ':' || text[16] != ':' ||
        text[19] != 'Z') {
        return std::nullopt;
    }

    std::tm parts{};
    const std::string buffer(text);
    if (std::sscanf(
            buffer.c_str(), "%4d-%2d-%2dT%2d:%2d:%2dZ", &parts.tm_year, &parts.tm_mon, &parts.tm_mday,
            &parts.tm_hour, &parts.tm_min, &parts.tm_sec
        ) != 6) {
        return std::nullopt;
    }
    parts.tm_year -= 1900;
    parts.tm_mon -= 1;

    const std::time_t result = timegm(&parts);
    if (result == static_cast<std::time_t>(-1)) return std::nullopt;
    return result;
}

}  // namespace termix
