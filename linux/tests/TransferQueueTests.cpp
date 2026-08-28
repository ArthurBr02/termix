#include "sftp/TransferQueue.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace termix;

// Suite propre à Linux : côté macOS `TransferQueue` n'a pas de suite dédiée. Le travail est simulé
// — ce qui s'éprouve ici est la comptabilité de la file, pas le SFTP, déjà couvert ailleurs.

namespace {

/// Retient de quoi piloter un transfert à la main, comme le ferait un vrai transfert en cours.
struct Handle {
    SFTPService::Progress progress;
    SFTPService::Reply<void> done;
    SFTPService::CancelToken cancel;
};

TransferQueue::Work capture(Handle& handle) {
    return [&handle](auto progress, auto done, auto cancel) {
        handle.progress = std::move(progress);
        handle.done = std::move(done);
        handle.cancel = std::move(cancel);
    };
}

}  // namespace

TEST_CASE("Un transfert entre en cours et rend son avancement", "[TransferQueue]") {
    TransferQueue queue;
    Handle handle;
    int notifications = 0;
    QObject::connect(&queue, &TransferQueue::changed, [&notifications] { ++notifications; });

    const auto id = queue.enqueue(TransferQueue::Direction::Upload, "a.txt", "/srv", capture(handle));

    REQUIRE(queue.transfers().size() == 1);
    REQUIRE(queue.hasActivity());
    REQUIRE(queue.transfers().front().state == TransferQueue::State::Running);
    REQUIRE(queue.transfers().front().name == "a.txt");

    handle.progress(0.5);
    REQUIRE(queue.transfers().front().progress == 0.5);
    REQUIRE(queue.overallProgress() == 0.5);
    REQUIRE(notifications >= 2);

    handle.done(Result<void, SFTPService::ServiceError>::success());
    REQUIRE(queue.transfers().front().state == TransferQueue::State::Finished);
    REQUIRE(queue.transfers().front().progress == 1.0);
    REQUIRE_FALSE(queue.hasActivity());
    REQUIRE(id == queue.transfers().front().id);
}

TEST_CASE("Un échec retient son message", "[TransferQueue]") {
    TransferQueue queue;
    Handle handle;
    queue.enqueue(TransferQueue::Direction::Download, "b.txt", "/tmp", capture(handle));

    handle.done(fail(SFTPService::ServiceError::operation("disque plein")));
    REQUIRE(queue.transfers().front().state == TransferQueue::State::Failed);
    REQUIRE(queue.transfers().front().error == "disque plein");
}

TEST_CASE("Annuler lève le jeton que le travail consulte", "[TransferQueue]") {
    TransferQueue queue;
    Handle handle;
    const auto id = queue.enqueue(TransferQueue::Direction::Upload, "c.txt", "/srv", capture(handle));

    REQUIRE_FALSE(handle.cancel->load());
    queue.cancel(id);
    REQUIRE(handle.cancel->load());
    REQUIRE(queue.transfers().front().state == TransferQueue::State::Cancelled);
    REQUIRE_FALSE(queue.hasActivity());
}

TEST_CASE("Un travail annulé qui s'arrête ensuite ne repasse pas en échec", "[TransferQueue]") {
    // Le travail voit son jeton levé et rend une erreur « annulé » : la faire apparaître comme une
    // panne ferait passer un abandon volontaire pour un incident.
    TransferQueue queue;
    Handle handle;
    const auto id = queue.enqueue(TransferQueue::Direction::Upload, "d.txt", "/srv", capture(handle));

    queue.cancel(id);
    handle.done(fail(SFTPService::ServiceError::operation("envoi annulé")));
    REQUIRE(queue.transfers().front().state == TransferQueue::State::Cancelled);
    REQUIRE(queue.transfers().front().error.empty());
}

TEST_CASE("L'avancement d'ensemble ne compte que ce qui tourne", "[TransferQueue]") {
    TransferQueue queue;
    Handle first;
    Handle second;
    queue.enqueue(TransferQueue::Direction::Upload, "e.txt", "/srv", capture(first));
    queue.enqueue(TransferQueue::Direction::Upload, "f.txt", "/srv", capture(second));

    first.progress(0.2);
    second.progress(0.8);
    REQUIRE(queue.overallProgress() == 0.5);

    // Un transfert terminé sort du calcul : sinon l'indicateur d'ensemble reculerait à chaque
    // nouveau transfert ajouté à une file déjà pleine de succès.
    first.done(Result<void, SFTPService::ServiceError>::success());
    REQUIRE(queue.overallProgress() == 0.8);
    REQUIRE(queue.active().size() == 1);
}

TEST_CASE("Le ménage ne retire que ce qui est fini", "[TransferQueue]") {
    TransferQueue queue;
    Handle running;
    Handle finished;
    queue.enqueue(TransferQueue::Direction::Upload, "g.txt", "/srv", capture(running));
    queue.enqueue(TransferQueue::Direction::Upload, "h.txt", "/srv", capture(finished));

    finished.done(Result<void, SFTPService::ServiceError>::success());
    queue.clearCompleted();

    REQUIRE(queue.transfers().size() == 1);
    REQUIRE(queue.transfers().front().name == "g.txt");
}

TEST_CASE("Tout annuler d'un coup", "[TransferQueue]") {
    TransferQueue queue;
    Handle first;
    Handle second;
    queue.enqueue(TransferQueue::Direction::Upload, "i.txt", "/srv", capture(first));
    queue.enqueue(TransferQueue::Direction::Download, "j.txt", "/tmp", capture(second));

    queue.cancelAll();
    REQUIRE(first.cancel->load());
    REQUIRE(second.cancel->load());
    REQUIRE_FALSE(queue.hasActivity());
}
