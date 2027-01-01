#pragma once
// MetalFX (plan F13 Task 11): Apple's upscalers, a framework of the system. Two kinds behind one mode:
//   - temporal: takes the place of TAA, as the other SDKs do;
//   - spatial: only scales, like FSR1, so TAA stays (IUpscaler::spatial). The fallback where the device has no temporal scaler.
// What is chosen is a pure function of what the device supports, compiled on every platform; the scalers are in the .mm file.
#include "upscale/Upscaler.h"

#include <cstdint>
#include <string>

namespace eng::upscale {

struct MetalFxSupport {
    bool framework = false; // the program runs on an Apple platform
    bool spatial = false, temporal = false; // supportsDevice of the descriptor class
    std::string deviceName;
};

enum class MetalFxMode : uint8_t { Off, Spatial, Temporal };

struct MetalFxChoice {
    MetalFxMode mode = MetalFxMode::Off;
    std::string reason; // "OFF: ..." or "FALLBACK: ..."; empty when it is what was wanted
};

MetalFxChoice chooseMetalFx(const MetalFxSupport& support, bool temporalWanted);
Status metalFxStatus(const MetalFxSupport& support, bool temporalWanted); // the same choice as the status of the provider

} // namespace eng::upscale
