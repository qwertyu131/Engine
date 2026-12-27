#pragma once
// Pitch and sample rate as one ratio (plan F17 Task 2).
#include <cstdint>

namespace eng::audio::rt {

// Source frames per output frame.
double resampleRatio(uint32_t sourceRate, uint32_t engineRate, float pitch) noexcept;

} // namespace eng::audio::rt
