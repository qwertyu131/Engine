#include "audio/rt/Bus.h"

namespace eng::audio::rt {

void Bus::reset() noexcept {
    *this = {};
}

} // namespace eng::audio::rt
