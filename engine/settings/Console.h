#pragma once
// The debug console grammar (plan F5 Task 2; the viewer's Console panel in Task 7). See Settings::execute in
// include/engine/Settings.h.
#include "Scalability.h"

#include <string>
#include <string_view>

namespace eng::settings {

std::string execute(Scalability& s, std::string_view line);

} // namespace eng::settings
