#include <doctest/doctest.h>

#include "InstallPaths.h"

#include <filesystem>

TEST_SUITE("install_paths") {

TEST_CASE("InstallPaths: executable path exists and its file name is the test program") {
    const std::filesystem::path exe = eng::app::executablePath();
    INFO("executablePath: '" << exe.string() << "'");
    CHECK(std::filesystem::is_regular_file(exe));
    CHECK(exe.stem() == "engine_unit_tests");
    CHECK(exe.is_absolute());
#if !defined(_WIN32)
    CHECK(std::filesystem::canonical(exe) == exe); // links resolved: the install root is found from the real file
#endif
}

} // TEST_SUITE
