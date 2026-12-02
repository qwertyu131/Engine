// Plan F5 Task 2: the console grammar of Settings::execute (eng::settings::execute), one case per line of the grammar.
#include "SettingsTestEnv.h"

#include "settings/Console.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>

using namespace eng::settings;
using namespace eng::settings::test;
using eng::CVarSource;
using eng::ScalabilityGroup;

namespace {
bool has(const std::string& text, std::string_view what) { return text.find(what) != std::string::npos; }
} // namespace

TEST_SUITE("settings.console") {
    TEST_CASE("<name> shows name = value (source) [flags] - help") {
        TestRegistry t;
        CHECK(execute(*t.scal, "r.Test.Int") == "r.Test.Int = 1 (Default) [] - test int");
        CHECK(execute(*t.scal, "  R.TEST.INT  ") == "r.Test.Int = 1 (Default) [] - test int");
        CHECK(execute(*t.scal, "r.Test.ReadOnly") == "r.Test.ReadOnly = 0 (Default) [ReadOnly] - test read-only");
        const std::string b = execute(*t.scal, "r.RHI.PreferredBackend");
        CHECK(b.rfind("r.RHI.PreferredBackend =  (Default) [RequiresRestart] - ", 0) == 0);
    }

    TEST_CASE("<name> <value> sets it at Console") {
        TestRegistry t;
        CHECK(execute(*t.scal, "r.Test.Int 5") == "r.Test.Int = 5 (Console) [] - test int");
        CHECK(t.testInt->getInt() == 5);
        CHECK(t.testInt->source() == CVarSource::Console);
        CHECK(execute(*t.scal, "r.Test.Str two words") == "r.Test.Str = two words (Console) [] - test string");
        CHECK(has(execute(*t.scal, "r.Test.Int abc"), "rejected: r.Test.Int abc"));
        CHECK(t.testInt->getInt() == 5);
        CHECK(has(execute(*t.scal, "r.Test.ReadOnly 1"), "rejected"));
    }

    TEST_CASE("a RequiresRestart cvar after start: pending") {
        TestRegistry t;
        t.reg.markStarted();
        CHECK(execute(*t.scal, "r.RHI.PreferredBackend d3d11") == "pending: r.RHI.PreferredBackend=d3d11 (restart to apply)");
        CHECK(t.reg.find("r.RHI.PreferredBackend")->getString().empty());
        CHECK(execute(*t.scal, "pending") == "r.RHI.PreferredBackend=d3d11");
    }

    TEST_CASE("pending with nothing pending") {
        TestRegistry t;
        CHECK(execute(*t.scal, "pending") == "no pending restart values");
    }

    TEST_CASE("find <substring> lists the matching names, case-insensitive") {
        TestRegistry t;
        CHECK(execute(*t.scal, "find test.i") == "r.Test.Int");
        const std::string all = execute(*t.scal, "find R.TEST");
        CHECK(all == "r.Test.Int\nr.Test.ReadOnly\nr.Test.Str");
        CHECK(execute(*t.scal, "find no.such.thing") == "no cvar matches 'no.such.thing'");
        CHECK(has(execute(*t.scal, "find"), "find <substring>"));
    }

    TEST_CASE("sg <0..4> sets every group at Console") {
        TestRegistry t;
        CHECK(execute(*t.scal, "sg 1") == "sg: every group = 1");
        for (int g = 0; g < eng::kScalabilityGroupCount; ++g) {
            CHECK(t.scal->level(static_cast<ScalabilityGroup>(g)) == 1);
            CHECK(t.reg.find(std::string("sg.") + std::string(eng::scalabilityGroupName(static_cast<ScalabilityGroup>(g))))
                      ->source() == CVarSource::Console);
        }
        CHECK(execute(*t.scal, "sg 5") == "sg expects 0..4");
        CHECK(execute(*t.scal, "sg x") == "sg expects 0..4");
        CHECK(t.scal->level(ScalabilityGroup::Shadow) == 1);
    }

    TEST_CASE("help lists the grammar") {
        TestRegistry t;
        const std::string h = execute(*t.scal, "help");
        for (const char* line : {"<name>", "<name> <value>", "find <substring>", "sg <0..4>", "pending", "help"}) {
            CHECK_MESSAGE(has(h, line), line);
        }
    }

    TEST_CASE("an unknown name gives unknown cvar <name>; an empty line gives nothing") {
        TestRegistry t;
        CHECK(execute(*t.scal, "r.No.Such") == "unknown cvar r.No.Such");
        CHECK(execute(*t.scal, "r.No.Such 1") == "unknown cvar r.No.Such");
        CHECK(execute(*t.scal, "   ").empty());
        CHECK(t.reg.deferredNames().empty()); // the console never defers
    }
}
