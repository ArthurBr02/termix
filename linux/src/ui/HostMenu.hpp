#pragma once

#include "support/Uuid.hpp"

#include <functional>

class QMenu;

namespace termix {

class HostStore;

/// Remplit un menu avec les hôtes du magasin.
///
/// Plat tant que rien n'est rangé, en sous-menus dès qu'une catégorie existe — les hôtes sans
/// catégorie viennent alors en dernier, après un séparateur.
namespace HostMenu {

void fill(QMenu& menu, const HostStore& store, std::function<void(const Uuid&)> select);

}  // namespace HostMenu

}  // namespace termix
