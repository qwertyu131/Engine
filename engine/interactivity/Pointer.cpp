#include "interactivity/Pointer.h"

#include <algorithm>
#include <format>
#include <unordered_set>

namespace eng::interactivity {

namespace {

bool isBracket(char c) {
    return c == '[' || c == ']' || c == '{' || c == '}';
}

// "~1" -> "/", then "~0" -> "~" (the order matters: "~01" is "~1").
std::string decodeEscapes(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '~') { // isJsonPointer: a '0' or '1' follows
            out.push_back(s[++i] == '1' ? '/' : '~');
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

} // namespace

bool isJsonPointer(std::string_view text) {
    if (!text.empty() && text.front() != '/') {
        return false;
    }
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '~' && (i + 1 == text.size() || (text[i + 1] != '0' && text[i + 1] != '1'))) {
            return false;
        }
    }
    return true;
}

std::expected<PointerTemplate, std::string> parsePointerTemplate(std::string_view text) {
    if (!isJsonPointer(text)) {
        return std::unexpected(std::format("'{}' is not a JSON pointer (RFC 6901)", text));
    }
    PointerTemplate t;
    t.text = text;
    const auto bad = [&](std::string_view segment, std::string_view why) {
        return std::unexpected(std::format("pointer template '{}': segment '{}' {}", text, segment, why));
    };
    std::unordered_set<std::string> ids;
    size_t begin = 1;
    while (begin <= text.size() && !text.empty()) {
        const size_t end = std::min(text.find('/', begin), text.size());
        const std::string_view s = text.substr(begin, end - begin);
        const bool opens = !s.empty() && (s[0] == '[' || s[0] == '{');
        if (opens && (s.size() == 1 || s[1] != s[0])) {
            // A parameter: one bracket pair around at least one character, no other bracket.
            const bool isRef = s[0] == '{';
            const std::string_view id = s.substr(1, s.size() < 2 ? 0 : s.size() - 2);
            if (s.back() != (isRef ? '}' : ']') || id.empty() || std::any_of(id.begin(), id.end(), isBracket)) {
                return bad(s, "is not a template parameter ([id] or {id} without other brackets)");
            }
            PointerTemplate::Parameter p{decodeEscapes(id), isRef, begin, end};
            if (!ids.insert(p.id).second) {
                return bad(s, "uses a parameter id twice");
            }
            t.segments.push_back({{}, static_cast<int32_t>(t.parameters.size())});
            t.parameters.push_back(std::move(p));
        } else {
            std::string literal;
            for (size_t i = 0; i < s.size();) {
                size_t run = 1;
                if (isBracket(s[i])) {
                    while (i + run < s.size() && s[i + run] == s[i]) {
                        ++run;
                    }
                    if (run % 2 != 0) {
                        return bad(s, "has a bracket that is not doubled");
                    }
                    literal.append(run / 2, s[i]);
                } else {
                    literal.push_back(s[i]);
                }
                i += run;
            }
            t.segments.push_back({std::move(literal), -1});
        }
        begin = end + 1;
    }
    return t;
}

} // namespace eng::interactivity
