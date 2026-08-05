#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace termix {

/// Reconstitue la ligne en cours de frappe à partir des octets envoyés au terminal.
///
/// Termix ne relit pas l'écran : il n'a que ce que l'utilisateur tape. L'approximation est assumée
/// et bornée — dès qu'une séquence d'échappement passe (flèches, rappel d'historique, édition en
/// milieu de ligne), le tampon est vidé, faute de pouvoir suivre ce que le shell affiche. Une
/// commande rappelée de l'historique échappe donc au contrôle : mieux vaut ne rien dire que
/// prétendre lire une ligne qu'on ne connaît pas.
class TypedLine {
public:
    [[nodiscard]] std::string text() const { return bytes_; }
    [[nodiscard]] bool isEmpty() const { return bytes_.empty(); }

    /// Absorbe des octets tapés et rend les lignes que l'utilisateur vient de valider.
    ///
    /// Plusieurs lignes d'un coup n'est pas un cas théorique : un collage de bloc arrive en une
    /// seule fournée, retours compris.
    std::vector<std::string> consume(std::string_view input);

    void reset();

private:
    /// Une frappe efface un caractère, pas un octet : sans ça, une lettre accentuée laisserait
    /// derrière elle un octet de tête qui rendrait le tampon indécodable.
    void removeLastCharacter();

    std::string bytes_;
    /// Vrai tant qu'on traverse une séquence d'échappement, dont les octets ne sont pas du texte.
    bool isSkippingEscape_ = false;
};

}  // namespace termix
