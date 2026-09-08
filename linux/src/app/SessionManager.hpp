#pragma once

#include "support/Uuid.hpp"
#include "terminal/TerminalSession.hpp"

#include <QObject>

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace termix {

/// Associe une session à chaque cellule de la grille.
///
/// Une cellule sans session n'est pas une anomalie : c'est une cellule vidée par une fermeture que
/// la géométrie n'a pas permis d'absorber, et le pane y affiche un lanceur.
class SessionManager : public QObject {
    Q_OBJECT

public:
    explicit SessionManager(QObject* parent = nullptr);

    [[nodiscard]] TerminalSession* session(const Uuid& cellID) const;
    [[nodiscard]] const std::unordered_map<Uuid, std::unique_ptr<TerminalSession>>& sessions() const {
        return sessions_;
    }

    /// Ouvre une session dans une cellule. Si elle en a déjà une du même genre **qui tourne**, la
    /// conserve ; sinon l'ancienne est coupée et remplacée.
    ///
    /// Le « qui tourne » est essentiel : une session terminée doit être remplacée, sans quoi
    /// recliquer sur un hôte dont la connexion est tombée ne ferait strictement rien.
    TerminalSession* start(PaneKind kind, const Uuid& cellID, std::optional<QString> directory = std::nullopt);

    /// Coupe la session d'une cellule et oublie la cellule.
    void discard(const Uuid& cellID);

    /// Réaffecte les sessions d'un jeu de cellules à un autre, dans l'ordre.
    ///
    /// Les sessions en trop sont coupées : la nouvelle disposition a moins de cellules que
    /// l'ancienne, et une session sans cellule serait un processus invisible impossible à fermer.
    void remap(const std::vector<Uuid>& previous, const std::vector<Uuid>& next);

    /// Coupe toutes les sessions — appelé à la fermeture de la fenêtre.
    void discardAll();

    /// Comportement d'Alt, appliqué aux sessions ouvertes comme à celles qui suivront.
    void setOptionAsMeta(bool enabled);

private:
    std::unordered_map<Uuid, std::unique_ptr<TerminalSession>> sessions_;
    bool optionAsMeta_ = true;
};

}  // namespace termix
