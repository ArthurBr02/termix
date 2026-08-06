#include "terminal/Pty.hpp"

#if defined(__linux__)
#include <pty.h>
#else
#include <util.h>
#endif

#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstring>

namespace termix {

Pty::Pty(QObject* parent) : QObject(parent) {}

Pty::~Pty() { terminate(); }

std::optional<std::string> Pty::spawn(
    const std::string& executable, const std::string& argv0, const std::vector<std::string>& arguments,
    const std::string& workingDirectory, const std::vector<std::string>& environment, int columns, int rows
) {
    if (isRunning()) return std::nullopt;

    struct winsize windowSize {};
    windowSize.ws_row = static_cast<unsigned short>(rows);
    windowSize.ws_col = static_cast<unsigned short>(columns);

    // Construits avant le `fork` : la mémoire du parent est copiée telle quelle dans l'enfant, ces
    // pointeurs y restent donc valides jusqu'à l'`execve`.
    std::vector<std::string> argvStorage;
    argvStorage.push_back(argv0);
    argvStorage.insert(argvStorage.end(), arguments.begin(), arguments.end());
    std::vector<char*> argv;
    argv.reserve(argvStorage.size() + 1);
    for (auto& entry : argvStorage) argv.push_back(entry.data());
    argv.push_back(nullptr);

    std::vector<char*> envp;
    envp.reserve(environment.size() + 1);
    for (const auto& entry : environment) envp.push_back(const_cast<char*>(entry.c_str()));
    envp.push_back(nullptr);

    int master = -1;
    const pid_t pid = forkpty(&master, nullptr, nullptr, &windowSize);
    if (pid < 0) {
        return std::string("forkpty a échoué : ") + std::strerror(errno);
    }

    if (pid == 0) {
        // Dans l'enfant : plus rien ne doit revenir à l'appelant, seuls `execve` et `_exit`
        // terminent cette branche.
        if (!workingDirectory.empty()) ::chdir(workingDirectory.c_str());
        ::execve(executable.c_str(), argv.data(), envp.data());
        _exit(127);
    }

    masterFD_ = master;
    childPID_ = pid;
    const int flags = fcntl(masterFD_, F_GETFL, 0);
    fcntl(masterFD_, F_SETFL, flags | O_NONBLOCK);

    readNotifier_ = std::make_unique<QSocketNotifier>(masterFD_, QSocketNotifier::Read, this);
    connect(readNotifier_.get(), &QSocketNotifier::activated, this, &Pty::handleReadable);

    return std::nullopt;
}

void Pty::resize(int columns, int rows) {
    if (!isRunning()) return;
    struct winsize windowSize {};
    windowSize.ws_row = static_cast<unsigned short>(rows);
    windowSize.ws_col = static_cast<unsigned short>(columns);
    ioctl(masterFD_, TIOCSWINSZ, &windowSize);
}

void Pty::write(std::string_view data) {
    if (!isRunning()) return;
    writeBuffer_.insert(writeBuffer_.end(), data.begin(), data.end());
    handleWritable();
}

void Pty::handleWritable() {
    while (!writeBuffer_.empty()) {
        const ssize_t written = ::write(masterFD_, writeBuffer_.data(), writeBuffer_.size());
        if (written > 0) {
            writeBuffer_.erase(writeBuffer_.begin(), writeBuffer_.begin() + written);
            continue;
        }
        if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            // Le PTY n'absorbe pas tout d'un coup : un grand collage s'écoule sur plusieurs tours
            // de boucle plutôt que de bloquer l'interface.
            if (!writeNotifier_) {
                writeNotifier_ = std::make_unique<QSocketNotifier>(masterFD_, QSocketNotifier::Write, this);
                connect(writeNotifier_.get(), &QSocketNotifier::activated, this, &Pty::handleWritable);
            }
            writeNotifier_->setEnabled(true);
            return;
        }
        if (written < 0 && errno == EINTR) continue;
        // Erreur irrécupérable : le tampon ne partira pas, mieux vaut l'abandonner que boucler.
        writeBuffer_.clear();
        return;
    }
    if (writeNotifier_) writeNotifier_->setEnabled(false);
}

void Pty::handleReadable() {
    char buffer[65536];
    const ssize_t n = ::read(masterFD_, buffer, sizeof(buffer));
    if (n > 0) {
        emit dataReceived(QByteArray(buffer, static_cast<int>(n)));
        return;
    }
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;

    // `n == 0` (EOF) ou une erreur définitive (`EIO` typique quand le côté esclave s'est refermé) :
    // le processus est mort, ou en passe de l'être.
    std::optional<int> exitCode;
    if (childPID_ > 0) {
        int status = 0;
        if (waitpid(childPID_, &status, 0) == childPID_ && WIFEXITED(status)) {
            exitCode = WEXITSTATUS(status);
        }
        childPID_ = -1;
    }
    closeMaster();
    emit finished(exitCode);
}

void Pty::terminate() {
    if (!isRunning()) return;
    if (readNotifier_) readNotifier_->setEnabled(false);
    if (writeNotifier_) writeNotifier_->setEnabled(false);

    if (childPID_ > 0) {
        ::kill(childPID_, SIGHUP);
        ::kill(childPID_, SIGKILL);
        int status = 0;
        waitpid(childPID_, &status, 0);
        childPID_ = -1;
    }
    closeMaster();
}

void Pty::closeMaster() {
    readNotifier_.reset();
    writeNotifier_.reset();
    if (masterFD_ >= 0) {
        ::close(masterFD_);
        masterFD_ = -1;
    }
    writeBuffer_.clear();
}

}  // namespace termix
