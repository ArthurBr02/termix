#include "support/PreferencesStore.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <random>

using namespace termix;
namespace fs = std::filesystem;

namespace {

fs::path temporaryDirectory() {
    std::random_device rd;
    return fs::temp_directory_path() / ("termix-tests-" + std::to_string(rd()) + "-" + std::to_string(rd()));
}

void write(const std::string& json, const fs::path& directory) {
    fs::create_directories(directory);
    std::ofstream file(directory / "preferences.json", std::ios::binary);
    file << json;
}

}  // namespace

TEST_CASE("Un fichier sans optionAsMeta garde le comportement Meta", "[PreferencesStore]") {
    const auto directory = temporaryDirectory();
    write(R"({ "dangerRules" : [], "schemaVersion" : 1 })", directory);

    PreferencesStore store{JsonStore(directory)};
    store.load();
    REQUIRE(store.optionAsMeta());

    fs::remove_all(directory);
}

TEST_CASE("Le comportement de la touche Option se relit", "[PreferencesStore]") {
    const auto directory = temporaryDirectory();

    PreferencesStore first{JsonStore(directory)};
    first.load();
    first.setOptionAsMeta(false);

    PreferencesStore second{JsonStore(directory)};
    second.load();
    REQUIRE_FALSE(second.optionAsMeta());

    fs::remove_all(directory);
}
