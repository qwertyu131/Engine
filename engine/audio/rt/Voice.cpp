#include "audio/rt/Voice.h"

namespace eng::audio::rt {

void Voice::reset() noexcept {
    *this = {};
}

} // namespace eng::audio::rt
