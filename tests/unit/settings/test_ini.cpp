// Plan F5 Task 2, Review Focus 1 (ini): hostile ini input gives a warning naming <file>:<line> (or, for a whole-file
// problem, Error{2}), never a crash or a silently wrong value. Fixtures: tests/assets/f05/bad (scripts/make_f05_assets.py);
// the 2 MiB file is written here into a temp directory.
#include "SettingsTestEnv.h"

#include "settings/Config.h"
#include "settings/Ini.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <ostream>
#include <string>
#include <vector>

using namespace eng::settings;
using namespace eng::settings::test;

namespace {

std::string readAll(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

bool anyContains(const std::vector<std::string>& lines, std::string_view a, std::string_view b = {}) {
    return std::any_of(lines.begin(), lines.end(), [&](const std::string& l) {
        return l.find(a) != std::string::npos && (b.empty() || l.find(b) != std::string::npos);
    });
}

eng::Result<IniFile> parseFixture(const char* name) {
    return parseIni(readAll(f05Assets() / "bad" / name), name);
}

// Loads a bad/ fixture as a UserIni layer into a fresh test registry.
struct Loaded {
    TestRegistry t;
    eng::Result<eng::ConfigReport> report;
    explicit Loaded(const char* name) : report(loadIni(*t.scal, f05Assets() / "bad" / name, eng::CVarSource::UserIni)) {}
};

} // namespace

TEST_SUITE("settings.ini") {
    TEST_CASE("UTF-8 BOM is stripped") {
        auto f = parseFixture("bom.ini");
        REQUIRE(f.has_value());
        REQUIRE(f->entries.size() == 1);
        CHECK(f->entries[0].section == "SystemSettings");
        CHECK(f->entries[0].key == "r.Test.Int");
        CHECK(f->entries[0].value == "4");
        CHECK(f->entries[0].line == 2);
        CHECK(f->warnings.empty());
        Loaded l("bom.ini");
        REQUIRE(l.report.has_value());
        CHECK(l.t.testInt->getInt() == 4);
        CHECK(l.t.testInt->source() == eng::CVarSource::UserIni);
    }

    TEST_CASE("CRLF line ends are accepted") {
        Loaded l("crlf.ini");
        REQUIRE(l.report.has_value());
        CHECK(l.t.testInt->getInt() == 5);
        CHECK(l.t.testStr->getString() == "crlf value"); // no trailing '\r'
        CHECK(l.report->warnings.empty());
    }

    TEST_CASE("a last line without newline is applied") {
        Loaded l("no_final_newline.ini");
        REQUIRE(l.report.has_value());
        CHECK(l.t.testInt->getInt() == 6);
    }

    TEST_CASE("a NUL byte rejects the whole file (Error 2 from parseIni; skipped with a warning by loadIni)") {
        auto f = parseFixture("nul_byte.ini");
        REQUIRE_FALSE(f.has_value());
        CHECK(f.error().exitCode == 2);
        CHECK(f.error().message.find("nul_byte.ini:2") != std::string::npos);
        CHECK(f.error().message.find("NUL byte") != std::string::npos);
        Loaded l("nul_byte.ini");
        REQUIRE(l.report.has_value());
        CHECK(anyContains(l.report->warnings, "nul_byte.ini:2", "NUL byte"));
        CHECK(l.t.testInt->getInt() == 1);
        CHECK(l.t.testInt->source() == eng::CVarSource::Default);
    }

    TEST_CASE("invalid UTF-8 rejects the whole file") {
        auto f = parseFixture("bad_utf8.ini");
        REQUIRE_FALSE(f.has_value());
        CHECK(f.error().exitCode == 2);
        CHECK(f.error().message.find("bad_utf8.ini:2") != std::string::npos);
        CHECK(f.error().message.find("invalid UTF-8") != std::string::npos);
        Loaded l("bad_utf8.ini");
        REQUIRE(l.report.has_value());
        CHECK(anyContains(l.report->warnings, "bad_utf8.ini:2", "invalid UTF-8"));
        CHECK(l.t.testStr->getString().empty());
    }

    TEST_CASE("an unterminated [section is a warning and its lines are skipped") {
        auto f = parseFixture("unterminated_section.ini");
        REQUIRE(f.has_value());
        CHECK(anyContains(f->warnings, "unterminated_section.ini:1", "unterminated section"));
        CHECK(f->entries.empty());
        Loaded l("unterminated_section.ini");
        CHECK(l.t.testInt->getInt() == 1);
    }

    TEST_CASE("a key without '=' is a warning; the next line still applies") {
        auto f = parseFixture("key_without_equals.ini");
        REQUIRE(f.has_value());
        CHECK(anyContains(f->warnings, "key_without_equals.ini:2", "expected name=value"));
        Loaded l("key_without_equals.ini");
        CHECK(l.t.testInt->getInt() == 1);
        CHECK(l.t.testStr->getString() == "after");
    }

    TEST_CASE("duplicate keys: last wins, with a warning") {
        auto f = parseFixture("duplicate_keys.ini");
        REQUIRE(f.has_value());
        CHECK(f->entries.size() == 2);
        CHECK(anyContains(f->warnings, "duplicate_keys.ini:3", "duplicate key r.Test.Int"));
        Loaded l("duplicate_keys.ini");
        CHECK(l.t.testInt->getInt() == 3);
    }

    TEST_CASE("an unknown cvar is deferred with its origin, the other lines apply") {
        Loaded l("unknown_cvar.ini");
        REQUIRE(l.report.has_value());
        CHECK(l.t.testInt->getInt() == 9);
        const auto names = l.t.reg.deferredNames();
        REQUIRE(names.size() == 1);
        CHECK(names[0].find("r.No.Such.CVar (") == 0);
        CHECK(names[0].find("unknown_cvar.ini:2)") != std::string::npos);
    }

    TEST_CASE("an out-of-range value is clamped with a warning") {
        Loaded l("out_of_range.ini");
        REQUIRE(l.report.has_value());
        CHECK(l.t.testInt->getInt() == 10);
        CHECK(anyContains(l.report->warnings, "out_of_range.ini:2", "clamped to 10"));
    }

    TEST_CASE("a ReadOnly cvar is rejected with a warning") {
        Loaded l("readonly.ini");
        REQUIRE(l.report.has_value());
        CHECK_FALSE(l.t.testReadOnly->getBool());
        CHECK(anyContains(l.report->warnings, "readonly.ini:2", "rejected"));
    }

    TEST_CASE("a 10 000-character line is a warning and ignored") {
        auto f = parseFixture("long_line.ini");
        REQUIRE(f.has_value());
        CHECK(anyContains(f->warnings, "long_line.ini:2", "4096"));
        Loaded l("long_line.ini");
        CHECK(l.t.testStr->getString().empty());
        CHECK(l.t.testInt->getInt() == 7);
    }

    TEST_CASE("a 2 MiB file is Error 2 (parseIni and loadIni)") {
        TempDir dir;
        std::string big = "[SystemSettings]\n";
        while (big.size() < 2u * 1024u * 1024u) {
            big += "; padding padding padding padding padding padding padding padding padding\n";
        }
        auto f = parseIni(big, "big.ini");
        REQUIRE_FALSE(f.has_value());
        CHECK(f.error().exitCode == 2);
        CHECK(f.error().message.find("1 MiB") != std::string::npos);
        writeFile(dir.path / "big.ini", big);
        TestRegistry t;
        auto r = loadIni(*t.scal, dir.path / "big.ini", eng::CVarSource::UserIni);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
        CHECK(r.error().message.find("big.ini") != std::string::npos);
    }

    TEST_CASE("comments, blank lines, other sections and spaces around '='") {
        auto f = parseIni("; c\n# c\n\n[Other]\nr.Test.Int=3\n[SystemSettings]\n  r.Test.Int  =  2  \n", "x.ini");
        REQUIRE(f.has_value());
        REQUIRE(f->entries.size() == 2);
        CHECK(f->entries[1].key == "r.Test.Int");
        CHECK(f->entries[1].value == "2");
        CHECK(f->entries[1].line == 7);
        TempDir dir;
        writeFile(dir.path / "x.ini", "[Other]\nr.Test.Int=3\n[SystemSettings]\nr.Test.Int = 2\n");
        TestRegistry t;
        REQUIRE(loadIni(*t.scal, dir.path / "x.ini", eng::CVarSource::UserIni).has_value());
        CHECK(t.testInt->getInt() == 2); // [Other] is skipped
    }

    TEST_CASE("a line outside any section and an empty key are warnings") {
        auto f = parseIni("r.Test.Int=3\n[SystemSettings]\n=4\n", "y.ini");
        REQUIRE(f.has_value());
        CHECK(f->entries.empty());
        CHECK(anyContains(f->warnings, "y.ini:1", "outside a section"));
        CHECK(anyContains(f->warnings, "y.ini:3", "empty key"));
    }

    TEST_CASE("a missing file is Error 2") {
        TestRegistry t;
        auto r = loadIni(*t.scal, f05Assets() / "bad" / "does_not_exist.ini", eng::CVarSource::UserIni);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
    }
}
