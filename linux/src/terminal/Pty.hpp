#pragma once

#include <sys/types.h>

#include <QObject>
#include <QSocketNotifier>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Un PTY local : `forkpty`, lecture/écriture non bloquantes sur `QSocketNotifier`, redimension-
/// nement par `TIOCSWINSZ`.
///
/// Type applicatif, pas un type pur au sens de la règle 6 : il fait de vrais appels système
/// (`fork`, `exec`, ioctl) et vit sur la boucle d'événements Qt, comme `Process`/`DispatchIO` côté
/// Swift (`LocalProcess` de SwiftTerm).
class Pty : public QObject {
    Q_OBJECT

public:
    explicit Pty(QObject* parent = nullptr);
    ~Pty() override;

    Pty(const Pty&) = delete;
    Pty& operator=(const Pty&) = delete;

    /// Lance `executable`, vu par le processus sous le nom `argv0` (le tiret d'un shell de
    /// connexion, par exemple), dans `workingDirectory`, avec cet environnement complet — chaque
    /// entrée déjà sous la forme `"NOM=valeur"`. `columns`/`rows` posent la taille initiale avant
    /// le premier `exec`, pour qu'aucun programme ne voie une fenêtre à zéro colonne.
    ///
    /// Rend un message d'erreur présentable en cas d'échec (`fork`/`exec` impossibles) ; `true` sur
    /// succès. Sans effet si un processus tourne déjà.
    [[nodiscard]] std::optional<std::string> spawn(
        const std::string& executable, const std::string& argv0, const std::vector<std::string>& arguments,
        const std::string& workingDirectory, const std::vector<std::string>& environment, int columns,
        int rows
    );

    /// Répercute une nouvelle taille de grille sur le PTY (`TIOCSWINSZ`) — le noyau se charge de
    /// prévenir le groupe de processus au premier plan par `SIGWINCH`.
    void resize(int columns, int rows);

    /// Écrit vers le processus. Mis en tampon et écoulé sur `QSocketNotifier::Write` si le PTY ne
    /// peut pas tout absorber d'un coup — un grand collage ne doit pas geler la boucle d'événements.
    void write(std::string_view data);

    /// Termine le processus (`SIGHUP` puis `SIGKILL` si besoin) et referme le PTY.
    void terminate();

    [[nodiscard]] bool isRunning() const { return masterFD_ >= 0; }
    [[nodiscard]] pid_t childPID() const { return childPID_; }

signals:
    void dataReceived(QByteArray data);
    /// `code` est vide quand la sortie vient d'une erreur d'entrées/sorties plutôt que d'`exit()`.
    void finished(std::optional<int> code);

private:
    void handleReadable();
    void handleWritable();
    void closeMaster();

    int masterFD_ = -1;
    pid_t childPID_ = -1;
    std::vector<char> writeBuffer_;
    std::unique_ptr<QSocketNotifier> readNotifier_;
    std::unique_ptr<QSocketNotifier> writeNotifier_;
};

}  // namespace termix
