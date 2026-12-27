#include "audio/rt/Mixer.h"

#include <algorithm>

namespace eng::audio::rt {

// Neutral bodies: F17 Task 2 replaces them.
Mixer::Mixer(const MixerDesc& desc) : desc_(desc) {}

void Mixer::apply(const Command&) noexcept {}

void Mixer::renderBlock(float* out) noexcept {
    std::fill_n(out, size_t{kBlockFrames} * desc_.channels, 0.0f);
}

} // namespace eng::audio::rt
