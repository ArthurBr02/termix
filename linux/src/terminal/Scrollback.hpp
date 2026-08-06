#pragma once

#include <vterm.h>

#include <cstddef>
#include <deque>
#include <span>
#include <string>
#include <vector>

namespace termix {

/// L'historique qui a défilé hors de l'écran, alimenté par les callbacks `sb_pushline`/
/// `sb_popline` de libvterm : la bibliothèque ne garde elle-même aucune ligne, elle nous les
/// confie au moment où elles quittent l'écran et nous les redemande si elle en a de nouveau
/// besoin (redimensionnement, restauration d'écran).
///
/// Pile plutôt que file : la dernière ligne empilée est la plus proche de l'écran, et c'est elle
/// que libvterm redemande en premier.
class Scrollback {
public:
    using Row = std::vector<VTermScreenCell>;

    void pushLine(int cols, const VTermScreenCell* cells);
    /// `false` si l'historique est vide — libvterm garde alors les cellules qu'il avait.
    bool popLine(int cols, VTermScreenCell* cells);
    void clear();

    [[nodiscard]] size_t size() const { return rows_.size(); }

    /// `0` = ligne juste au-dessus de l'écran (la plus récente), `size() - 1` = la plus ancienne.
    [[nodiscard]] const Row& rowFromScreen(size_t index) const;

    /// Nombre de lignes conservées au-delà duquel les plus anciennes sont perdues — un filet de
    /// sécurité de mémoire, pas une limite qu'un usage normal atteint.
    static constexpr size_t maxRows = 10'000;

private:
    std::deque<Row> rows_;
};

/// Texte imprimable d'une ligne de cellules : premier caractère de chaque cellule (les marques
/// combinantes suivantes ne changent pas la largeur), espaces de fin retirés. Sert à la copie,
/// aussi bien depuis l'écran courant que depuis l'historique.
[[nodiscard]] std::u32string plainText(std::span<const VTermScreenCell> row);

}  // namespace termix
