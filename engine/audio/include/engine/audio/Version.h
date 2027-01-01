#pragma once
// The version of the audio library's public headers (plan F17), separate from the renderer's (engine/Version.h). The rule is the
// same one: MAJOR = a declaration was removed or changed, MINOR = declarations were only added, PATCH = no declaration differs.
// Before 1.0.0 a MINOR step may also change a declaration.
#include <string_view>

#define ENG_AUDIO_VERSION_MAJOR 0
#define ENG_AUDIO_VERSION_MINOR 12
#define ENG_AUDIO_VERSION_PATCH 0

namespace eng::audio {

// "<major>.<minor>.<patch>" of the linked library. Any thread.
std::string_view versionString();

} // namespace eng::audio
