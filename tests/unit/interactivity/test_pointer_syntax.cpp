// JSON pointer templates (plan F16 Task 1): the examples of KHR_interactivity "JSON Pointer Template Parsing".
#include "interactivity/Pointer.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace eng::interactivity;

TEST_SUITE("interactivity.pointer") {

TEST_CASE("pointer.syntax: valid templates and their parameters") {
    struct Row {
        const char* text;
        std::vector<std::string> parameters; // "int <id>" / "ref <id>"
        std::vector<std::string> literals;   // "*" for a parameter
    };
    const Row rows[] = {
        {"/myProperty", {}, {"myProperty"}},
        {"/nodes/0/scale", {}, {"nodes", "0", "scale"}},
        {"/nodes/[index]/scale", {"int index"}, {"nodes", "*", "scale"}},
        {"/nodes/{index}/scale", {"ref index"}, {"nodes", "*", "scale"}},
        {"/nodes/[index]/extras/{{index}}", {"int index"}, {"nodes", "*", "extras", "{index}"}},
        {"/nodes/{index}/extras/[[index]]", {"ref index"}, {"nodes", "*", "extras", "[index]"}},
        {"/nodes/{~0~0index~0~0}/rotation", {"ref ~~index~~"}, {"nodes", "*", "rotation"}},
        {"/nodes/[my~1index]/scale", {"int my/index"}, {"nodes", "*", "scale"}},
        // Not in the specification's list.
        {"/nodes/{N}/weights/[W]", {"ref N", "int W"}, {"nodes", "*", "weights", "*"}},
        {"/a/[~01]", {"int ~1"}, {"a", "*"}},
        {"/a[[[[b/~0~1", {}, {"a[[b", "~0~1"}},
        {"", {}, {}},
        {"/", {}, {""}},
        {"/a/", {}, {"a", ""}},
    };
    for (const Row& row : rows) {
        CAPTURE(row.text);
        const auto t = parsePointerTemplate(row.text);
        REQUIRE_MESSAGE(t.has_value(), (t ? std::string() : t.error()));
        CHECK(t->text == row.text);
        std::vector<std::string> parameters;
        for (const PointerTemplate::Parameter& p : t->parameters) {
            parameters.push_back((p.isRef ? "ref " : "int ") + p.id);
            const std::string_view range = std::string_view(t->text).substr(p.begin, p.end - p.begin);
            CHECK(range.front() == (p.isRef ? '{' : '['));
            CHECK(range.back() == (p.isRef ? '}' : ']'));
        }
        CHECK(parameters == row.parameters);
        std::vector<std::string> literals;
        for (const PointerTemplate::Segment& s : t->segments) {
            literals.push_back(s.parameter < 0 ? s.literal : "*");
        }
        CHECK(literals == row.literals);
    }
}

TEST_CASE("pointer.syntax: invalid templates") {
    for (const char* text : {
             "/nodes/{index}/extras/~2", "/nodes/[index]/weights/[index]", "/nodes/{index}/weights/[index]",
             "/nodes/[/scale", "/nodes/{/scale", "/nodes/[]/scale", "/nodes/{}/scale", "/nodes/[index/scale",
             "/nodes/{index/scale", "/nodes/[i[ndex]/scale", "/nodes/[i{ndex]/scale", "/nodes/{i[ndex}/scale",
             "/nodes/{i{ndex}/scale", "/nodes/[i]ndex]/scale", "/nodes/[i}ndex]/scale", "/nodes/{i]ndex}/scale",
             "/nodes/{i}ndex}/scale", "/nodes/0/extras/[[i[ndex]]", "/nodes/0/extras/{{i{ndex}}",
             "/nodes/0/extras/[[index]", "/nodes/0/extras/{{index}",
             // Not in the specification's list.
             "nodes/0/scale", "/nodes/~", "/nodes/a]", "/nodes/[a}", "/nodes/[[[a]"}) {
        CAPTURE(text);
        const auto t = parsePointerTemplate(text);
        REQUIRE_FALSE(t.has_value());
        CHECK_FALSE(t.error().empty());
    }
}

} // TEST_SUITE
