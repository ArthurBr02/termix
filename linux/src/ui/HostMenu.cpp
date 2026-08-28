#include "ui/HostMenu.hpp"

#include "ssh/HostStore.hpp"

#include <QMenu>

namespace termix::HostMenu {

namespace {

void addHosts(QMenu& menu, const std::vector<TermixHost>& hosts, const std::function<void(const Uuid&)>& select) {
    for (const auto& host : hosts) {
        const Uuid id = host.id;
        auto* action = menu.addAction(QString::fromStdString(host.name), [select, id] { select(id); });
        action->setToolTip(QString::fromStdString(host.subtitle()));
    }
}

}  // namespace

void fill(QMenu& menu, const HostStore& store, std::function<void(const Uuid&)> select) {
    const auto categories = store.categories();
    if (categories.empty()) {
        addHosts(menu, store.hosts(), select);
        return;
    }

    for (const auto& category : categories) {
        auto* submenu = menu.addMenu(QString::fromStdString(category));
        addHosts(*submenu, store.hostsIn(category), select);
    }

    const auto loose = store.hostsIn(std::nullopt);
    if (loose.empty()) return;
    menu.addSeparator();
    addHosts(menu, loose, select);
}

}  // namespace termix::HostMenu
