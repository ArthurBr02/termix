#include "support/ProcessRunner.hpp"

#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>

namespace termix::ProcessRunner {

std::string Output::outputText() const { return standardOutput.toStdString(); }

std::string Output::errorText() const {
    return QString::fromUtf8(standardError).trimmed().toStdString();
}

RunError RunError::launchFailed(std::string reason) { return RunError{Kind::LaunchFailed, std::move(reason)}; }

RunError RunError::timedOut() { return RunError{Kind::TimedOut, {}}; }

std::string RunError::message() const {
    switch (kind) {
        case Kind::LaunchFailed: return "lancement impossible : " + reason;
        case Kind::TimedOut: return "la commande n'a pas répondu à temps";
    }
    return {};
}

namespace {

/// Porte l'état d'une exécution et se détruit une fois le rappel émis. Un objet plutôt que des
/// captures partagées : le minuteur, le processus et le rappel doivent mourir ensemble.
class Run : public QObject {
public:
    Run(std::optional<QByteArray> input, int timeoutMs, Completion completion)
        : input_(std::move(input)), completion_(std::move(completion)) {
        process_.setParent(this);

        connect(&process_, &QProcess::readyReadStandardOutput, this, [this] {
            output_.standardOutput += process_.readAllStandardOutput();
        });
        connect(&process_, &QProcess::readyReadStandardError, this, [this] {
            output_.standardError += process_.readAllStandardError();
        });
        connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart) return;
            finish(fail(RunError::launchFailed(process_.errorString().toStdString())));
        });
        connect(&process_, &QProcess::finished, this, [this](int code) {
            output_.standardOutput += process_.readAllStandardOutput();
            output_.standardError += process_.readAllStandardError();
            output_.status = code;
            finish(output_);
        });

        timeout_.setSingleShot(true);
        connect(&timeout_, &QTimer::timeout, this, [this] {
            process_.terminate();
            QTimer::singleShot(killGraceMs, &process_, [this] { process_.kill(); });
            finish(fail(RunError::timedOut()));
        });
        timeout_.start(timeoutMs);
    }

    void start(const QString& executable, const QStringList& arguments) {
        process_.start(executable, arguments);
        if (input_) {
            process_.write(*input_);
        }
        // Toujours fermée, avec ou sans entrée : sans quoi un lecteur attendrait indéfiniment.
        process_.closeWriteChannel();
    }

private:
    void finish(Result<Output, RunError> result) {
        if (std::exchange(done_, true)) return;
        timeout_.stop();
        if (completion_) completion_(std::move(result));
        deleteLater();
    }

    QProcess process_;
    QTimer timeout_;
    Output output_;
    std::optional<QByteArray> input_;
    Completion completion_;
    bool done_ = false;
};

}  // namespace

void run(
    const std::string& executable,
    const std::vector<std::string>& arguments,
    std::optional<QByteArray> input,
    int timeoutMs,
    Completion completion
) {
    QStringList args;
    args.reserve(static_cast<qsizetype>(arguments.size()));
    for (const auto& argument : arguments) args << QString::fromStdString(argument);

    auto* execution = new Run(std::move(input), timeoutMs, std::move(completion));
    execution->start(QString::fromStdString(executable), args);
}

}  // namespace termix::ProcessRunner
