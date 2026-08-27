#include "support/Paths.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <optional>
#include <string>

using namespace termix;

namespace {

/// Restaure une variable d'environnement à sa valeur d'avant le test, absence comprise.
struct EnvGuard {
    std::string name;
    std::optional<std::string> previous;

    explicit EnvGuard(std::string name_) : name(std::move(name_)) {
        if (const char* value = std::getenv(name.c_str())) previous = value;
    }

    ~EnvGuard() {
        if (previous) {
            setenv(name.c_str(), previous->c_str(), 1);
        } else {
            unsetenv(name.c_str());
        }
    }
};

}  // namespace

TEST_CASE("XDG_CONFIG_HOME l'emporte quand il est défini", "[Paths]") {
    EnvGuard guard("XDG_CONFIG_HOME");
    setenv("XDG_CONFIG_HOME", "/tmp/xdg-test", 1);
    REQUIRE(Paths::configDirectory() == "/tmp/xdg-test/termix");
}

TEST_CASE("Repli sur ~/.config en l'absence de XDG_CONFIG_HOME", "[Paths]") {
    EnvGuard xdgGuard("XDG_CONFIG_HOME");
    EnvGuard homeGuard("HOME");
    unsetenv("XDG_CONFIG_HOME");
    setenv("HOME", "/home/arthur", 1);
    REQUIRE(Paths::configDirectory() == "/home/arthur/.config/termix");
}

TEST_CASE("XDG_CONFIG_HOME vide est traité comme absent", "[Paths]") {
    EnvGuard xdgGuard("XDG_CONFIG_HOME");
    EnvGuard homeGuard("HOME");
    setenv("XDG_CONFIG_HOME", "", 1);
    setenv("HOME", "/home/arthur", 1);
    REQUIRE(Paths::configDirectory() == "/home/arthur/.config/termix");
}
