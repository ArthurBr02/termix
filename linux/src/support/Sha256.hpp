#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace termix {

/// SHA-256, écrit à la main plutôt que d'ajouter une dépendance à OpenSSL/libcrypto pour un seul
/// usage : le condensé de `CrontabDocument`, comparé avant d'appliquer un patch.
[[nodiscard]] std::string sha256Hex(std::span<const uint8_t> data);

}  // namespace termix
