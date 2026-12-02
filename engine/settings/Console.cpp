// Console grammar (plan F5 Task 2). See Settings::execute in include/engine/Settings.h.
#include "Console.h"

#include "Config.h"

#include <format>

namespace eng::settings {

namespace {

std::string_view trim(std::string_view v) {
    while (!v.empty() && (v.front() == ' ' || v.front() == '\t' || v.front() == '\r' || v.front() == '\n')) {
        v.remove_prefix(1);
    }
    while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r' || v.back() == '\n')) {
        v.remove_suffix(1);
    }
    return v;
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return out;
}

std::string flagsText(CVarFlags f) {
    std::string out;
    const std::pair<CVarFlags, const char*> names[] = {{CVarFlags::ReadOnly, "ReadOnly"},
                                                        {CVarFlags::RequiresRestart, "RequiresRestart"},
                                                        {CVarFlags::RequiresPipelineRebuild, "RequiresPipelineRebuild"},
                                                        {CVarFlags::Cheat, "Cheat"}};
    for (const auto& [flag, name] : names) {
        if (hasFlag(f, flag)) {
            out += (out.empty() ? "" : ", ") + std::string(name);
        }
    }
    return "[" + out + "]";
}

std::string describe(const CVar& c) {
    std::string s = std::format("{} = {} ({}) {} - {}", c.name(), valueText(c.value()), cvarSourceName(c.source()),
                                flagsText(c.flags()), c.help());
    if (c.pendingValue()) {
        s += std::format(" (pending restart: {})", valueText(*c.pendingValue()));
    }
    return s;
}

constexpr std::string_view kHelp = "console commands:\n"
                                   "  <name>            show a cvar: name = value (source) [flags] - help\n"
                                   "  <name> <value>    set a cvar (Console source)\n"
                                   "  find <substring>  list the cvar names containing it\n"
                                   "  sg <0..4>         set every scalability group\n"
                                   "  pending           list the values waiting for a restart\n"
                                   "  help              this list";

} // namespace

std::string execute(Scalability& s, std::string_view line) {
    line = trim(line);
    if (line.empty()) {
        return {};
    }
    const size_t sp = line.find_first_of(" \t");
    const std::string_view head = line.substr(0, sp);
    const std::string_view rest = sp == std::string_view::npos ? std::string_view() : trim(line.substr(sp + 1));
    CVarRegistry& reg = s.registry();
    const std::string cmd = lower(head);
    if (cmd == "help") {
        return std::string(kHelp);
    }
    if (cmd == "pending") {
        const std::vector<std::string> p = pendingRestart(reg);
        if (p.empty()) {
            return "no pending restart values";
        }
        std::string out;
        for (const std::string& l : p) {
            out += (out.empty() ? "" : "\n") + l;
        }
        return out;
    }
    if (cmd == "find") {
        if (rest.empty()) {
            return "usage: find <substring>";
        }
        const std::string needle = lower(rest);
        std::string out;
        reg.forEach([&](const CVar& c) {
            if (lower(c.name()).find(needle) != std::string::npos) {
                out += (out.empty() ? "" : "\n") + std::string(c.name());
            }
        });
        return out.empty() ? std::format("no cvar matches '{}'", rest) : out;
    }
    if (cmd == "sg") {
        if (rest.size() != 1 || rest[0] < '0' || rest[0] > '4') {
            return "sg expects 0..4";
        }
        const int level = rest[0] - '0';
        s.setAll(level, CVarSource::Console);
        return std::format("sg: every group = {}", level);
    }
    CVar* c = reg.find(head);
    if (!c) {
        return std::format("unknown cvar {}", head);
    }
    if (rest.empty()) {
        return describe(*c);
    }
    if (!reg.set(head, rest, CVarSource::Console)) {
        return std::format("rejected: {} {} ({})", c->name(), rest, describe(*c));
    }
    if (c->pendingValue()) {
        return std::format("pending: {}={} (restart to apply)", c->name(), valueText(*c->pendingValue()));
    }
    return describe(*c);
}

} // namespace eng::settings
