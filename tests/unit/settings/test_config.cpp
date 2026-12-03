// Plan F5 Task 2: the ini layers (Global Constraints §8 priority and file -> source mapping), Review Focus 2 (layer and
// priority conflicts), a platform scalability override, the user ini writer and the byte-identity guard on the
// repository's Config/. Every test uses its own temp directories and its own registry.
#include "SettingsTestEnv.h"

#include "settings/Config.h"

#include <doctest/doctest.h>

#include <fstream>
#include <iterator>
#include <map>
#include <ostream>
#include <string>
#include <vector>

using namespace eng::settings;
using namespace eng::settings::test;
using eng::CVarSource;
using eng::ScalabilityGroup;

namespace {

std::string readAll(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

std::map<std::string, std::string> snapshot(const eng::CVarRegistry& reg) {
    std::map<std::string, std::string> out;
    reg.forEach([&](const eng::CVar& c) { out[std::string(c.name())] = valueText(c.value()); });
    return out;
}

} // namespace

TEST_SUITE("settings.config") {
    TEST_CASE("layer -> source: Default*.ini ProjectIni, <Platform>/<Platform>*.ini PlatformIni, Engine.ini UserIni") {
        TempDir cfg, user;
        writeFile(cfg.path / "DefaultEngine.ini", "[SystemSettings]\nr.Test.Int=2\nr.Test.Str=project\n");
        writeFile(cfg.path / "Windows" / "WindowsEngine.ini", "[SystemSettings]\nr.Test.Int=3\n");
        writeFile(cfg.path / "Linux" / "LinuxEngine.ini", "[SystemSettings]\nr.Test.Int=9\n"); // other platform: unread
        writeFile(user.path / "Engine.ini", "[SystemSettings]\nr.Shadow.MapResolution=1024\n");
        TestRegistry t;
        auto r = loadConfig(*t.scal, {cfg.path, "Windows", user.path});
        REQUIRE(r.has_value());
        REQUIRE(r->filesLoaded.size() == 3);
        CHECK(r->filesLoaded[0].find("DefaultEngine.ini") != std::string::npos);
        CHECK(r->filesLoaded[1].find("WindowsEngine.ini") != std::string::npos);
        CHECK(r->filesLoaded[2].find("Engine.ini") != std::string::npos);
        CHECK(t.testStr->getString() == "project");
        CHECK(t.testStr->source() == CVarSource::ProjectIni);
        // the platform ini overrides the project default (Unreal order, owner decision 2026-12-02)
        CHECK(t.testInt->getInt() == 3);
        CHECK(t.testInt->source() == CVarSource::PlatformIni);
        eng::CVar* res = t.reg.find("r.Shadow.MapResolution");
        CHECK(res->getInt() == 1024);
        CHECK(res->source() == CVarSource::UserIni);
    }

    TEST_CASE("the platform ini wins regardless of load order (sources, not order)") {
        TempDir cfg;
        writeFile(cfg.path / "Windows" / "WindowsEngine.ini", "[SystemSettings]\nr.Test.Int=3\n");
        TestRegistry t;
        REQUIRE(loadConfig(*t.scal, {cfg.path, "Windows", {}}).has_value());
        REQUIRE(loadIni(*t.scal, [&] {
            writeFile(cfg.path / "late" / "DefaultLate.ini", "[SystemSettings]\nr.Test.Int=2\n");
            return cfg.path / "late" / "DefaultLate.ini";
        }(), CVarSource::ProjectIni).has_value());
        CHECK(t.testInt->getInt() == 3);
    }

    TEST_CASE("empty configDir / userDir skip those layers; missing files are no error") {
        TempDir cfg, user;
        TestRegistry t;
        auto r = loadConfig(*t.scal, {{}, "Windows", {}});
        REQUIRE(r.has_value());
        CHECK(r->filesLoaded.empty());
        r = loadConfig(*t.scal, {cfg.path, "Windows", user.path});
        REQUIRE(r.has_value());
        CHECK(r->filesLoaded.empty());
    }

    TEST_CASE("Review Focus 2: a user-ini r.Shadow.MapResolution survives a later sg.ShadowQuality change") {
        TempDir user;
        writeFile(user.path / "Engine.ini", "[SystemSettings]\nr.Shadow.MapResolution=1024\n");
        TestRegistry t;
        REQUIRE(loadConfig(*t.scal, {{}, "Windows", user.path}).has_value());
        for (int level : {0, 4, 1}) {
            CHECK(t.scal->setLevel(ScalabilityGroup::Shadow, level, CVarSource::Console));
            CHECK(t.reg.find("r.Shadow.MapResolution")->getInt() == 1024);
        }
        CHECK(t.reg.find("r.Shadow.CascadeCount")->getInt() == 1); // the group still applies to the other cvars
    }

    TEST_CASE("Review Focus 2: a console value survives a reload of the ini layers") {
        TempDir user;
        writeFile(user.path / "Engine.ini", "[SystemSettings]\nr.Test.Int=4\n");
        TestRegistry t;
        REQUIRE(loadConfig(*t.scal, {{}, "Windows", user.path}).has_value());
        CHECK(t.testInt->getInt() == 4);
        CHECK(t.reg.set("r.Test.Int", "7", CVarSource::Console));
        auto r = loadConfig(*t.scal, {{}, "Windows", user.path});
        REQUIRE(r.has_value());
        CHECK(t.testInt->getInt() == 7);
        CHECK(t.testInt->source() == CVarSource::Console);
    }

    TEST_CASE("Review Focus 2: command-line sg.ShadowQuality=1 plus project-ini r.Shadow.CascadeCount=4 gives 4") {
        TempDir cfg;
        writeFile(cfg.path / "DefaultEngine.ini", "[SystemSettings]\nr.Shadow.CascadeCount=4\n");
        SUBCASE("ini first") {
            TestRegistry t;
            REQUIRE(loadConfig(*t.scal, {cfg.path, "Windows", {}}).has_value());
            CHECK(t.scal->setLevel(ScalabilityGroup::Shadow, 1, CVarSource::CommandLine));
            CHECK(t.reg.find("r.Shadow.CascadeCount")->getInt() == 4);
            CHECK(t.reg.find("r.Shadow.MapResolution")->getInt() == 1024); // row 1
        }
        SUBCASE("command line first") {
            TestRegistry t;
            CHECK(t.scal->setLevel(ScalabilityGroup::Shadow, 1, CVarSource::CommandLine));
            REQUIRE(loadConfig(*t.scal, {cfg.path, "Windows", {}}).has_value());
            CHECK(t.reg.find("r.Shadow.CascadeCount")->getInt() == 4);
            CHECK(t.scal->level(ScalabilityGroup::Shadow) == 1);
        }
    }

    TEST_CASE("Review Focus 2: a RequiresRestart cvar changed at run time keeps its value, is pending, is saved") {
        TempDir user;
        TestRegistry t;
        eng::CVar* b = t.reg.find("r.RHI.PreferredBackend");
        REQUIRE(b != nullptr);
        CHECK(eng::hasFlag(b->flags(), eng::CVarFlags::RequiresRestart));
        t.reg.markStarted();
        CHECK(t.reg.set("r.RHI.PreferredBackend", "d3d11", CVarSource::Console));
        CHECK(b->getString().empty());
        CHECK(pendingRestart(t.reg) == std::vector<std::string>{"r.RHI.PreferredBackend=d3d11"});
        REQUIRE(saveUserConfig(t.reg, user.path).has_value());
        const std::string text = readAll(user.path / "Engine.ini");
        CHECK(text.find("r.RHI.PreferredBackend=d3d11\n") != std::string::npos);
        // the next start loads it and takes it at once (before markStarted)
        TestRegistry next;
        REQUIRE(loadConfig(*next.scal, {{}, "Windows", user.path}).has_value());
        CHECK(next.reg.find("r.RHI.PreferredBackend")->getString() == "d3d11");
    }

    TEST_CASE("Review Focus 2: a pending RequiresRestart console value survives a reload of the ini layers") {
        SUBCASE("user ini repeats the running value") {
            TempDir user;
            writeFile(user.path / "Engine.ini", "[SystemSettings]\nr.RHI.PreferredBackend=vulkan\n");
            TestRegistry t;
            REQUIRE(loadConfig(*t.scal, {{}, "Windows", user.path}).has_value());
            eng::CVar* b = t.reg.find("r.RHI.PreferredBackend");
            REQUIRE(b != nullptr);
            CHECK(b->getString() == "vulkan");
            t.reg.markStarted();
            CHECK(t.reg.set("r.RHI.PreferredBackend", "d3d11", CVarSource::Console));
            REQUIRE(pendingRestart(t.reg) == std::vector<std::string>{"r.RHI.PreferredBackend=d3d11"});
            REQUIRE(loadConfig(*t.scal, {{}, "Windows", user.path}).has_value());
            CHECK(b->getString() == "vulkan");
            CHECK(b->source() == CVarSource::UserIni);
            CHECK(pendingRestart(t.reg) == std::vector<std::string>{"r.RHI.PreferredBackend=d3d11"});
            REQUIRE(saveUserConfig(t.reg, user.path).has_value());
            CHECK(readAll(user.path / "Engine.ini").find("r.RHI.PreferredBackend=d3d11\n") != std::string::npos);
        }
        SUBCASE("project ini gives another value") {
            TempDir cfg, user;
            writeFile(cfg.path / "DefaultEngine.ini", "[SystemSettings]\nr.RHI.PreferredBackend=vulkan\n");
            TestRegistry t;
            eng::CVar* b = t.reg.find("r.RHI.PreferredBackend");
            REQUIRE(b != nullptr);
            t.reg.markStarted(); // start value: the default
            CHECK(t.reg.set("r.RHI.PreferredBackend", "d3d11", CVarSource::Console));
            REQUIRE(pendingRestart(t.reg) == std::vector<std::string>{"r.RHI.PreferredBackend=d3d11"});
            REQUIRE(loadConfig(*t.scal, {cfg.path, "Windows", {}}).has_value());
            CHECK(b->getString().empty());
            CHECK(b->source() == CVarSource::Default);
            CHECK(pendingRestart(t.reg) == std::vector<std::string>{"r.RHI.PreferredBackend=d3d11"});
            CHECK_FALSE(t.reg.set("r.RHI.PreferredBackend", "vulkan", CVarSource::ProjectIni));
            CHECK(pendingRestart(t.reg) == std::vector<std::string>{"r.RHI.PreferredBackend=d3d11"});
            REQUIRE(saveUserConfig(t.reg, user.path).has_value());
            CHECK(readAll(user.path / "Engine.ini").find("r.RHI.PreferredBackend=d3d11\n") != std::string::npos);
        }
        SUBCASE("a source at least the pending one still replaces or clears it") {
            TestRegistry t;
            eng::CVar* b = t.reg.find("r.RHI.PreferredBackend");
            t.reg.markStarted();
            CHECK(t.reg.set("r.RHI.PreferredBackend", "d3d11", CVarSource::UserIni));
            CHECK(t.reg.set("r.RHI.PreferredBackend", "vulkan", CVarSource::Console));
            CHECK(pendingRestart(t.reg) == std::vector<std::string>{"r.RHI.PreferredBackend=vulkan"});
            CHECK_FALSE(t.reg.set("r.RHI.PreferredBackend", "", CVarSource::UserIni));
            CHECK(t.reg.set("r.RHI.PreferredBackend", "", CVarSource::Console)); // the running value
            CHECK(pendingRestart(t.reg).empty());
            CHECK(b->getString().empty());
            // the console choice stays the floor: a lower source cannot queue a new pending value
            CHECK_FALSE(t.reg.set("r.RHI.PreferredBackend", "d3d11", CVarSource::UserIni));
            CHECK(pendingRestart(t.reg).empty());
        }
    }

    TEST_CASE("a platform WindowsScalability.ini overrides [ShadowQuality@1] r.Shadow.MapResolution") {
        TempDir cfg;
        writeFile(cfg.path / "Windows" / "WindowsScalability.ini", "[ShadowQuality@1]\nr.Shadow.MapResolution=768\n");
        TestRegistry t;
        const ScalabilityRow before = t.scal->row(ScalabilityGroup::Shadow, 1);
        REQUIRE(loadConfig(*t.scal, {cfg.path, "Windows", {}}).has_value());
        const ScalabilityRow after = t.scal->row(ScalabilityGroup::Shadow, 1);
        REQUIRE(after.size() == before.size());
        for (size_t i = 0; i < after.size(); ++i) {
            CHECK(after[i].first == before[i].first);
            CHECK(after[i].second == (after[i].first == "r.Shadow.MapResolution" ? "768" : before[i].second));
        }
        CHECK(t.reg.find("r.Shadow.MapResolution")->getInt() == 2048); // level 3 untouched
        CHECK(t.scal->setLevel(ScalabilityGroup::Shadow, 1, CVarSource::Console));
        CHECK(t.reg.find("r.Shadow.MapResolution")->getInt() == 768);
        // the platform file's row applies at once when the group already is at that level
        TestRegistry u;
        CHECK(u.scal->setLevel(ScalabilityGroup::Shadow, 1, CVarSource::CommandLine));
        REQUIRE(loadConfig(*u.scal, {cfg.path, "Windows", {}}).has_value());
        CHECK(u.reg.find("r.Shadow.MapResolution")->getInt() == 768);
    }

    TEST_CASE("a scalability section in a non-Scalability ini, or a bad group / level, is a warning") {
        TempDir cfg;
        writeFile(cfg.path / "DefaultEngine.ini", "[ShadowQuality@1]\nr.Shadow.MapResolution=768\n");
        writeFile(cfg.path / "DefaultScalability.ini", "[NoSuchQuality@1]\nr.X=1\n[ShadowQuality@7]\nr.X=1\n");
        TestRegistry t;
        auto r = loadConfig(*t.scal, {cfg.path, "Windows", {}});
        REQUIRE(r.has_value());
        bool group = false, level = false;
        for (const std::string& w : r->warnings) {
            group = group || (w.find("DefaultScalability.ini:2") != std::string::npos);
            level = level || (w.find("DefaultScalability.ini:4") != std::string::npos);
        }
        CHECK(group);
        CHECK(level);
        CHECK(t.scal->row(ScalabilityGroup::Shadow, 1).size() == 6 + 2); // no override from DefaultEngine.ini
        for (const auto& [k, v] : t.scal->row(ScalabilityGroup::Shadow, 1)) {
            CHECK(v != "768");
        }
    }

    TEST_CASE("saveUserConfig round trip (UserIni + Console values, sorted), also under a non-ASCII spaced dir") {
        for (std::u8string_view leaf : {std::u8string_view(u8"plain"), std::u8string_view(u8"çıktı klasörü ğ")}) {
            TempDir user(leaf);
            TestRegistry t;
            CHECK(t.reg.set("r.Test.Str", "a value with spaces ç", CVarSource::Console));
            CHECK(t.reg.set("r.Test.Int", "6", CVarSource::UserIni));
            CHECK(t.reg.set("r.Shadow.Distance", "12.5", CVarSource::Console));
            CHECK(t.reg.set("sg.ShadowQuality", "1", CVarSource::Console));
            CHECK(t.reg.set("r.Shadow.MapResolution", "4096", CVarSource::CommandLine)); // not saved
            REQUIRE(saveUserConfig(t.reg, user.path).has_value());
            const std::string text = readAll(user.path / "Engine.ini");
            CHECK(text.find("[SystemSettings]\n") != std::string::npos);
            CHECK(text.find("r.Shadow.MapResolution") == std::string::npos);
            const size_t a = text.find("r.Shadow.Distance=12.5\n"), b = text.find("r.Test.Int=6\n"),
                         c = text.find("r.Test.Str=a value with spaces ç\n"), d = text.find("sg.ShadowQuality=1\n");
            REQUIRE(a != std::string::npos);
            REQUIRE(b != std::string::npos);
            REQUIRE(c != std::string::npos);
            REQUIRE(d != std::string::npos);
            CHECK(a < b);
            CHECK(b < c);
            CHECK(c < d);
            CHECK_FALSE(fs::exists(user.path / "Engine.ini.tmp"));

            TestRegistry fresh;
            auto r = loadConfig(*fresh.scal, {{}, "Windows", user.path});
            REQUIRE(r.has_value());
            CHECK(r->warnings.empty());
            CHECK(fresh.testStr->getString() == "a value with spaces ç");
            CHECK(fresh.testInt->getInt() == 6);
            CHECK(fresh.reg.find("r.Shadow.Distance")->getFloat() == doctest::Approx(12.5f));
            CHECK(fresh.reg.find("sg.ShadowQuality")->getInt() == 1);
            CHECK(fresh.reg.find("r.Shadow.MapResolution")->getInt() == 1024); // row 1 of the loaded sg level
            // a second save of the reloaded registry writes the same file
            TempDir again;
            REQUIRE(saveUserConfig(fresh.reg, again.path).has_value());
            CHECK(readAll(again.path / "Engine.ini") == text);
        }
    }

    TEST_CASE("an unwritable user dir is Error 2") {
        TempDir dir;
        writeFile(dir.path / "a_file", "x");
        TestRegistry t;
        CHECK(t.reg.set("r.Test.Int", "6", CVarSource::Console));
        auto r = saveUserConfig(t.reg, dir.path / "a_file" / "sub");
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
    }

    TEST_CASE("an existing file that cannot be read, or one over 1 MiB, is Error 2") {
        TempDir user, big;
        fs::create_directories(user.path / "Engine.ini"); // a directory where the file should be
        TestRegistry t;
        auto r = loadConfig(*t.scal, {{}, "Windows", user.path});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
        writeFile(big.path / "Engine.ini", std::string(size_t(1) << 20, ';') + "\n");
        r = loadConfig(*t.scal, {{}, "Windows", big.path});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
    }

    TEST_CASE("an sg.* value deferred before the scalability cvars register still applies its row") {
        eng::CVarRegistry reg;
        CHECK(reg.setOrDefer("sg.ShadowQuality", "0", CVarSource::UserIni, "Engine.ini:2"));
        Scalability scal(reg);
        CHECK(reg.find("sg.ShadowQuality")->getInt() == 0);
        CHECK_FALSE(reg.find("r.Shadow.Enable")->getBool());
        CHECK(reg.find("r.Shadow.Enable")->source() == CVarSource::Scalability);
        CHECK(reg.deferredNames().empty());
    }

    TEST_CASE("an unknown cvar in an ini is deferred and applied when it registers") {
        TempDir user;
        writeFile(user.path / "Engine.ini", "[SystemSettings]\nr.Later.Registered=5\n");
        TestRegistry t;
        REQUIRE(loadConfig(*t.scal, {{}, "Windows", user.path}).has_value());
        REQUIRE(t.reg.deferredNames().size() == 1);
        CHECK(t.reg.deferredNames()[0].find("Engine.ini:2)") != std::string::npos);
        eng::CVar* c = t.reg.registerInt("r.Later.Registered", 1, "");
        CHECK(c->getInt() == 5);
        CHECK(c->source() == CVarSource::UserIni);
    }

    TEST_CASE("byte-identity guard: loading the repository's Config/ changes no cvar value") {
        TestRegistry t;
        const auto before = snapshot(t.reg);
        auto r = loadConfig(*t.scal, {fs::path(ENG_TEST_CONFIG_DIR), "Windows", {}});
        REQUIRE(r.has_value());
        CHECK(r->warnings.empty());
        CHECK(r->filesLoaded.size() >= 3); // DefaultEngine.ini, DefaultScalability.ini, Windows/WindowsEngine.ini
        CHECK(snapshot(t.reg) == before);
        CHECK(t.reg.deferredNames().empty());
    }
}
