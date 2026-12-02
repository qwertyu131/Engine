// Ini parser (plan F5 Task 2). See Ini.h.
#include "Ini.h"

#include <format>
#include <map>

namespace eng::settings {

namespace {

constexpr bool isBlank(char c) { return c == ' ' || c == '\t' || c == '\r'; }

std::string_view trim(std::string_view v) {
    while (!v.empty() && isBlank(v.front())) {
        v.remove_prefix(1);
    }
    while (!v.empty() && isBlank(v.back())) {
        v.remove_suffix(1);
    }
    return v;
}

// Byte offset of the first invalid UTF-8 sequence (RFC 3629: no overlongs, no surrogates, <= U+10FFFF), or npos.
size_t firstInvalidUtf8(std::string_view s) {
    const auto* p = reinterpret_cast<const unsigned char*>(s.data());
    const size_t n = s.size();
    size_t i = 0;
    while (i < n) {
        const unsigned char c = p[i];
        if (c < 0x80) {
            ++i;
            continue;
        }
        size_t len = 0;
        unsigned lo = 0x80, hi = 0xBF; // allowed range of the second byte
        if (c >= 0xC2 && c <= 0xDF) {
            len = 2;
        } else if (c == 0xE0) {
            len = 3, lo = 0xA0;
        } else if ((c >= 0xE1 && c <= 0xEC) || c == 0xEE || c == 0xEF) {
            len = 3;
        } else if (c == 0xED) {
            len = 3, hi = 0x9F;
        } else if (c == 0xF0) {
            len = 4, lo = 0x90;
        } else if (c >= 0xF1 && c <= 0xF3) {
            len = 4;
        } else if (c == 0xF4) {
            len = 4, hi = 0x8F;
        } else {
            return i;
        }
        if (i + len > n || p[i + 1] < lo || p[i + 1] > hi) {
            return i;
        }
        for (size_t k = 2; k < len; ++k) {
            if (p[i + k] < 0x80 || p[i + k] > 0xBF) {
                return i;
            }
        }
        i += len;
    }
    return std::string_view::npos;
}

uint32_t lineOf(std::string_view text, size_t offset) {
    uint32_t line = 1;
    for (size_t i = 0; i < offset && i < text.size(); ++i) {
        line += text[i] == '\n' ? 1u : 0u;
    }
    return line;
}

} // namespace

Result<IniFile> parseIni(std::string_view text, std::string_view fileName) {
    if (text.size() > kMaxIniBytes) {
        return std::unexpected(Error{2, std::format("{}: {} bytes, larger than the 1 MiB ini limit", fileName,
                                                    text.size())});
    }
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.remove_prefix(3);
    }
    if (const size_t nul = text.find('\0'); nul != std::string_view::npos) {
        return std::unexpected(Error{2, std::format("{}:{}: NUL byte (file not applied)", fileName, lineOf(text, nul))});
    }
    if (const size_t bad = firstInvalidUtf8(text); bad != std::string_view::npos) {
        return std::unexpected(
            Error{2, std::format("{}:{}: invalid UTF-8 at byte {} (file not applied)", fileName, lineOf(text, bad), bad)});
    }
    IniFile out;
    std::string section;
    bool inSection = false;     // false before the first section and after a malformed header
    bool skippingBadSection = false;
    std::map<std::string, uint32_t> seen; // "section\nkey" -> first line, for the duplicate warning
    uint32_t lineNo = 0;
    while (!text.empty() || lineNo == 0) {
        ++lineNo;
        const size_t nl = text.find('\n');
        const std::string_view raw = text.substr(0, nl);
        text = nl == std::string_view::npos ? std::string_view() : text.substr(nl + 1);
        if (raw.size() > kMaxIniLineBytes) {
            out.warnings.push_back(std::format("{}:{}: line of {} bytes is longer than {} bytes: ignored", fileName,
                                               lineNo, raw.size(), kMaxIniLineBytes));
            if (text.empty()) {
                break;
            }
            continue;
        }
        const std::string_view line = trim(raw);
        if (line.empty() || line.front() == ';' || line.front() == '#') {
            if (text.empty()) {
                break;
            }
            continue;
        }
        if (line.front() == '[') {
            if (line.back() != ']' || line.size() < 3) {
                out.warnings.push_back(std::format("{}:{}: unterminated section '{}': its lines are skipped", fileName,
                                                   lineNo, line));
                inSection = false;
                skippingBadSection = true;
            } else {
                section = std::string(trim(line.substr(1, line.size() - 2)));
                inSection = true;
                skippingBadSection = false;
            }
        } else if (!inSection) {
            if (!skippingBadSection) {
                out.warnings.push_back(std::format("{}:{}: '{}' outside a section: ignored", fileName, lineNo, line));
            }
        } else if (const size_t eq = line.find('='); eq == std::string_view::npos) {
            out.warnings.push_back(std::format("{}:{}: expected name=value (got '{}'): ignored", fileName, lineNo, line));
        } else {
            const std::string_view key = trim(line.substr(0, eq));
            if (key.empty()) {
                out.warnings.push_back(std::format("{}:{}: empty key: ignored", fileName, lineNo));
            } else {
                const auto [it, first] = seen.try_emplace(section + "\n" + std::string(key), lineNo);
                if (!first) {
                    out.warnings.push_back(std::format("{}:{}: duplicate key {} in [{}] (first at line {}): last wins",
                                                       fileName, lineNo, key, section, it->second));
                }
                out.entries.push_back(IniEntry{section, std::string(key), std::string(trim(line.substr(eq + 1))), lineNo});
            }
        }
        if (text.empty()) {
            break;
        }
    }
    return out;
}

} // namespace eng::settings
