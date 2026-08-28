#include "app/GridController.hpp"

#include <algorithm>

namespace termix {

namespace {

/// Délais de reconnexion, en secondes. Croissance exponentielle plafonnée : au-delà, on
/// harcèlerait un serveur qui a de bonnes raisons de ne pas répondre.
constexpr int reconnectDelays[] = {1, 2, 4, 8, 15, 30};

/// Durée au-delà de laquelle une session est considérée comme ayant réellement abouti, ce qui remet
/// le compteur de tentatives à zéro.
constexpr int successfulConnectionThresholdSeconds = 20;

/// Nombre d'essais avant d'abandonner une connexion **qui n'a jamais abouti**. Une coupure réseau
/// mérite qu'on insiste : la machine finira par revenir. Une fiche fausse ou un serveur qui refuse,
/// non — s'acharner masque l'erreur derrière un défilement sans fin, et l'utilisateur a besoin de
/// lire ce que `ssh` a répondu.
constexpr int maximumFailedAttempts = 5;

}  // namespace


namespace {
/// Cadence de relecture des répertoires courants. Un appel système par pane : assez rare pour
/// être invisible, assez fréquent pour que l'en-tête suive les `cd`.
constexpr int kDirectoryRefreshIntervalMs = 1200;
}  // namespace

GridController::GridController(GridLayout layout, QObject* parent) : QObject(parent), layout_(std::move(layout)) {
    focusedCell_ = layout_.cells.empty() ? std::nullopt : std::make_optional(layout_.cells.front().id);
    directoryTimer_.setInterval(kDirectoryRefreshIntervalMs);
    connect(&directoryTimer_, &QTimer::timeout, this, &GridController::refreshDirectories);
}

std::vector<GridCell> GridController::visibleCells() const {
    if (zoomedCell_) {
        if (const auto* cell = layout_.find(*zoomedCell_)) return {*cell};
    }
    return layout_.cells;
}

void GridController::bootstrap() {
    for (const auto& cell : layout_.cells) {
        if (!sessions_.session(cell.id)) startShell(cell.id);
    }
    directoryTimer_.start();
}

void GridController::startShell(const Uuid& cellID, std::optional<QString> directory) {
    start(PaneKind::localShell(), cellID, std::move(directory));
}

bool GridController::isProductionPane(const Uuid& cellID) const {
    if (!hostStore_) return false;
    const auto* session = sessions_.session(cellID);
    if (!session || !session->kind().target()) return false;
    const auto* host = hostStore_->find(session->kind().target()->hostID);
    return host && host->isProduction;
}

std::optional<Uuid> GridController::orphanHostID(const Uuid& cellID) const {
    const auto it = orphans_.find(cellID);
    if (it == orphans_.end()) return std::nullopt;
    return it->second.content.hostID();
}

void GridController::connectHost(const Uuid& cellID, const Uuid& hostID) {
    if (!hostStore_) return;
    auto target = hostStore_->target(hostID);
    if (!target.ok()) {
        notices_.post(QString::fromStdString(target.error().message()), PaneNotices::Kind::Error, cellID);
        return;
    }
    startSSH(cellID, target.value());
    hostStore_->markConnected(hostID);
}

void GridController::openHostInNewPane(const Uuid& hostID) {
    if (layout_.cells.empty()) return;
    const Uuid cell = focusedCell_.value_or(layout_.cells.front().id);

    const auto result = GridEngine::split(layout_, cell, GridAxis::Columns);
    if (!result) return;

    layout_ = result->layout;
    zoomedCell_.reset();
    connectHost(result->newCell, hostID);
    focusedCell_ = result->newCell;
    emit layoutChanged();
    emit focusChanged();
}

void GridController::reassignOrphan(const Uuid& cellID, const Uuid& hostID) { connectHost(cellID, hostID); }

void GridController::abandonOrphan(const Uuid& cellID) {
    orphans_.erase(cellID);
    startShell(cellID);
    focus(cellID);
}

void GridController::startSSH(const Uuid& cellID, SSHTarget target) {
    orphans_.erase(cellID);
    start(PaneKind::ssh(std::move(target)), cellID);
    focus(cellID);
}

void GridController::start(PaneKind kind, const Uuid& cellID, std::optional<QString> directory) {
    auto* session = sessions_.start(std::move(kind), cellID, std::move(directory));
    session->onActivate = [this, cellID] {
        focusedCell_ = cellID;
        emit focusChanged();
    };
    // La diffusion et DangerGuard arrivent en L5 : la frappe passe pour l'instant sans contrôle.
    session->onUserInput = [](std::string_view) { return true; };
    // Un shell local qui sort reste affiché « terminé », relançable depuis le pane : seule une
    // session distante justifie qu'on relance dans le dos de l'utilisateur.
    session->onExit = [this, cellID](std::optional<int> code) { handleExit(cellID, code); };
    // Sans ça, le pane continue d'afficher la session précédente — que `sessions_.start` vient de
    // détruire si la cellule en avait déjà une.
    emit sessionsChanged();
}

void GridController::split(const Uuid& cellID, GridAxis axis) {
    const auto result = GridEngine::split(layout_, cellID, axis);
    if (!result) return;

    // Le nouveau pane s'ouvre là où travaillait celui qu'on vient de couper : c'est
    // pratiquement toujours ce qu'on veut.
    std::optional<QString> inherited;
    if (auto* session = sessions_.session(cellID)) {
        session->refreshWorkingDirectory();
        inherited = session->displayPath();
    }

    layout_ = result->layout;
    startShell(result->newCell, inherited);
    focusedCell_ = result->newCell;
    zoomedCell_.reset();  // une grille qui change sous un pane zoomé serait invisible
    emit layoutChanged();
    emit focusChanged();
    emit zoomChanged();
}

void GridController::close(const Uuid& cellID) {
    orphans_.erase(cellID);

    const auto outcome = GridEngine::close(layout_, cellID);
    if (const auto* removed = std::get_if<GridCloseOutcome::Removed>(&outcome)) {
        sessions_.discard(cellID);
        layout_ = removed->layout;
        if (zoomedCell_ == cellID) zoomedCell_.reset();
        focusedCell_ = removed->absorbedBy;
        if (auto* session = sessions_.session(removed->absorbedBy)) session->focus();
    } else {
        // Aucun voisin ne partage exactement l'arête : la cellule reste et redevient un lanceur.
        sessions_.discard(cellID);
        if (zoomedCell_ == cellID) zoomedCell_.reset();
    }
    emit layoutChanged();
    emit focusChanged();
    emit zoomChanged();
}

void GridController::resize(
    GridAxis axis, int boundary, double delta, double minimumExtent, const GridLayout& baseline
) {
    layout_ = GridEngine::resize(baseline, axis, boundary, delta, minimumExtent);
    emit layoutChanged();
}

void GridController::apply(const GridLayout& templateLayout) {
    std::vector<Uuid> previous;
    previous.reserve(layout_.cells.size());
    for (const auto& cell : layout_.cells) previous.push_back(cell.id);
    std::vector<Uuid> next;
    next.reserve(templateLayout.cells.size());
    for (const auto& cell : templateLayout.cells) next.push_back(cell.id);

    sessions_.remap(previous, next);
    layout_ = templateLayout;
    zoomedCell_.reset();
    orphans_.clear();
    focusedCell_ = layout_.cells.empty() ? std::nullopt : std::make_optional(layout_.cells.front().id);
    emit layoutChanged();
    emit focusChanged();
    emit zoomChanged();

    bootstrap();
    if (focusedCell_) {
        if (auto* session = sessions_.session(*focusedCell_)) session->focus();
    }
}

void GridController::moveFocus(GridDirection direction) {
    if (!focusedCell_) return;
    const auto next = GridEngine::neighbour(layout_, *focusedCell_, direction);
    if (!next) return;
    focusedCell_ = next;
    emit focusChanged();
    if (auto* session = sessions_.session(*next)) session->focus();
}

void GridController::focus(const Uuid& cellID) {
    focusedCell_ = cellID;
    emit focusChanged();
}

void GridController::toggleZoom() {
    if (layout_.cells.size() <= 1) return;
    zoomedCell_ = zoomedCell_ ? std::nullopt : focusedCell_;
    emit zoomChanged();
}

Workspace GridController::captureWorkspace(const QString& name, const std::optional<Workspace>& existing) const {
    Workspace workspace;
    workspace.id = existing ? existing->id : Uuid::random();
    workspace.name = name.toStdString();
    workspace.layout = layout_;

    for (const auto& cell : layout_.cells) {
        auto* session = sessions_.session(cell.id);
        if (!session) {
            // Une cellule vidée reste vide au rechargement : la restaurer en shell local
            // inventerait une intention que l'utilisateur n'a pas eue.
            if (const auto it = orphans_.find(cell.id); it != orphans_.end()) {
                PaneAssignment assignment;
                assignment.cellID = cell.id;
                assignment.spec = it->second;
                workspace.assignments.push_back(std::move(assignment));
            }
            continue;
        }

        PaneAssignment assignment;
        assignment.cellID = cell.id;
        if (session->kind().kind() == PaneKind::Kind::LocalShell) {
            assignment.spec.content = PaneContent::localShell();
            const auto directory = session->displayPath();
            if (directory) assignment.spec.workingDirectory = directory->toStdString();
        } else {
            assignment.spec.content = PaneContent::ssh(session->kind().target()->hostID);
        }
        workspace.assignments.push_back(std::move(assignment));
    }

    return workspace;
}

void GridController::restore(const PaneSpec& spec, const Uuid& cellID) {
    if (spec.content.kind() == PaneContent::Kind::LocalShell) {
        start(PaneKind::localShell(), cellID, spec.workingDirectory ? std::make_optional(QString::fromStdString(*spec.workingDirectory)) : std::nullopt);
    } else {
        const auto& hostID = spec.content.hostID();
        std::optional<SSHTarget> target;
        if (hostID && hostStore_) {
            if (auto resolved = hostStore_->target(*hostID, spec.workingDirectory); resolved.ok()) {
                target = resolved.value();
            }
        }
        if (!target) {
            // L'hôte a disparu du magasin, ou sa fiche ne produit plus de ligne de commande valide.
            orphans_[cellID] = spec;
            return;
        }
        start(PaneKind::ssh(std::move(*target)), cellID);
    }
    for (const auto& command : spec.startupCommands) {
        if (auto* session = sessions_.session(cellID)) session->sendLine(QString::fromStdString(command));
    }
}

void GridController::open(const Workspace& workspace) {
    sessions_.discardAll();
    orphans_.clear();

    workspace_ = workspace;
    layout_ = workspace.layout;
    zoomedCell_.reset();
    focusedCell_ = layout_.cells.empty() ? std::nullopt : std::make_optional(layout_.cells.front().id);

    for (const auto& cell : layout_.cells) {
        if (const auto spec = workspace.spec(cell.id)) restore(*spec, cell.id);
    }
    directoryTimer_.start();

    emit layoutChanged();
    emit focusChanged();
    emit zoomChanged();
    emit workspaceChanged();
    if (focusedCell_) {
        if (auto* session = sessions_.session(*focusedCell_)) session->focus();
    }
}

void GridController::adopt(const Workspace& workspace) {
    workspace_ = workspace;
    emit workspaceChanged();
}

void GridController::refreshDirectories() {
    for (const auto& [id, session] : sessions_.sessions()) session->refreshWorkingDirectory();
}

void GridController::shutdown() {
    directoryTimer_.stop();
    sessions_.discardAll();
}

void GridController::handleExit(const Uuid& cellID, std::optional<int> code) {
    auto* session = sessions_.session(cellID);
    if (!session || !session->kind().target()) return;
    const QString name = QString::fromStdString(session->kind().target()->displayName);

    // Sortie propre : l'utilisateur a tapé `exit` ou fermé la session côté serveur. On ne relance
    // pas dans son dos — seule une coupure justifie une reconnexion automatique.
    if (code && *code == 0) {
        notices_.post("Session " + name + " terminée", PaneNotices::Kind::Info, cellID);
        reconnectAttempts_.erase(cellID);
        return;
    }

    // Une session qui a tenu un moment avant de tomber part d'un compteur neuf : c'est une coupure
    // réseau, pas un serveur qui refuse obstinément la connexion.
    if (session->startedAt().secsTo(QDateTime::currentDateTime()) > successfulConnectionThresholdSeconds) {
        reconnectAttempts_.erase(cellID);
    }

    const auto attempts = reconnectAttempts_.find(cellID);
    if (attempts != reconnectAttempts_.end() && attempts->second >= maximumFailedAttempts) {
        notices_.post(
            name + " reste injoignable après " + QString::number(maximumFailedAttempts) + " tentatives",
            PaneNotices::Kind::Error, cellID, std::nullopt, PaneNotices::Action::ReconnectNow
        );
        reconnecting_.insert(cellID);
        reconnectAttempts_.erase(cellID);
        emit sessionsChanged();
        return;
    }
    scheduleReconnect(cellID, name);
}

void GridController::scheduleReconnect(const Uuid& cellID, const QString& name) {
    clearReconnect(cellID);

    const int attempt = reconnectAttempts_[cellID]++;
    const int delay = reconnectDelays[std::min<size_t>(
        static_cast<size_t>(attempt), std::size(reconnectDelays) - 1
    )];

    notices_.post(
        "Connexion à " + name + " perdue. Nouvelle tentative dans " + QString::number(delay) + " s",
        PaneNotices::Kind::Warning, cellID, std::nullopt, PaneNotices::Action::CancelReconnect
    );
    reconnecting_.insert(cellID);

    auto* timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this, cellID] { reconnectNow(cellID); });
    reconnectTimers_[cellID] = timer;
    timer->start(delay * 1000);

    emit sessionsChanged();
}

void GridController::clearReconnect(const Uuid& cellID) {
    const auto it = reconnectTimers_.find(cellID);
    if (it == reconnectTimers_.end()) return;
    it->second->stop();
    it->second->deleteLater();
    reconnectTimers_.erase(it);
}

void GridController::reconnectNow(const Uuid& cellID) {
    clearReconnect(cellID);
    reconnecting_.erase(cellID);

    auto* session = sessions_.session(cellID);
    if (!session || !session->kind().target()) return;
    const auto& target = *session->kind().target();
    const QString name = QString::fromStdString(target.displayName);

    // Retrouver le répertoire où la session travaillait, quand l'hôte nous l'a annoncé par OSC 7.
    // Le `cd` voyage dans la commande distante plutôt que d'être tapé après coup : il ne risque
    // donc pas d'atterrir dans une invite de mot de passe.
    std::optional<std::vector<std::string>> arguments;
    const auto& directory = session->reportedDirectory();
    if (directory && hostStore_) {
        if (auto resumed = hostStore_->target(target.hostID, directory->path); resumed.ok()) {
            arguments = resumed.value().arguments;
            notices_.post(
                "Reconnexion à " + name + ", retour dans " + QString::fromStdString(directory->path) + "…",
                PaneNotices::Kind::Info, cellID
            );
        }
    }
    if (!arguments) {
        notices_.post("Reconnexion à " + name + "…", PaneNotices::Kind::Info, cellID);
    }

    session->restart(std::move(arguments));
    emit sessionsChanged();
}

void GridController::cancelReconnect(const Uuid& cellID) {
    clearReconnect(cellID);
    reconnectAttempts_.erase(cellID);
    reconnecting_.erase(cellID);
    notices_.post("Reconnexion annulée", PaneNotices::Kind::Info, cellID);
    emit sessionsChanged();
}

void GridController::reconnectAllNow() {
    std::vector<Uuid> pending(reconnecting_.begin(), reconnecting_.end());
    for (const auto& cellID : pending) reconnectNow(cellID);
}

}  // namespace termix
