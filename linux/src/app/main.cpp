#include "terminal/TerminalSession.hpp"

#include <QApplication>
#include <QMainWindow>
#include <QObject>

#include <memory>

using termix::PaneKind;
using termix::TerminalSession;

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);

    QMainWindow window;
    window.resize(1000, 650);

    // `session` est un objet C++ ordinaire, sans parent Qt : `setCentralWidget` en fait un enfant
    // Qt de `window` pour l'affichage, et le laisser *aussi* détenu par `window` au sens `QObject`
    // ouvrirait une double destruction (l'ordre de destruction des enfants Qt n'est pas garanti).
    // Déclaré après `window`, il se détruit avant elle au retour de `main` — ordre C++ standard,
    // pas une hypothèse sur l'ordre interne de Qt.
    auto session = std::make_unique<TerminalSession>(PaneKind::localShell());
    window.setCentralWidget(session->widget());

    const auto updateTitle = [&window, &session] {
        window.setWindowTitle(QStringLiteral("Termix — ") + session->displayTitle());
    };
    QObject::connect(session.get(), &TerminalSession::titleChanged, &window, updateTitle);
    updateTitle();

    QObject::connect(session.get(), &TerminalSession::stateChanged, &window, [&session] {
        if (session->state() == TerminalSession::State::Exited) QApplication::quit();
    });

    window.show();
    session->start();
    session->focus();

    return QApplication::exec();
}
