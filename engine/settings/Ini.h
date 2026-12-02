#pragma once
// Ini parser of the settings layers (plan F5 Task 2, spec §8). Pure text -> entries; engine/settings/Config.cpp decides
// what a section means. See include/engine/Settings.h for the grammar.
//
// Whole-file errors (Error{2}, nothing returned): larger than kMaxIniBytes (1 MiB), a NUL byte, invalid UTF-8 (each
// message names <file> and, for NUL / UTF-8, the line). Everything else is a warning "<file>:<line>: <what>" and the
// line is ignored: a line over kMaxIniLineBytes, an unterminated "[section", a "key" without '=', an empty key, a line
// outside any section. A UTF-8 BOM is stripped; CRLF and a missing final newline are accepted. Duplicate keys in a
// section are all returned (the caller applies them in order: last wins) with a warning on the repeat.
#include "core/Result.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace eng::settings {

inline constexpr size_t kMaxIniBytes = size_t(1) << 20;
inline constexpr size_t kMaxIniLineBytes = 4096;

struct IniEntry {
    std::string section, key, value;
    uint32_t line = 0;
};
struct IniFile {
    std::vector<IniEntry> entries;
    std::vector<std::string> warnings;
};

Result<IniFile> parseIni(std::string_view text, std::string_view fileName);

} // namespace eng::settings
