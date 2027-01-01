#include "GlslLoops.h"

#include <algorithm>
#include <optional>
#include <ranges>
#include <regex>
#include <sstream>
#include <string_view>

namespace eng::sc {
namespace {

struct Loop {
    size_t open = 0;  // line of `{`
    size_t close = 0; // line of `}`
    std::vector<size_t> breaks;
    bool left = false; // by a break, a continue, a return or a discard
};

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        lines.push_back(line);
    }
    return lines;
}

std::string_view stripped(std::string_view line) {
    const size_t at = line.find_first_not_of(' ');
    return at == std::string_view::npos ? std::string_view() : line.substr(at);
}

std::vector<Loop> findLoops(const std::vector<std::string>& lines) {
    struct Scope {
        std::optional<size_t> loop;
        bool isSwitch = false;
    };
    std::vector<Loop> loops;
    std::vector<Scope> scopes;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string_view s = stripped(lines[i]);
        if (s == "{") {
            const std::string_view head = i ? stripped(lines[i - 1]) : std::string_view();
            Scope scope;
            scope.isSwitch = head.starts_with("switch (");
            if (head == "do" || head.starts_with("for (") || head.starts_with("while (")) {
                scope.loop = loops.size();
                loops.push_back({.open = i, .breaks = {}});
            }
            scopes.push_back(scope);
        } else if (s.starts_with("}") && !scopes.empty()) {
            if (scopes.back().loop) {
                loops[*scopes.back().loop].close = i;
            }
            scopes.pop_back();
        } else if (s == "break;") {
            const auto inner = std::ranges::find_if(scopes.rbegin(), scopes.rend(),
                                                    [](const Scope& x) { return x.loop.has_value() || x.isSwitch; });
            if (inner != scopes.rend() && inner->loop) {
                loops[*inner->loop].breaks.push_back(i);
                loops[*inner->loop].left = true;
            }
        } else if (s == "continue;") {
            const auto inner = std::ranges::find_if(scopes.rbegin(), scopes.rend(),
                                                    [](const Scope& x) { return x.loop.has_value(); });
            if (inner != scopes.rend()) {
                loops[*inner->loop].left = true;
            }
        } else if (s.starts_with("return") || s == "discard;") {
            for (const Scope& x : scopes) {
                if (x.loop) {
                    loops[*x.loop].left = true;
                }
            }
        }
    }
    return loops;
}

} // namespace

std::string returnInsteadOfMainLoop(const std::string& glsl, const std::vector<std::string>& outputs) {
    const std::vector<std::string> lines = splitLines(glsl);
    const std::vector<Loop> loops = findLoops(lines);
    const auto main = std::ranges::find(lines, "void main()");
    const size_t mainAt = static_cast<size_t>(main - lines.begin());
    const auto writesOutput = [&](std::string_view s) {
        return std::ranges::any_of(outputs, [&](const std::string& o) { return s.starts_with(o + " = "); });
    };
    std::vector<std::string_view> after; // what follows the loop, without the brace of main
    // The loops of inlined helpers look the same, but main goes on after them.
    const auto loop = std::ranges::find_if(loops, [&](const Loop& l) {
        if (l.open <= mainAt || lines[l.open - 1] != "    do" || lines[l.close] != "    } while(false);") {
            return false;
        }
        after.clear();
        for (size_t i = l.close + 1; i < lines.size(); ++i) {
            if (const std::string_view s = stripped(lines[i]); !s.empty()) {
                after.push_back(s);
            }
        }
        if (after.empty() || after.back() != "}") {
            return false;
        }
        after.pop_back();
        return std::ranges::all_of(after, writesOutput);
    });
    if (main == lines.end() || loop == loops.end()) {
        return glsl;
    }

    std::string out;
    const auto put = [&](std::string_view line) { out.append(line).append("\n"); };
    const auto finish = [&](const std::string& indent) {
        for (const std::string_view s : after) {
            put(indent + std::string(s));
        }
    };
    for (size_t i = 0; i + 1 < loop->open; ++i) {
        put(lines[i]);
    }
    for (size_t i = loop->open + 1; i < loop->close; ++i) {
        const std::string line = lines[i].starts_with("    ") ? lines[i].substr(4) : lines[i];
        if (!std::ranges::contains(loop->breaks, i)) {
            put(line);
        } else if (i + 1 < loop->close) { // the last statement needs no return
            const std::string indent = line.substr(0, line.find_first_not_of(' '));
            finish(indent);
            put(indent + "return;");
        }
    }
    finish("    ");
    put("}");
    return out;
}

std::string withoutFinalContinues(const std::string& glsl) {
    const std::vector<std::string> lines = splitLines(glsl);
    const std::vector<Loop> loops = findLoops(lines);
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (stripped(lines[i]) != "continue;" || std::ranges::none_of(loops, [&](const Loop& l) { return l.close == i + 1; })) {
            out.append(lines[i]).append("\n");
        }
    }
    return out;
}

std::string implicitLevelInBrokenLoop(const std::string& glsl) {
    static const std::regex sample(R"(\btexture(?:Offset|Proj|ProjOffset)?\((\w+(?:\[[^\]]*\])?),)");
    const std::vector<std::string> lines = splitLines(glsl);
    for (const Loop& l : findLoops(lines)) {
        for (size_t i = l.open; l.left && i < l.close; ++i) {
            if (std::smatch m; std::regex_search(lines[i], m, sample)) {
                return m[1];
            }
        }
    }
    return {};
}

} // namespace eng::sc
