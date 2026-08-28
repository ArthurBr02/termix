#pragma once

#include "support/Uuid.hpp"

#include <QObject>
#include <QString>

#include <optional>
#include <unordered_map>
#include <vector>

namespace termix {

/// Ce que Termix a à dire à propos d'un pane, sans l'écrire dans le terminal.
///
/// Une ligne injectée dans le flux casse l'affichage de ce qui tourne — un `vim` ou un `htop` se
/// retrouvent troués — et se mélange à la sortie de l'utilisateur. Les messages de l'app vivent donc
/// à côté du terminal, jamais dedans.
class PaneNotices : public QObject {
    Q_OBJECT

public:
    enum class Kind { Info, Success, Warning, Error, Progress };

    /// Bouton facultatif du bandeau. Une énumération plutôt qu'une fonction : `Notice` reste
    /// comparable, et c'est la vue qui sait à qui s'adresser.
    enum class Action { None, ReconnectNow, CancelReconnect };

    struct Notice {
        Uuid id;
        Kind kind = Kind::Info;
        QString message;
        /// `std::nullopt` quand il n'y a rien à jauger.
        std::optional<double> progress;
        Action action = Action::None;

        friend bool operator==(const Notice&, const Notice&) = default;
    };

    /// Un succès disparaît tout seul ; une erreur attend qu'on l'ait lue.
    static constexpr int transientLifetimeMs = 4000;

    explicit PaneNotices(QObject* parent = nullptr);

    [[nodiscard]] std::vector<Notice> in(const Uuid& cellID) const;

    Uuid post(
        QString message,
        Kind kind,
        const Uuid& cellID,
        std::optional<double> progress = std::nullopt,
        Action action = Action::None
    );

    /// Remplace le contenu d'un bandeau en place : « envoi… » devient « envoyé » sans clignoter.
    void update(const Uuid& id, const Uuid& cellID, const QString& message, Kind kind);

    void dismiss(const Uuid& id, const Uuid& cellID);
    void clear(const Uuid& cellID);

signals:
    void changed(const Uuid& cellID);

private:
    void scheduleDismissal(const Notice& notice, const Uuid& cellID);

    std::unordered_map<Uuid, std::vector<Notice>> byCell_;
};

}  // namespace termix
