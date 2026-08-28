#include "support/SleepWatcher.hpp"

#include <QDBusConnection>

namespace termix {

SleepWatcher::SleepWatcher(QObject* parent) : QObject(parent) {
    auto bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) return;

    // `PrepareForSleep(true)` annonce l'endormissement, `false` le réveil. Seul le second nous
    // intéresse : c'est là que le réseau revient.
    available_ = bus.connect(
        QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("PrepareForSleep"), this,
        SLOT(handlePrepareForSleep(bool))
    );
}

void SleepWatcher::handlePrepareForSleep(bool goingToSleep) {
    if (!goingToSleep) emit wokeUp();
}

}  // namespace termix
