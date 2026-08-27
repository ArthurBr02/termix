#pragma once

#include "support/Uuid.hpp"

#include <nlohmann/json_fwd.hpp>

#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Un motif jugé dangereux, avec de quoi l'expliquer plutôt que de bloquer sans raison.
struct DangerRule {
    Uuid id;
    /// Identifiant stable des règles livrées avec Termix, absent pour celles de l'utilisateur.
    /// Sert à retrouver une règle intégrée dans un fichier écrit par une version antérieure, sans
    /// écraser l'état activé/désactivé que l'utilisateur lui a donné.
    std::optional<std::string> key;
    std::string name;
    /// Expression régulière cherchée dans la ligne validée.
    std::string pattern;
    bool isEnabled = true;

    [[nodiscard]] bool isBuiltIn() const { return key.has_value(); }

    friend bool operator==(const DangerRule&, const DangerRule&) = default;

    /// Les règles livrées. Elles se désactivent mais ne se suppriment pas : une liste vide par
    /// accident ferait croire à une protection encore active.
    ///
    /// Chaque motif exige les *drapeaux* de la commande, pas seulement son nom : `rm -i vieux.log`
    /// et `git rm --cached` ne doivent rien déclencher, sinon la confirmation devient un réflexe
    /// qu'on valide sans lire.
    [[nodiscard]] static const std::vector<DangerRule>& builtIn();
};

void to_json(nlohmann::json& json, const DangerRule& rule);
void from_json(const nlohmann::json& json, DangerRule& rule);

/// Décide si une ligne de commande mérite une confirmation avant d'être envoyée.
///
/// Type pur : il ne connaît ni les panes, ni les hôtes, ni le moment où la question se pose. C'est
/// l'appelant qui restreint le contrôle aux hôtes marqués production.
class DangerGuard {
public:
    /// Une règle qui a répondu, et le texte exact qui l'a déclenchée — l'utilisateur doit pouvoir
    /// vérifier lui-même que la détection n'est pas absurde.
    struct Match {
        DangerRule rule;
        std::string matched;

        friend bool operator==(const Match&, const Match&) = default;
    };

    explicit DangerGuard(std::vector<DangerRule> rules = DangerRule::builtIn())
        : rules_(std::move(rules)) {}

    [[nodiscard]] const std::vector<DangerRule>& rules() const { return rules_; }

    /// Première règle activée que la ligne déclenche, `nullopt` si elle est anodine.
    ///
    /// Une règle dont le motif ne compile pas est ignorée : elle vient d'un fichier éditable à la
    /// main, et une expression fautive ne doit pas condamner les huit autres.
    [[nodiscard]] std::optional<Match> evaluate(const std::string& line) const;

    /// Vérifie qu'un motif saisi par l'utilisateur compile, avant de l'enregistrer.
    [[nodiscard]] static bool validate(const std::string& pattern);

private:
    std::vector<DangerRule> rules_;
};

}  // namespace termix
