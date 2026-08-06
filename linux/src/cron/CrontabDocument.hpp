#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace termix {

/// Un fichier de crontab, analysé sans jamais être reformaté.
///
/// Type pur. Le fichier appartient à quelqu'un d'autre — un paquet Debian, un collègue, un
/// installeur — et Termix n'y touche que par plages d'octets : commentaires, lignes vides, ordre,
/// indentation, `MAILTO`, fin de ligne finale et lignes incomprises sont conservés tels quels.
/// Régénérer le fichier depuis un modèle perdrait tout ce qu'on n'a pas su lire.
class CrontabDocument {
public:
    /// Les deux dialectes ne se devinent pas, ils se déduisent du fichier qu'on a ouvert.
    ///
    /// `/etc/crontab` et `/etc/cron.d/*` insèrent un champ *utilisateur* entre l'horaire et la
    /// commande ; une crontab utilisateur, non. Lire l'un avec les règles de l'autre ferait passer
    /// le nom d'utilisateur pour le premier mot de la commande.
    enum class Dialect { user, system };

    struct Blank {
        friend bool operator==(const Blank&, const Blank&) = default;
    };
    struct Comment {
        friend bool operator==(const Comment&, const Comment&) = default;
    };
    struct Environment {
        std::string name;
        std::string value;
        friend bool operator==(const Environment&, const Environment&) = default;
    };
    /// Ligne qu'on n'a pas su découper. Elle reste affichée et éditable en texte brut, jamais
    /// masquée ni réécrite : c'est le fichier de quelqu'un d'autre.
    struct Unreadable {
        std::string reason;
        friend bool operator==(const Unreadable&, const Unreadable&) = default;
    };

    /// Ce qu'une entrée planifie.
    struct Entry {
        /// Horaire tel qu'écrit : cinq champs, ou un raccourci `@…`.
        std::string schedule;
        /// Utilisateur exécutant, dialecte système seulement.
        std::optional<std::string> user;
        /// Commande telle qu'écrite, `%` compris.
        std::string command;

        friend bool operator==(const Entry&, const Entry&) = default;

        /// Un `%` non échappé coupe la commande : la suite devient son entrée standard. Le dire
        /// vaut mieux que d'afficher une commande dont la moitié ne s'exécutera jamais telle quelle.
        [[nodiscard]] bool hasUnescapedPercent() const;

        /// Ce que cron lancera vraiment, sans ce qui part sur l'entrée standard.
        [[nodiscard]] std::string executedCommand() const;
    };

    /// Nature d'une ligne.
    using Kind = std::variant<Blank, Comment, Environment, Entry, Unreadable>;

    /// Plage d'octets du contenu dans le fichier d'origine, terminateur de ligne exclu.
    struct ByteRange {
        size_t lowerBound = 0;
        size_t upperBound = 0;
        friend bool operator==(const ByteRange&, const ByteRange&) = default;
    };

    struct Row {
        /// Rang dans le fichier. Stable pour la durée du document, qui est relu après chaque
        /// écriture.
        int id = 0;
        Kind kind;
        ByteRange range;
        /// Contenu tel quel, terminateur exclu.
        std::string text;

        friend bool operator==(const Row&, const Row&) = default;
    };

    [[nodiscard]] static CrontabDocument parse(std::vector<uint8_t> data, Dialect dialect);

    [[nodiscard]] const std::vector<uint8_t>& source() const { return source_; }
    [[nodiscard]] Dialect dialect() const { return dialect_; }
    [[nodiscard]] const std::vector<Row>& rows() const { return rows_; }
    /// Fin de ligne majoritaire du fichier, réutilisée quand on en ajoute une.
    [[nodiscard]] const std::string& lineTerminator() const { return lineTerminator_; }

    /// Condensé du fichier lu, à comparer à celui du serveur avant d'appliquer un patch.
    ///
    /// Ce n'est pas un garde-fou de confort : appliquer des décalages périmés n'écrase pas la
    /// version de l'autre, ça insère des octets au milieu d'une autre ligne et produit un fichier
    /// que personne n'a écrit — et cron le lira dans la minute.
    [[nodiscard]] std::string sha256() const;

    [[nodiscard]] std::vector<Row> entries() const;

    // MARK: - Écriture chirurgicale

    /// Le fichier tel qu'il est. Relire puis re-rendre doit redonner l'octet près.
    [[nodiscard]] const std::vector<uint8_t>& rendered() const { return source_; }

    /// Remplace le contenu d'une ligne, et rien d'autre.
    [[nodiscard]] std::optional<std::vector<uint8_t>> patched(int rowID, const std::string& text) const;

    /// Supprime une ligne et son terminateur.
    [[nodiscard]] std::optional<std::vector<uint8_t>> removing(int rowID) const;

    /// Ajoute une ligne à la fin, en rétablissant le saut de ligne final s'il manquait.
    [[nodiscard]] std::vector<uint8_t> appending(const std::string& text) const;

    /// Rend la ligne correspondant à une entrée, dans le dialecte du document.
    [[nodiscard]] std::string line(const Entry& entry) const;

private:
    std::vector<uint8_t> source_;
    Dialect dialect_ = Dialect::user;
    std::vector<Row> rows_;
    std::string lineTerminator_ = "\n";
};

}  // namespace termix
