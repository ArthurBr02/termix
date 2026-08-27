#pragma once

#include <filesystem>

namespace termix {

/// Emplacements de fichiers propres à Linux.
///
/// Contrepartie de `Application Support/Termix` sur macOS. Un seul dossier plutôt que la
/// distinction XDG config/data/cache : la parité des formats n'a d'intérêt que si le dossier se
/// copie d'une machine à l'autre en un bloc, comme le fait son homologue macOS.
namespace Paths {

/// `$XDG_CONFIG_HOME/termix`, ou `~/.config/termix` quand la variable n'est pas définie.
[[nodiscard]] std::filesystem::path configDirectory();

}  // namespace Paths

}  // namespace termix
