// shaderc: child processes and temp files (Process.h) on every host. Needs no shader tool, so this binary is never skipped.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "Process.h"

#include <filesystem>
#include <string>

namespace fs = std::filesystem;
using namespace eng::sc;

namespace {

fs::path helperExe() {
    return fromUtf8(ENG_TEST_PROCESS_HELPER);
}

} // namespace

TEST_SUITE("shaderc.process") {

TEST_CASE("runProcess: output, exit code, non-ASCII argument and cwd") {
    const TempDir tempDir;
    const auto r = runProcess(helperExe(), {"--echo", "a b", "\xC3\xBC\"q\"", "", "back\\slash\\", "$HOME *"}, tempDir.path());
    REQUIRE(r.has_value());
    CHECK(r->exitCode == 7); // --echo exits with 7
    CHECK(r->output == "a b\n\xC3\xBC\"q\"\n\nback\\slash\\\n$HOME *\n");

    const fs::path dir = tempDir.path() / fromUtf8("\xC3\xA7 \xC4\x9F");
    REQUIRE(fs::create_directory(dir));
    const auto cwd = runProcess(helperExe(), {"--cwd"}, dir);
    REQUIRE(cwd.has_value());
    CHECK(cwd->exitCode == 0);
    CHECK(fs::equivalent(fromUtf8(cwd->output), dir));
}

TEST_CASE("runProcess: a program that does not exist is an error, not exit code 127") {
    CHECK_FALSE(runProcess("does-not-exist-xyz", {}, ".").has_value());
}

TEST_CASE("runProcess: a working directory that does not exist is an error") {
    const TempDir tempDir;
    CHECK_FALSE(runProcess(helperExe(), {"--cwd"}, tempDir.path() / "absent").has_value());
}

TEST_CASE("runProcess: a relative program path is relative to the caller, not to cwd") {
    const TempDir tempDir;
    const fs::path relative = fs::relative(helperExe());
    REQUIRE(relative.is_relative());
    const auto r = runProcess(relative, {"--echo", "x"}, tempDir.path());
    REQUIRE_MESSAGE(r.has_value(), (r.has_value() ? std::string() : r.error()));
    CHECK(r->output == "x\n");
}

TEST_CASE("runProcess: stdout and stderr share one pipe and more than its buffer is read") {
    const auto r = runProcess(helperExe(), {"--streams", "50000"}, {});
    REQUIRE(r.has_value());
    CHECK(r->exitCode == 0);
    CHECK(r->output.size() == 400000);
    CHECK(r->output.find("err") != std::string::npos);
    CHECK(r->output.find("out") != std::string::npos);
}

#ifndef _WIN32
TEST_CASE("runProcess: a child ended by a signal has exit code 128 + signal") {
    const auto r = runProcess(helperExe(), {"--signal"}, {});
    REQUIRE(r.has_value());
    CHECK(r->exitCode == 128 + 9);
}
#endif

TEST_CASE("TempDir: two at once are different directories, both removed at the end") {
    fs::path a, b;
    {
        const TempDir first, second;
        a = first.path();
        b = second.path();
        CHECK(a != b);
        CHECK(fs::is_directory(a));
        REQUIRE(writeFile(b / "f.bin", "abc").has_value());
        const auto data = readFile(b / "f.bin");
        REQUIRE(data.has_value());
        CHECK(std::string(data->begin(), data->end()) == "abc");
    }
    CHECK_FALSE(fs::exists(a));
    CHECK_FALSE(fs::exists(b));
}

} // TEST_SUITE
