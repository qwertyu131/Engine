// The facade Settings methods of plan F5 Task 2 (include/engine/Settings.h): the engine-internal settings functions on
// the process-wide registry and its scalability table.
#include "Config.h"
#include "Console.h"
#include "Scalability.h"

#include <engine/Settings.h>

namespace eng {

Result<ConfigReport> Settings::loadConfig(const ConfigPaths& paths) {
    return settings::loadConfig(settings::globalScalability(), paths);
}

Result<ConfigReport> Settings::loadIni(const std::filesystem::path& file, CVarSource source) {
    return settings::loadIni(settings::globalScalability(), file, source);
}

Result<void> Settings::saveUserConfig(const std::filesystem::path& userDir) const {
    return settings::saveUserConfig(CVarRegistry::get(), userDir);
}

int Settings::scalability(ScalabilityGroup g) const { return settings::globalScalability().level(g); }

bool Settings::setScalability(ScalabilityGroup g, int level, CVarSource source) {
    return settings::globalScalability().setLevel(g, level, source);
}

void Settings::setAllScalability(int level, CVarSource source) { settings::globalScalability().setAll(level, source); }

std::vector<std::pair<std::string, std::string>> Settings::scalabilityRow(ScalabilityGroup g, int level) const {
    return settings::globalScalability().row(g, level);
}

std::vector<std::string> Settings::pendingRestart() const { return settings::pendingRestart(CVarRegistry::get()); }

std::string Settings::execute(std::string_view consoleLine) {
    return settings::execute(settings::globalScalability(), consoleLine);
}

} // namespace eng
