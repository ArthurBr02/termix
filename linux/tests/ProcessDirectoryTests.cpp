#include "terminal/ProcessDirectory.hpp"

#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

using namespace termix;

TEST_CASE("Un pid invalide rend nullopt", "[ProcessDirectory]") {
    REQUIRE_FALSE(ProcessDirectory::current(0).has_value());
    REQUIRE_FALSE(ProcessDirectory::current(-1).has_value());
}

#ifdef __linux__
TEST_CASE("Le répertoire courant du processus courant se lit via /proc", "[ProcessDirectory]") {
    const auto directory = ProcessDirectory::current(getpid());
    REQUIRE(directory.has_value());
    REQUIRE_FALSE(directory->empty());
}
#endif
