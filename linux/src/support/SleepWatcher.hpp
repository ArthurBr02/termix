#pragma once

#include <QObject>

namespace termix {

/// Prévient au réveil de la machine.
///
/// Contrepartie de l'observation de `NSWorkspace.didWakeNotification` côté macOS. Au réveil, toutes
/// les sessions distantes sont mortes et les délais de reconnexion en cours n'ont plus de sens : le
/// réseau vient de revenir, autant réessayer tout de suite.
///
/// Absence de bus système = repli silencieux. Le backoff prend alors le relais, plus lentement.
///
/// Rangé dans `support/` et non `app/` : c'est du Qt sans interface, donc sa place est dans
/// `termix_services`, la seule cible que `termix_tests` peut atteindre.
class SleepWatcher : public QObject {
    Q_OBJECT

public:
    explicit SleepWatcher(QObject* parent = nullptr);

    /// Faux quand le bus système est absent : la reconnexion reposera sur le seul backoff.
    [[nodiscard]] bool isAvailable() const { return available_; }

signals:
    void wokeUp();

private slots:
    void handlePrepareForSleep(bool goingToSleep);

private:
    bool available_ = false;
};

}  // namespace termix
