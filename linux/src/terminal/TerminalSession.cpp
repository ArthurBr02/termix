#include "terminal/TerminalSession.hpp"

#include "ssh/SSHCommandBuilder.hpp"
#include "terminal/ProcessDirectory.hpp"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QLocale>

#include <cstdlib>
#include <filesystem>
#include <pwd.h>
#include <unistd.h>

extern char** environ;

namespace termix {

TerminalSession::TerminalSession(PaneKind kind, QObject* parent)
    : QObject(parent), kind_(std::move(kind)), widget_(std::make_unique<TerminalWidget>()) {
    widget_->onUserInput = [this](std::string_view bytes) { return onUserInput ? onUserInput(bytes) : true; };

    connect(widget_.get(), &TerminalWidget::activated, this, [this] {
        if (onActivate) onActivate();
    });
    connect(widget_.get(), &TerminalWidget::titleChanged, this, [this](const QString& title) {
        reportedTitle_ = title;
        emit titleChanged();
    });
    connect(widget_.get(), &TerminalWidget::directoryChanged, this, [this](std::optional<HostDirectory> directory) {
        reportedDirectory_ = std::move(directory);
        emit directoryChanged();
    });
    connect(widget_.get(), &TerminalWidget::processExited, this, [this](std::optional<int> code) {
        state_ = State::Exited;
        exitCode_ = code;
        emit stateChanged();
        if (onExit) onExit(code);
    });
}

QString TerminalSession::displayTitle() const {
    switch (kind_.kind()) {
        case PaneKind::Kind::LocalShell: {
            if (workingDirectory_) return abbreviate(*workingDirectory_);
            if (reportedDirectory_) return abbreviate(QString::fromStdString(reportedDirectory_->path));
            if (!reportedTitle_.isEmpty()) return reportedTitle_;
            return QStringLiteral("shell");
        }
        case PaneKind::Kind::Ssh: {
            const auto& target = *kind_.target();
            const QString displayName = QString::fromStdString(target.displayName);
            if (!reportedDirectory_) return displayName;
            return displayName + " : " + abbreviate(QString::fromStdString(reportedDirectory_->path));
        }
    }
    return {};
}

std::optional<QString> TerminalSession::displayPath() const {
    switch (kind_.kind()) {
        case PaneKind::Kind::LocalShell:
            if (workingDirectory_) return workingDirectory_;
            if (reportedDirectory_) return QString::fromStdString(reportedDirectory_->path);
            return std::nullopt;
        case PaneKind::Kind::Ssh:
            if (reportedDirectory_) return QString::fromStdString(reportedDirectory_->path);
            return std::nullopt;
    }
    return std::nullopt;
}

void TerminalSession::start(std::optional<QString> directory) {
    if (state_ == State::Running) return;
    state_ = State::Running;
    exitCode_.reset();
    if (directory) startDirectory_ = directory;
    startedAt_ = QDateTime::currentDateTime();
    emit stateChanged();

    const QString home = homeDirectory();
    std::optional<std::string> error;

    switch (kind_.kind()) {
        case PaneKind::Kind::LocalShell: {
            const std::string shell = loginShell();
            // Le tiret devant argv[0] est ce qui fait un shell de connexion : sans lui, ni
            // `.zprofile`/`.profile` ni le PATH construit par le système ne sont chargés quand
            // l'app est lancée depuis un lanceur graphique.
            const std::string execName = "-" + std::filesystem::path(shell).filename().string();
            const QString startDirectory = startDirectory_.value_or(home);
            error = widget_->startProcess(shell, execName, {}, startDirectory.toStdString(), buildEnvironment());
            break;
        }
        case PaneKind::Kind::Ssh: {
            const auto& target = *kind_.target();
            const auto arguments = overrideArguments_.value_or(target.arguments);
            // `/usr/bin/ssh` et pas une bibliothèque : ssh-agent, FIDO et 2FA fonctionnent dès le
            // premier jour. Les options viennent de la fiche d'hôte, passées en clair sur la ligne
            // de commande — Termix ne déclare rien dans `~/.ssh/config`.
            error = widget_->startProcess(
                SSHCommandBuilder::executable, SSHCommandBuilder::executable, arguments, home.toStdString(),
                buildEnvironment()
            );
            overrideArguments_.reset();
            break;
        }
    }

    if (error) {
        qWarning("TerminalSession::start : %s", error->c_str());
        state_ = State::Exited;
        exitCode_.reset();
        emit stateChanged();
    }
}

void TerminalSession::terminate() {
    if (state_ != State::Running) return;
    widget_->terminateProcess();
}

void TerminalSession::restart(std::optional<std::vector<std::string>> arguments) {
    if (state_ != State::Exited) return;
    state_ = State::Idle;
    overrideArguments_ = std::move(arguments);
    start();
}

void TerminalSession::focus() { widget_->focusTerminal(); }

void TerminalSession::sendLine(const QString& text) { insertText(text + QChar('\r')); }

void TerminalSession::insertText(const QString& text) {
    const QByteArray bytes = text.toUtf8();
    widget_->forward(std::string_view(bytes.constData(), static_cast<size_t>(bytes.size())));
}

void TerminalSession::forward(std::string_view bytes) { widget_->forward(bytes); }

void TerminalSession::refreshWorkingDirectory() {
    if (state_ != State::Running || isRemote()) return;
    const auto path = ProcessDirectory::current(widget_->shellPID());
    const auto next = path ? std::make_optional(QString::fromStdString(*path)) : std::nullopt;
    if (next != workingDirectory_) {
        workingDirectory_ = next;
        emit titleChanged();
    }
}

// MARK: - Environnement

std::string TerminalSession::loginShell() {
    if (const char* shell = std::getenv("SHELL"); shell && *shell) return shell;
    // Lancé hors d'un shell de connexion, le processus n'hérite pas toujours de SHELL ; la fiche
    // utilisateur du système fait alors autorité.
    if (const struct passwd* entry = getpwuid(getuid()); entry && entry->pw_shell && *entry->pw_shell) {
        return entry->pw_shell;
    }
    return "/bin/bash";
}

std::vector<std::string> TerminalSession::buildEnvironment() {
    std::vector<std::string> result;
    bool hasLang = false;
    bool hasLcAll = false;

    for (char** entry = environ; *entry != nullptr; ++entry) {
        const std::string_view pair(*entry);
        // Hérité d'un terminal qui aurait lancé Termix : le laisser tromperait les scripts qui
        // s'en servent pour identifier leur session.
        if (pair.starts_with("TERM_SESSION_ID=")) continue;
        if (pair.starts_with("TERM=") || pair.starts_with("COLORTERM=") || pair.starts_with("TERM_PROGRAM=") ||
            pair.starts_with("TERM_PROGRAM_VERSION=")) {
            continue;
        }
        if (pair.starts_with("LANG=")) hasLang = true;
        if (pair.starts_with("LC_ALL=")) hasLcAll = true;
        result.emplace_back(pair);
    }

    result.push_back("TERM=xterm-256color");
    result.push_back("COLORTERM=truecolor");
    result.push_back("TERM_PROGRAM=Termix");
    result.push_back(std::string("TERM_PROGRAM_VERSION=") + TERMIX_VERSION);

    if (!hasLang && !hasLcAll) {
        // Sans locale UTF-8, les accents et les caractères de dessin de boîte cassent.
        const QString locale = QLocale::system().name();
        result.push_back("LANG=" + (locale.isEmpty() ? std::string("en_US.UTF-8") : locale.toStdString() + ".UTF-8"));
    }

    return result;
}

QString TerminalSession::homeDirectory() {
    if (const char* home = std::getenv("HOME"); home && *home) return QString::fromUtf8(home);
    if (const struct passwd* entry = getpwuid(getuid()); entry && entry->pw_dir) {
        return QString::fromUtf8(entry->pw_dir);
    }
    return QDir::homePath();
}

QString TerminalSession::abbreviate(const QString& path) {
    const QString home = homeDirectory();
    if (path == home) return QStringLiteral("~");
    return QFileInfo(path).fileName();
}

}  // namespace termix
