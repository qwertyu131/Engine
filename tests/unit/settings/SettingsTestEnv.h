#pragma once
// Helpers of settings_unit_tests (plan F5 Task 2): a temp directory per test, file writing, and a registry with the
// test cvars of tests/assets/f05/bad (r.Test.Int int 0..10 default 1, r.Test.Str string, r.Test.ReadOnly bool ReadOnly)
// plus the settings cvars (eng::settings::Scalability). Each test builds its own registry: cvar sources are sticky, so
// tests on the process-wide registry would leak into each other.
#include "settings/Scalability.h"

#include <engine/CVar.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>

namespace eng::settings::test {

namespace fs = std::filesystem;

inline fs::path f05Assets() { return fs::path(ENG_TEST_F05_ASSETS); }

struct TempDir {
    fs::path path;
    explicit TempDir(std::u8string_view leaf = u8"") {
        static std::atomic<int> counter{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() /
               ("eng-settings-" + std::to_string(stamp) + "-" + std::to_string(counter.fetch_add(1)));
        if (!leaf.empty()) {
            path /= fs::path(leaf);
        }
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
};

inline void writeFile(const fs::path& p, std::string_view bytes) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

struct TestRegistry {
    CVarRegistry reg;
    CVar* testInt = reg.registerInt("r.Test.Int", 1, "test int", CVarFlags::None, 0, 10);
    CVar* testStr = reg.registerString("r.Test.Str", "", "test string");
    CVar* testReadOnly = reg.registerBool("r.Test.ReadOnly", false, "test read-only", CVarFlags::ReadOnly);
    std::unique_ptr<Scalability> scal = std::make_unique<Scalability>(reg);
};

} // namespace eng::settings::test
