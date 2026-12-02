#pragma once
// Ini layers (plan F5 Task 2, spec §8): which file gives which CVarSource, deferred sets, the user ini writer. The
// facade Settings (include/engine/Settings.h) calls these with the global registry; the tests with their own.
//   <configDir>/Default*.ini                  ProjectIni (sorted by name)
//   <configDir>/<platform>/<platform>*.ini    PlatformIni (sorted by name)
//   <userDir>/Engine.ini                      UserIni
// In every file [SystemSettings] "name=value" lines are cvar sets (CVarRegistry::setOrDefer, origin "<file>:<line>");
// in a file whose name ends in "Scalability.ini", [<Group>@<n>] lines replace row entries (then every group's row is
// applied again). Other sections are skipped with an info log line. A value a registered cvar rejects (type, a higher
// source, ReadOnly) or clamps is a warning naming <file>:<line>.
#include "Scalability.h"

#include "core/Result.h"

#include <engine/Settings.h>

#include <filesystem>

namespace eng::settings {

Result<ConfigReport> loadConfig(Scalability& s, const ConfigPaths& paths);
Result<ConfigReport> loadIni(Scalability& s, const std::filesystem::path& file, CVarSource source);
Result<void> saveUserConfig(const CVarRegistry& reg, const std::filesystem::path& userDir);
std::vector<std::string> pendingRestart(const CVarRegistry& reg); // "name=value", sorted by name

// The text form of a value as an ini / the console writes it: bool 0 / 1, int, float (shortest round trip), string.
std::string valueText(const CVarValue& v);

} // namespace eng::settings
