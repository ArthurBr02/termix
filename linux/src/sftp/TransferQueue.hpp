#pragma once

#include "sftp/SFTPService.hpp"
#include "support/Uuid.hpp"

#include <QObject>

#include <functional>
#include <string>
#include <vector>

namespace termix {

/// File des transferts en cours, un par fichier, avec son avancement et son annulation.
///
/// Un transfert n'est jamais silencieux : même celui qu'on a lancé par un glisser-déposer apparaît
/// ici, pour qu'on sache ce qui écrit sur le serveur.
class TransferQueue : public QObject {
    Q_OBJECT

public:
    enum class Direction { Upload, Download };
    enum class State { Running, Finished, Cancelled, Failed };

    struct Transfer {
        Uuid id;
        Direction direction = Direction::Upload;
        std::string name;
        std::string destination;
        double progress = 0;
        State state = State::Running;
        /// Renseigné seulement quand `state` vaut `Failed`.
        std::string error;

        friend bool operator==(const Transfer&, const Transfer&) = default;
    };

    /// Le travail à faire. Il reçoit de quoi rendre son avancement, de quoi signaler sa fin, et le
    /// jeton que la file lèvera si on l'annule.
    using Work = std::function<
        void(SFTPService::Progress, SFTPService::Reply<void>, SFTPService::CancelToken)>;

    explicit TransferQueue(QObject* parent = nullptr);

    Uuid enqueue(Direction direction, std::string name, std::string destination, const Work& work);

    void cancel(const Uuid& id);
    void cancelAll();
    /// Retire les transferts terminés ; ceux qui tournent restent.
    void clearCompleted();

    [[nodiscard]] const std::vector<Transfer>& transfers() const { return transfers_; }
    [[nodiscard]] std::vector<Transfer> active() const;
    [[nodiscard]] bool hasActivity() const;
    /// Avancement d'ensemble, pour un indicateur unique dans la barre du navigateur.
    [[nodiscard]] double overallProgress() const;

signals:
    void changed();

private:
    [[nodiscard]] Transfer* find(const Uuid& id);

    std::vector<Transfer> transfers_;
    std::vector<std::pair<Uuid, SFTPService::CancelToken>> tokens_;
};

}  // namespace termix
