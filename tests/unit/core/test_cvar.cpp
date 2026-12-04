#include <doctest/doctest.h>

#include "core/CVar.h"
#include "core/Log.h"

#include <clocale>
#include <cmath>
#include <ostream> // doctest stringifies std::string_view via operator<<
#include <string>
#include <utility>
#include <vector>

using eng::CVar;
using eng::CVarFlags;
using eng::CVarRegistry;
using eng::CVarSource;

namespace {

// Captures log output for the lifetime of the object, then restores the default sink and level.
struct LogCapture {
    std::vector<std::pair<eng::log::Level, std::string>> lines;
    eng::log::Level previous = eng::log::level();

    LogCapture() {
        eng::log::setLevel(eng::log::Level::Trace);
        eng::log::setSink([this](eng::log::Level lvl, std::string_view msg) {
            lines.emplace_back(lvl, std::string(msg));
        });
    }
    ~LogCapture() {
        eng::log::setSink(nullptr);
        eng::log::setLevel(previous);
    }
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    [[nodiscard]] size_t warnings() const {
        size_t n = 0;
        for (const auto& [lvl, text] : lines) {
            if (lvl == eng::log::Level::Warn) {
                ++n;
            }
        }
        return n;
    }
};

} // namespace

TEST_SUITE("cvar") {
    TEST_CASE("register and read default") {
        CVarRegistry reg;
        CVar* a = reg.registerInt("r.Test.A", 3, "test int");
        REQUIRE(a != nullptr);
        CHECK(a->getInt() == 3);
        CHECK(a->source() == CVarSource::Default);
        CHECK(a->name() == "r.Test.A");
        CHECK(a->help() == "test int");
        CHECK(a->flags() == CVarFlags::None);
        CHECK(std::holds_alternative<int32_t>(a->value()));
    }

    TEST_CASE("lower priority source cannot override higher") {
        LogCapture log;
        CVarRegistry reg;
        CVar* a = reg.registerInt("r.Test.Prio", 3, "");
        CHECK(reg.set("r.Test.Prio", "5", CVarSource::Console));
        CHECK_FALSE(reg.set("r.Test.Prio", "7", CVarSource::ProjectIni));
        CHECK(a->getInt() == 5);
        CHECK(a->source() == CVarSource::Console);
        CHECK(log.warnings() >= 1);
    }

    TEST_CASE("equal or higher priority overrides") {
        CVarRegistry reg;
        CVar* a = reg.registerInt("r.Test.Higher", 3, "");
        CHECK(reg.set("r.Test.Higher", "5", CVarSource::Code));
        CHECK(reg.set("r.Test.Higher", "6", CVarSource::Code));
        CHECK(a->getInt() == 6);
        CHECK(reg.set("r.Test.Higher", "9", CVarSource::Console));
        CHECK(a->getInt() == 9);
        CHECK(a->source() == CVarSource::Console);
    }

    TEST_CASE("console beats code (Unreal order)") {
        CVarRegistry reg;
        CVar* a = reg.registerInt("r.Test.ConsoleWins", 3, "");
        CHECK(reg.set("r.Test.ConsoleWins", "5", CVarSource::Console));
        CHECK_FALSE(reg.set("r.Test.ConsoleWins", "9", CVarSource::Code));
        CHECK(a->getInt() == 5);
        CHECK(a->source() == CVarSource::Console);
    }

    TEST_CASE("int clamp to min/max") {
        LogCapture log;
        CVarRegistry reg;
        CVar* a = reg.registerInt("r.Test.Clamp", 1, "", CVarFlags::None, 0, 4);
        CHECK(reg.set("r.Test.Clamp", "10", CVarSource::Console));
        CHECK(a->getInt() == 4);
        CHECK(log.warnings() == 1);
        CHECK(reg.set("r.Test.Clamp", "-3", CVarSource::Console));
        CHECK(a->getInt() == 0);
    }

    TEST_CASE("float clamp to min/max") {
        CVarRegistry reg;
        CVar* f = reg.registerFloat("r.Test.FClamp", 0.5f, "", CVarFlags::None, 0.0f, 1.0f);
        CHECK(reg.set("r.Test.FClamp", "2.5", CVarSource::Console));
        CHECK(f->getFloat() == 1.0f);
    }

    TEST_CASE("default outside range is clamped at registration") {
        LogCapture log;
        CVarRegistry reg;
        CVar* a = reg.registerInt("r.Test.BadDefault", 99, "", CVarFlags::None, 0, 4);
        CHECK(a->getInt() == 4);
        CHECK(log.warnings() == 1);
    }

    TEST_CASE("parse failure rejected") {
        LogCapture log;
        CVarRegistry reg;
        CVar* a = reg.registerInt("r.Test.Parse", 3, "");
        CHECK_FALSE(reg.set("r.Test.Parse", "abc", CVarSource::Console));
        CHECK(a->getInt() == 3);
        CHECK(a->source() == CVarSource::Default);
        CHECK_FALSE(reg.set("r.Test.Parse", "5x", CVarSource::Console));
        CHECK_FALSE(reg.set("r.Test.Parse", "", CVarSource::Console));
        CHECK_FALSE(reg.set("r.Test.Parse", "1.5", CVarSource::Console));
        CHECK_FALSE(reg.set("r.Test.Parse", "99999999999", CVarSource::Console)); // > int32
        CHECK(a->getInt() == 3);
        CHECK(log.warnings() == 5);
        CHECK(reg.set("r.Test.Parse", " -12 ", CVarSource::Console)); // surrounding blanks trimmed
        CHECK(a->getInt() == -12);
        CHECK(reg.set("r.Test.Parse", "+7", CVarSource::Console));
        CHECK(a->getInt() == 7);
    }

    TEST_CASE("float parse is locale independent and rejects non-finite") {
        CVarRegistry reg;
        CVar* f = reg.registerFloat("r.Test.Float", 1.0f, "");

        // Turkish (and many other) locales use ',' as the decimal separator.
        const char* oldLocale = std::setlocale(LC_ALL, nullptr);
        const std::string saved = oldLocale ? oldLocale : "C";
        const bool switched = std::setlocale(LC_ALL, "Turkish") != nullptr ||
                              std::setlocale(LC_ALL, "tr_TR.UTF-8") != nullptr ||
                              std::setlocale(LC_ALL, "de_DE.UTF-8") != nullptr;
        CHECK(reg.set("r.Test.Float", "0.25", CVarSource::Console));
        CHECK(f->getFloat() == 0.25f);
        CHECK_FALSE(reg.set("r.Test.Float", "0,5", CVarSource::Console));
        std::setlocale(LC_ALL, saved.c_str());
        const std::string localeNote = std::string("non-C locale active during parse: ") + (switched ? "yes" : "no (none installed)");
        MESSAGE(localeNote);

        CHECK(reg.set("r.Test.Float", "1e-3", CVarSource::Console));
        CHECK(f->getFloat() == doctest::Approx(0.001f));
        CHECK(reg.set("r.Test.Float", "3", CVarSource::Console));
        CHECK(f->getFloat() == 3.0f);

        CHECK_FALSE(reg.set("r.Test.Float", "nan", CVarSource::Console));
        CHECK_FALSE(reg.set("r.Test.Float", "inf", CVarSource::Console));
        CHECK_FALSE(reg.set("r.Test.Float", "1e999", CVarSource::Console));
        CHECK_FALSE(reg.set("r.Test.Float", "0.5f", CVarSource::Console));
        CHECK(f->getFloat() == 3.0f);
    }

    TEST_CASE("bool parse accepts 0/1/true/false/on/off case-insensitively") {
        CVarRegistry reg;
        CVar* b = reg.registerBool("r.Test.Bool", false, "");
        const std::pair<const char*, bool> ok[] = {
            {"1", true}, {"0", false}, {"true", true}, {"FALSE", false},
            {"On", true}, {"off", false}, {"TRUE", true}, {"oFf", false},
        };
        for (const auto& [text, expected] : ok) {
            CAPTURE(text);
            CHECK(reg.set("r.Test.Bool", text, CVarSource::Console));
            CHECK(b->getBool() == expected);
        }
        CHECK_FALSE(reg.set("r.Test.Bool", "yes", CVarSource::Console));
        CHECK_FALSE(reg.set("r.Test.Bool", "2", CVarSource::Console));
        CHECK(b->getBool() == false);
    }

    TEST_CASE("string cvar stores raw value") {
        CVarRegistry reg;
        CVar* s = reg.registerString("r.Test.Str", "abc", "");
        CHECK(s->getString() == "abc");
        CHECK(reg.set("r.Test.Str", "C:\\Users\\Heros\\ç ğ ü", CVarSource::CommandLine));
        CHECK(s->getString() == "C:\\Users\\Heros\\ç ğ ü");
    }

    TEST_CASE("ReadOnly rejects non-Default/Code") {
        LogCapture log;
        CVarRegistry reg;
        CVar* r = reg.registerInt("r.Test.RO", 1, "", CVarFlags::ReadOnly);
        CHECK_FALSE(reg.set("r.Test.RO", "2", CVarSource::Console));
        CHECK_FALSE(reg.set("r.Test.RO", "2", CVarSource::CommandLine));
        CHECK_FALSE(reg.set("r.Test.RO", "2", CVarSource::UserIni));
        CHECK(r->getInt() == 1);
        CHECK(log.warnings() == 3);
        CHECK(reg.set("r.Test.RO", "3", CVarSource::Code));
        CHECK(r->getInt() == 3);
    }

    TEST_CASE("case-insensitive lookup") {
        CVarRegistry reg;
        CVar* q = reg.registerInt("r.Shadow.Quality", 2, "");
        CHECK(reg.find("r.Shadow.Quality") == q);
        CHECK(reg.find("R.SHADOW.QUALITY") == q); // 'I' must fold to 'i' regardless of locale
        CHECK(reg.find("r.shadow.quality") == q);
        CHECK(reg.find("r.Shadow.Qualit") == nullptr);
        CHECK(q->name() == "r.Shadow.Quality");
        CHECK(reg.set("R.SHADOW.QUALITY", "3", CVarSource::Console));
        CHECK(q->getInt() == 3);
        CHECK_FALSE(reg.set("r.Does.Not.Exist", "1", CVarSource::Console));
    }

    TEST_CASE("onChanged fires once per effective change, not on no-op") {
        CVarRegistry reg;
        CVar* a = reg.registerInt("r.Test.Changed", 3, "");
        std::vector<std::pair<std::string, int32_t>> events;
        const uint64_t id = reg.onChanged([&](const CVar& c) {
            events.emplace_back(std::string(c.name()), c.getInt());
        });

        CHECK(reg.set("r.Test.Changed", "4", CVarSource::Code));
        REQUIRE(events.size() == 1);
        CHECK(events[0].first == "r.Test.Changed");
        CHECK(events[0].second == 4);

        // Same value from an equal or higher source: accepted, source upgraded, no event.
        CHECK(reg.set("r.Test.Changed", "4", CVarSource::Code));
        CHECK(reg.set("r.Test.Changed", "4", CVarSource::Console));
        CHECK(a->source() == CVarSource::Console);
        CHECK(events.size() == 1);

        // Rejected sets produce no event.
        CHECK_FALSE(reg.set("r.Test.Changed", "abc", CVarSource::Console));
        CHECK_FALSE(reg.set("r.Test.Changed", "8", CVarSource::Code));
        CHECK(events.size() == 1);

        reg.removeListener(id);
        CHECK(reg.set("r.Test.Changed", "5", CVarSource::Console));
        CHECK(events.size() == 1);
    }

    TEST_CASE("duplicate register returns existing and warns") {
        LogCapture log;
        CVarRegistry reg;
        CVar* first = reg.registerInt("r.Test.Dup", 1, "first");
        CVar* second = reg.registerInt("R.TEST.DUP", 2, "second");
        CHECK(second == first);
        CHECK(first->getInt() == 1);
        CHECK(first->help() == "first");
        CHECK(log.warnings() == 1);

        // Same name, different type: cannot return a usable cvar.
        CHECK(reg.registerFloat("r.Test.Dup", 1.0f, "") == nullptr);
    }

    TEST_CASE("typed CVar::set rejects wrong value type") {
        CVarRegistry reg;
        CVar* a = reg.registerInt("r.Test.Typed", 1, "");
        CHECK_FALSE(a->set(eng::CVarValue{1.5f}, CVarSource::Code));
        CHECK_FALSE(a->set(eng::CVarValue{std::string("2")}, CVarSource::Code));
        CHECK(a->getInt() == 1);
        CHECK(a->set(eng::CVarValue{int32_t{2}}, CVarSource::Code));
        CHECK(a->getInt() == 2);
    }

    TEST_CASE("typed CVar::set notifies registry listeners") {
        CVarRegistry reg;
        CVar* a = reg.registerBool("r.Test.TypedNotify", false, "");
        int calls = 0;
        reg.onChanged([&](const CVar&) { ++calls; });
        CHECK(a->set(eng::CVarValue{true}, CVarSource::Code));
        CHECK(a->set(eng::CVarValue{true}, CVarSource::Code));
        CHECK(calls == 1);
    }

    TEST_CASE("forEach visits every cvar in name order") {
        CVarRegistry reg;
        reg.registerInt("r.B", 0, "");
        reg.registerInt("r.a", 0, "");
        reg.registerInt("r.C", 0, "");
        std::vector<std::string> names;
        reg.forEach([&](const CVar& c) { names.emplace_back(c.name()); });
        CHECK(names == std::vector<std::string>{"r.a", "r.B", "r.C"});
    }

    TEST_CASE("flags bitmask operators") {
        constexpr CVarFlags f = CVarFlags::ReadOnly | CVarFlags::Cheat;
        CHECK(eng::hasFlag(f, CVarFlags::ReadOnly));
        CHECK(eng::hasFlag(f, CVarFlags::Cheat));
        CHECK_FALSE(eng::hasFlag(f, CVarFlags::RequiresRestart));
        CHECK((f & CVarFlags::Cheat) == CVarFlags::Cheat);
        CVarFlags g = CVarFlags::None;
        g |= CVarFlags::RequiresPipelineRebuild;
        CHECK(static_cast<uint32_t>(g) == 4u);
    }

    // Plan F5 Task 2 (Global Constraints §8 priority, owner decision 2026-12-02, Unreal order): the platform ini
    // overrides the project defaults.
    TEST_CASE("PlatformIni outranks ProjectIni (Default < Scalability < ProjectIni < PlatformIni < UserIni)") {
        CVarRegistry reg;
        CVar* a = reg.registerInt("r.Test.IniOrder", 1, "");
        CHECK(reg.set("r.Test.IniOrder", "2", CVarSource::ProjectIni));
        CHECK(reg.set("r.Test.IniOrder", "3", CVarSource::PlatformIni));
        CHECK(a->getInt() == 3);
        CHECK(a->source() == CVarSource::PlatformIni);
        CHECK_FALSE(reg.set("r.Test.IniOrder", "4", CVarSource::ProjectIni));
        CHECK(a->getInt() == 3);
        CHECK(reg.set("r.Test.IniOrder", "5", CVarSource::UserIni));
        CHECK(a->getInt() == 5);
        CHECK(CVarSource::Default < CVarSource::Scalability);
        CHECK(CVarSource::Scalability < CVarSource::ProjectIni);
        CHECK(CVarSource::ProjectIni < CVarSource::PlatformIni);
        CHECK(CVarSource::PlatformIni < CVarSource::UserIni);
        CHECK(CVarSource::UserIni < CVarSource::CommandLine);
        CHECK(CVarSource::CommandLine < CVarSource::Code);
        CHECK(CVarSource::Code < CVarSource::Console);
    }

    TEST_CASE("setOrDefer before registration applies at registration, higher source wins") {
        CVarRegistry reg;
        CHECK(reg.setOrDefer("r.Test.Late", "5", CVarSource::UserIni, "user.ini:3"));
        CHECK(reg.setOrDefer("r.Test.Late", "4", CVarSource::ProjectIni, "DefaultEngine.ini:2")); // lower: kept 5
        CHECK(reg.setOrDefer("R.TEST.LATE", "6", CVarSource::UserIni, "user.ini:9"));            // equal: last wins
        CHECK(reg.setOrDefer("r.Test.Other", "1", CVarSource::ProjectIni, "a.ini:1"));
        CHECK_FALSE(reg.setOrDefer("", "1", CVarSource::ProjectIni));
        CHECK(reg.deferredNames() == std::vector<std::string>{"r.Test.Late (user.ini:9)", "r.Test.Other (a.ini:1)"});
        CVar* late = reg.registerInt("r.Test.Late", 1, "");
        REQUIRE(late != nullptr);
        CHECK(late->getInt() == 6);
        CHECK(late->source() == CVarSource::UserIni);
        CHECK(reg.deferredNames() == std::vector<std::string>{"r.Test.Other (a.ini:1)"});
        // a registered cvar: setOrDefer = set (false when rejected)
        CHECK(reg.setOrDefer("r.Test.Late", "7", CVarSource::Console));
        CHECK(late->getInt() == 7);
        CHECK_FALSE(reg.setOrDefer("r.Test.Late", "8", CVarSource::UserIni));
        CHECK_FALSE(reg.setOrDefer("r.Test.Late", "abc", CVarSource::Console));
        CHECK(late->getInt() == 7);
    }

    TEST_CASE("a deferred value the cvar rejects at registration keeps the default") {
        LogCapture log;
        CVarRegistry reg;
        CHECK(reg.setOrDefer("r.Test.LateBad", "notanumber", CVarSource::UserIni, "u.ini:1"));
        CVar* c = reg.registerInt("r.Test.LateBad", 2, "");
        CHECK(c->getInt() == 2);
        CHECK(c->source() == CVarSource::Default);
        CHECK(reg.deferredNames().empty());
        CHECK(log.warnings() >= 1);
    }

    TEST_CASE("a deferred value clamped at registration warns with its <file>:<line>") {
        LogCapture log;
        CVarRegistry reg;
        CHECK(reg.setOrDefer("r.Test.LateClamp", "999", CVarSource::UserIni, "Engine.ini:4"));
        CVar* c = reg.registerInt("r.Test.LateClamp", 8, "", CVarFlags::None, 1, 64);
        CHECK(c->getInt() == 64);
        CHECK(c->source() == CVarSource::UserIni);
        bool withOrigin = false;
        for (const auto& [lvl, text] : log.lines) {
            withOrigin = withOrigin || (lvl == eng::log::Level::Warn && text.find("Engine.ini:4") != std::string::npos &&
                                        text.find("clamped to 64") != std::string::npos);
        }
        CHECK(withOrigin);
    }

    TEST_CASE("RequiresRestart: before markStarted a set takes effect, after it the value waits as pending") {
        CVarRegistry reg;
        CVar* b = reg.registerString("r.Test.Backend", "", "", CVarFlags::RequiresRestart);
        CHECK(reg.set("r.Test.Backend", "vulkan", CVarSource::UserIni)); // from an ini at start: at once
        CHECK(b->getString() == "vulkan");
        CHECK_FALSE(b->pendingValue().has_value());
        int events = 0;
        reg.onChanged([&](const CVar&) { ++events; });
        reg.markStarted();
        CHECK(reg.set("r.Test.Backend", "d3d11", CVarSource::Console));
        CHECK(b->getString() == "vulkan");
        REQUIRE(b->pendingValue().has_value());
        CHECK(std::get<std::string>(*b->pendingValue()) == "d3d11");
        CHECK(events == 0);
        // setting the running value again clears the pending one
        CHECK(reg.set("r.Test.Backend", "vulkan", CVarSource::Console));
        CHECK_FALSE(b->pendingValue().has_value());
        // a cvar without the flag still changes at once after start
        CVar* n = reg.registerInt("r.Test.NotRestart", 1, "");
        CHECK(reg.set("r.Test.NotRestart", "2", CVarSource::Console));
        CHECK(n->getInt() == 2);
        CHECK_FALSE(n->pendingValue().has_value());
    }

    TEST_CASE("RequiresRestart set from an ini (setOrDefer) before markStarted takes effect at once") {
        CVarRegistry reg;
        CHECK(reg.setOrDefer("r.Test.BackendIni", "d3d11", CVarSource::UserIni, "Engine.ini:2"));
        CVar* b = reg.registerString("r.Test.BackendIni", "", "", CVarFlags::RequiresRestart);
        CHECK(b->getString() == "d3d11");
        CHECK_FALSE(b->pendingValue().has_value());
        reg.markStarted();
        CHECK(reg.setOrDefer("r.Test.BackendIni", "vulkan", CVarSource::UserIni, "Engine.ini:2"));
        CHECK(b->getString() == "d3d11");
        CHECK(b->pendingValue().has_value());
    }

    TEST_CASE("reset restores the default value and the Default source (a lower source can set it again)") {
        CVarRegistry reg;
        CVar* c = reg.registerInt("r.Test.Reset", 8, "", CVarFlags::None, 1, 16);
        int events = 0;
        reg.onChanged([&](const CVar&) { ++events; });
        CHECK(reg.set("r.Test.Reset", "16", CVarSource::Code));
        CHECK(events == 1);
        CHECK_FALSE(reg.set("r.Test.Reset", "2", CVarSource::CommandLine)); // Code outranks CommandLine
        CHECK(reg.reset("R.TEST.RESET"));
        CHECK(c->getInt() == 8);
        CHECK(c->source() == CVarSource::Default);
        CHECK(events == 2);
        CHECK(reg.reset("r.Test.Reset")); // already at the default: no listener call
        CHECK(events == 2);
        CHECK(reg.set("r.Test.Reset", "2", CVarSource::CommandLine));
        CHECK(c->getInt() == 2);
        CHECK_FALSE(reg.reset("r.Test.NotRegistered"));
        // A RequiresRestart cvar: the pending value and its source floor are cleared too.
        CVar* b = reg.registerString("r.Test.ResetRestart", "a", "", CVarFlags::RequiresRestart);
        reg.markStarted();
        CHECK(reg.set("r.Test.ResetRestart", "b", CVarSource::Console));
        REQUIRE(b->pendingValue().has_value());
        CHECK(reg.reset("r.Test.ResetRestart"));
        CHECK_FALSE(b->pendingValue().has_value());
        CHECK(reg.set("r.Test.ResetRestart", "a", CVarSource::UserIni));
    }

    TEST_CASE("reset keeps the running value of a RequiresRestart cvar after markStarted (the restart rule)") {
        CVarRegistry reg;
        CVar* b = reg.registerString("r.Test.ResetRunning", "a", "", CVarFlags::RequiresRestart);
        CHECK(reg.set("r.Test.ResetRunning", "b", CVarSource::CommandLine)); // before start: applies at once
        reg.markStarted();
        int events = 0;
        reg.onChanged([&](const CVar&) { ++events; });
        CHECK(reg.set("r.Test.ResetRunning", "c", CVarSource::Console));
        REQUIRE(b->pendingValue().has_value());
        CHECK(reg.reset("r.Test.ResetRunning"));
        CHECK(b->getString() == "b");             // the running value stays until the next start
        CHECK_FALSE(b->pendingValue().has_value()); // the pending value is cleared
        CHECK(b->source() == CVarSource::Default);  // the source floor is cleared
        CHECK(events == 0);
        // Every source can set it again; after start that is a pending value, as for set().
        CHECK(reg.set("r.Test.ResetRunning", "d", CVarSource::UserIni));
        CHECK(b->getString() == "b");
        REQUIRE(b->pendingValue().has_value());
        CHECK(std::get<std::string>(*b->pendingValue()) == "d");
    }

    TEST_CASE("global registry is a singleton") {
        CHECK(&CVarRegistry::get() == &CVarRegistry::get());
        CVar* g = CVarRegistry::get().registerInt("test.Global.Singleton", 7, "");
        CHECK(CVarRegistry::get().find("TEST.GLOBAL.SINGLETON") == g);
    }
}
