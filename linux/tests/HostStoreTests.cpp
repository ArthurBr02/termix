#include "ssh/HostStore.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <random>
#include <string>
#include <vector>

using namespace termix;
namespace fs = std::filesystem;

namespace {

fs::path temporaryDirectory() {
    std::random_device rd;
    return fs::temp_directory_path() / ("termix-tests-" + std::to_string(rd()) + "-" + std::to_string(rd()));
}

TermixHost makeHost(std::string name, std::string hostName, std::optional<std::string> category = std::nullopt) {
    TermixHost host;
    host.name = std::move(name);
    host.hostName = std::move(hostName);
    host.category = std::move(category);
    return host;
}

HostStore makeStore(const fs::path& directory, const std::vector<TermixHost>& hosts) {
    HostStore store{JsonStore(directory)};
    store.load();
    for (const auto& host : hosts) (void)store.save(host);
    return store;
}

std::vector<std::string> names(const std::vector<TermixHost>& hosts) {
    std::vector<std::string> result;
    for (const auto& host : hosts) result.push_back(host.name);
    return result;
}

}  // namespace

TEST_CASE("Les catégories se déduisent des hôtes, dédupliquées et triées", "[HostStore]") {
    const auto directory = temporaryDirectory();
    auto store = makeStore(directory, {
        makeHost("b", "b.example", "Perso"),
        makeHost("a", "a.example", "Acme"),
        makeHost("c", "c.example", "Acme"),
        makeHost("d", "d.example"),
    });

    REQUIRE(store.categories() == std::vector<std::string>{"Acme", "Perso"});
    REQUIRE(names(store.hostsIn("Acme")) == std::vector<std::string>{"a", "c"});
    REQUIRE(names(store.hostsIn(std::nullopt)) == std::vector<std::string>{"d"});
    fs::remove_all(directory);
}

TEST_CASE("Une catégorie vide ou en blanc n'existe pas", "[HostStore]") {
    const auto directory = temporaryDirectory();
    auto store = makeStore(directory, {
        makeHost("a", "a.example", ""),
        makeHost("b", "b.example", "   "),
    });

    REQUIRE(store.categories().empty());

    // La saisie est rognée à l'enregistrement ; le blanc pur vaut « aucune ».
    store.setCategory("  Acme  ", store.hosts()[0].id);
    store.setCategory("   ", store.hosts()[1].id);
    REQUIRE(store.categories() == std::vector<std::string>{"Acme"});
    fs::remove_all(directory);
}

TEST_CASE("Renommer une catégorie déplace tous ses hôtes, et eux seuls", "[HostStore]") {
    const auto directory = temporaryDirectory();
    auto store = makeStore(directory, {
        makeHost("a", "a.example", "Acme"),
        makeHost("b", "b.example", "Acme"),
        makeHost("c", "c.example", "Perso"),
    });

    store.renameCategory("Acme", "Acme SA");
    REQUIRE(store.categories() == std::vector<std::string>{"Acme SA", "Perso"});
    REQUIRE(names(store.hostsIn("Acme SA")) == std::vector<std::string>{"a", "b"});
    REQUIRE(names(store.hostsIn("Perso")) == std::vector<std::string>{"c"});
    fs::remove_all(directory);
}

TEST_CASE("Dissoudre une catégorie ne supprime aucun hôte", "[HostStore]") {
    const auto directory = temporaryDirectory();
    auto store = makeStore(directory, {
        makeHost("a", "a.example", "Acme"),
        makeHost("b", "b.example", "Acme"),
        makeHost("c", "c.example", "Perso"),
    });

    store.clearCategory("Acme");
    REQUIRE(store.hosts().size() == 3);
    REQUIRE(store.categories() == std::vector<std::string>{"Perso"});
    REQUIRE(names(store.hostsIn(std::nullopt)) == std::vector<std::string>{"a", "b"});
    fs::remove_all(directory);
}

TEST_CASE("La dernière catégorie quittée disparaît d'elle-même", "[HostStore]") {
    const auto directory = temporaryDirectory();
    auto store = makeStore(directory, {makeHost("a", "a.example", "Acme")});

    store.setCategory(std::nullopt, store.hosts()[0].id);
    REQUIRE(store.categories().empty());
    REQUIRE(store.hosts().size() == 1);
    fs::remove_all(directory);
}

TEST_CASE("La catégorie survit à un aller-retour sur disque", "[HostStore]") {
    const auto directory = temporaryDirectory();

    HostStore first{JsonStore(directory)};
    first.load();
    (void)first.save(makeHost("a", "a.example", "Acme"));

    HostStore second{JsonStore(directory)};
    second.load();
    REQUIRE(second.categories() == std::vector<std::string>{"Acme"});
    fs::remove_all(directory);
}
