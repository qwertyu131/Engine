#pragma once
// JSON pointer templates (plan F16 Task 1; KHR_interactivity "JSON Pointer Template Parsing").
//   "/nodes/[index]/scale"  integer parameter "index"      "/nodes/{node}/scale"  reference parameter "node"
//   "[[", "]]", "{{", "}}" in a literal segment stand for one bracket.
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace eng::interactivity {

struct PointerTemplate {
    struct Parameter {
        std::string id;     // input value socket id (~0 / ~1 decoded)
        bool isRef = false; // {id}: ref socket; [id]: int socket
        size_t begin = 0;   // byte range of the segment in `text`, brackets included
        size_t end = 0;
    };
    // One path segment. A literal is the text of the effective pointer: doubled brackets are single, ~0 / ~1 are still
    // escaped (as scene::resolvePointer reads them).
    struct Segment {
        std::string literal;
        int32_t parameter = -1; // index into `parameters`, -1 = literal
    };
    std::string text;
    std::vector<Segment> segments; // empty for the pointer "" (the whole document)
    std::vector<Parameter> parameters;
};

// The error text says which rule the template breaks (without a JSON path).
std::expected<PointerTemplate, std::string> parsePointerTemplate(std::string_view text);

// RFC 6901 syntax: empty or starting with '/', every '~' followed by '0' or '1'.
bool isJsonPointer(std::string_view text);

} // namespace eng::interactivity
