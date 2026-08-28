#include "sftp/TransferQueue.hpp"

#include <algorithm>

namespace termix {

TransferQueue::TransferQueue(QObject* parent) : QObject(parent) {}

TransferQueue::Transfer* TransferQueue::find(const Uuid& id) {
    const auto it = std::ranges::find_if(transfers_, [&](const Transfer& t) { return t.id == id; });
    return it == transfers_.end() ? nullptr : &*it;
}

std::vector<TransferQueue::Transfer> TransferQueue::active() const {
    std::vector<Transfer> running;
    for (const auto& transfer : transfers_) {
        if (transfer.state == State::Running) running.push_back(transfer);
    }
    return running;
}

bool TransferQueue::hasActivity() const {
    return std::ranges::any_of(transfers_, [](const Transfer& t) { return t.state == State::Running; });
}

double TransferQueue::overallProgress() const {
    double total = 0;
    int count = 0;
    for (const auto& transfer : transfers_) {
        if (transfer.state != State::Running) continue;
        total += transfer.progress;
        ++count;
    }
    return count == 0 ? 0 : total / count;
}

Uuid TransferQueue::enqueue(
    Direction direction, std::string name, std::string destination, const Work& work
) {
    Transfer transfer;
    transfer.id = Uuid::random();
    transfer.direction = direction;
    transfer.name = std::move(name);
    transfer.destination = std::move(destination);

    const Uuid id = transfer.id;
    auto token = std::make_shared<std::atomic_bool>(false);
    transfers_.push_back(std::move(transfer));
    tokens_.emplace_back(id, token);
    emit changed();

    // `this` est capturé sans garde : la file survit à ses transferts, elle appartient à la fenêtre
    // qui les a lancés et se ferme avec elle après un `cancelAll`.
    work(
        [this, id](double fraction) {
            if (auto* entry = find(id); entry && entry->state == State::Running) {
                entry->progress = fraction;
                emit changed();
            }
        },
        [this, id](Result<void, SFTPService::ServiceError> result) {
            auto* entry = find(id);
            if (!entry) return;
            // Une annulation a déjà fixé l'état : le travail qui s'arrête ensuite ne le récrit pas
            // en « échoué », ce qui ferait passer un abandon volontaire pour une panne.
            if (entry->state == State::Cancelled) return;

            if (result.ok()) {
                entry->progress = 1;
                entry->state = State::Finished;
            } else {
                entry->state = State::Failed;
                entry->error = result.error().message();
            }
            emit changed();
        },
        token
    );
    return id;
}

void TransferQueue::cancel(const Uuid& id) {
    auto* entry = find(id);
    if (!entry || entry->state != State::Running) return;

    const auto it = std::ranges::find_if(tokens_, [&](const auto& pair) { return pair.first == id; });
    if (it != tokens_.end()) it->second->store(true);

    entry->state = State::Cancelled;
    emit changed();
}

void TransferQueue::cancelAll() {
    for (const auto& transfer : active()) cancel(transfer.id);
}

void TransferQueue::clearCompleted() {
    const auto removed = std::erase_if(transfers_, [](const Transfer& t) { return t.state != State::Running; });
    std::erase_if(tokens_, [this](const auto& pair) {
        return std::ranges::none_of(transfers_, [&](const Transfer& t) { return t.id == pair.first; });
    });
    if (removed > 0) emit changed();
}

}  // namespace termix
