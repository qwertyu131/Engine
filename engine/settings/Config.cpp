// Ini layers and the user ini writer (plan F5 Task 2). See Config.h.
#include "Config.h"

#include "Ini.h"

#include "compat/FromChars.h"
#include "core/Log.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>

namespace eng::settings {

namespace fs = std::filesystem;

namespace {

std::string utf8(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

bool endsWithIgnoreCase(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) {
        return false;
    }
    for (size_t i = 0; i < suffix.size(); ++i) {
        const auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(s[s.size() - suffix.size() + i]) != lower(suffix[i])) {
            return false;
        }
    }
    return true;
}

// Reads a whole file. Error{2}: unreadable (incl. a directory) or larger than kMaxIniBytes.
Result<std::string> readIniFile(const fs::path& file) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) {
        return std::unexpected(Error{2, std::format("{}: cannot read (not a regular file)", utf8(file))});
    }
    const auto size = fs::file_size(file, ec);
    if (ec) {
        return std::unexpected(Error{2, std::format("{}: cannot read ({})", utf8(file), ec.message())});
    }
    if (size > kMaxIniBytes) {
        return std::unexpected(Error{2, std::format("{}: {} bytes, larger than the 1 MiB ini limit", utf8(file), size)});
    }
    std::ifstream f(file, std::ios::binary);
    if (!f) {
        return std::unexpected(Error{2, std::format("{}: cannot open", utf8(file))});
    }
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (f.bad()) {
        return std::unexpected(Error{2, std::format("{}: read error", utf8(file))});
    }
    return text;
}

// True when the stored numeric value differs from the requested text (CVar::set clamped it).
bool clamped(const CVar& c, std::string_view requested) {
    double want = 0.0;
    std::string_view t = requested;
    while (!t.empty() && (t.front() == ' ' || t.front() == '\t' || t.front() == '+')) {
        t.remove_prefix(1);
    }
    const auto [p, ec] = compat::fromChars(t.data(), t.data() + t.size(), want);
    if (ec != std::errc()) {
        return false;
    }
    if (const int32_t* i = std::get_if<int32_t>(&c.value())) {
        return double(*i) != want;
    }
    if (const float* f = std::get_if<float>(&c.value())) {
        return std::abs(double(*f) - want) > 1e-6 * std::max(1.0, std::abs(want));
    }
    return false;
}

// One ini file at `source` into `s`; the report gets its warnings. A whole-file parse error (NUL, bad UTF-8) is a
// warning, the file is not applied.
Result<void> applyFile(Scalability& s, const fs::path& file, CVarSource source, ConfigReport& report,
                       bool& rowsChanged) {
    auto text = readIniFile(file);
    if (!text) {
        return std::unexpected(text.error());
    }
    const std::string name = utf8(file);
    auto parsed = parseIni(*text, name);
    if (!parsed) {
        report.warnings.push_back(parsed.error().message);
        ENG_LOG_WARN("ini: {}", parsed.error().message);
        return {};
    }
    report.filesLoaded.push_back(name);
    for (const std::string& w : parsed->warnings) {
        report.warnings.push_back(w);
        ENG_LOG_WARN("ini: {}", w);
    }
    const bool scalabilityFile = endsWithIgnoreCase(utf8(file.filename()), "Scalability.ini");
    CVarRegistry& reg = s.registry();
    std::string skippedSection;
    for (const IniEntry& e : parsed->entries) {
        const std::string where = std::format("{}:{}", name, e.line);
        if (e.section == "SystemSettings") {
            CVar* c = reg.find(e.key);
            if (!reg.setOrDefer(e.key, e.value, source, where)) {
                const std::string w = std::format("{}: {}={} rejected{}", where, e.key, e.value,
                                                  c ? std::format(" (cvar {} set by {})", c->name(),
                                                                  cvarSourceName(c->source()))
                                                    : "");
                report.warnings.push_back(w);
                ENG_LOG_WARN("ini: {}", w);
            } else if (c && clamped(*c, e.value)) {
                const std::string w = std::format("{}: {}={} clamped to {}", where, e.key, e.value, valueText(c->value()));
                report.warnings.push_back(w);
                ENG_LOG_WARN("ini: {}", w);
            }
            continue;
        }
        const size_t at = e.section.find('@');
        if (scalabilityFile && at != std::string::npos) {
            const auto g = scalabilityGroupFromName(std::string_view(e.section).substr(0, at));
            int level = -1;
            const std::string_view lv = std::string_view(e.section).substr(at + 1);
            const auto [p, ec] = std::from_chars(lv.data(), lv.data() + lv.size(), level);
            if (!g || ec != std::errc() || p != lv.data() + lv.size() || level < 0 || level >= kScalabilityLevels) {
                const std::string w = std::format("{}: section [{}] is not <Group>@<0..4> (a scalability group of "
                                                  "Settings.h): ignored",
                                                  where, e.section);
                report.warnings.push_back(w);
                ENG_LOG_WARN("ini: {}", w);
                continue;
            }
            s.setRowEntry(*g, level, e.key, e.value);
            rowsChanged = true;
            continue;
        }
        if (skippedSection != e.section) {
            skippedSection = e.section;
            ENG_LOG_INFO("ini: {}: section [{}] skipped (only [SystemSettings]{} apply)", where, e.section,
                         scalabilityFile ? " and [<Group>@<level>]" : "");
        }
    }
    return {};
}

std::vector<fs::path> layerFiles(const fs::path& dir, std::string_view prefix) {
    std::vector<fs::path> out;
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(dir, ec)) {
        return out;
    }
    for (const fs::directory_entry& e : fs::directory_iterator(dir, ec)) {
        const std::string n = utf8(e.path().filename());
        if (n.size() > prefix.size() && n.compare(0, prefix.size(), prefix) == 0 && endsWithIgnoreCase(n, ".ini")) {
            out.push_back(e.path());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace

std::string valueText(const CVarValue& v) {
    if (const bool* b = std::get_if<bool>(&v)) {
        return *b ? "1" : "0";
    }
    if (const int32_t* i = std::get_if<int32_t>(&v)) {
        return std::to_string(*i);
    }
    if (const float* f = std::get_if<float>(&v)) {
        return std::format("{}", *f);
    }
    return std::get<std::string>(v);
}

Result<ConfigReport> loadConfig(Scalability& s, const ConfigPaths& paths) {
    ConfigReport report;
    bool rowsChanged = false;
    std::vector<std::pair<fs::path, CVarSource>> files;
    if (!paths.configDir.empty()) {
        for (const fs::path& f : layerFiles(paths.configDir, "Default")) {
            files.emplace_back(f, CVarSource::ProjectIni);
        }
        if (!paths.platform.empty()) {
            for (const fs::path& f : layerFiles(paths.configDir / fs::path(std::u8string(paths.platform.begin(),
                                                                                         paths.platform.end())),
                                                paths.platform)) {
                files.emplace_back(f, CVarSource::PlatformIni);
            }
        }
    }
    if (!paths.userDir.empty()) {
        std::error_code ec;
        const fs::path user = paths.userDir / "Engine.ini";
        if (fs::exists(user, ec)) {
            files.emplace_back(user, CVarSource::UserIni);
        }
    }
    for (const auto& [file, source] : files) {
        if (auto r = applyFile(s, file, source, report, rowsChanged); !r) {
            return std::unexpected(r.error());
        }
    }
    if (rowsChanged) {
        s.applyAll();
    }
    return report;
}

Result<ConfigReport> loadIni(Scalability& s, const fs::path& file, CVarSource source) {
    ConfigReport report;
    bool rowsChanged = false;
    if (auto r = applyFile(s, file, source, report, rowsChanged); !r) {
        return std::unexpected(r.error());
    }
    if (rowsChanged) {
        s.applyAll();
    }
    return report;
}

std::vector<std::string> pendingRestart(const CVarRegistry& reg) {
    std::vector<std::string> out;
    reg.forEach([&](const CVar& c) {
        if (c.pendingValue()) {
            out.push_back(std::string(c.name()) + "=" + valueText(*c.pendingValue()));
        }
    });
    return out;
}

Result<void> saveUserConfig(const CVarRegistry& reg, const fs::path& userDir) {
    std::string text = "; Written by the engine (Settings::saveUserConfig): user-ini cvars (UserIni / Console sources and "
                       "pending restart values).\n[SystemSettings]\n";
    reg.forEach([&](const CVar& c) { // name order (case-insensitive)
        if (c.pendingValue()) {
            text += std::string(c.name()) + "=" + valueText(*c.pendingValue()) + "\n";
        } else if (c.source() == CVarSource::UserIni || c.source() == CVarSource::Console) {
            text += std::string(c.name()) + "=" + valueText(c.value()) + "\n";
        }
    });
    std::error_code ec;
    fs::create_directories(userDir, ec);
    if (ec || !fs::is_directory(userDir, ec)) {
        return std::unexpected(Error{2, std::format("{}: cannot create the user config directory ({})", utf8(userDir),
                                                    ec ? ec.message() : "not a directory")});
    }
    const fs::path target = userDir / "Engine.ini";
    const fs::path tmp = userDir / "Engine.ini.tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) {
            return std::unexpected(Error{2, std::format("{}: cannot write", utf8(tmp))});
        }
        f.write(text.data(), static_cast<std::streamsize>(text.size()));
        f.close();
        if (!f) {
            fs::remove(tmp, ec);
            return std::unexpected(Error{2, std::format("{}: write error", utf8(tmp))});
        }
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove(tmp, ignored);
        return std::unexpected(Error{2, std::format("{}: cannot replace ({})", utf8(target), ec.message())});
    }
    return {};
}

} // namespace eng::settings
