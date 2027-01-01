// Which kind of MetalFX runs (plan F13 Task 11). No Apple header: compiled and tested on every platform.
#include "MetalFxUpscaler.h"

#include "upscale/Resolve.h"

namespace eng::upscale {

Status metalFxStatus(const MetalFxSupport& support, bool temporalWanted) {
    Status s;
    if (!support.framework) {
        s.reason = reason::metalFxPlatform();
    } else if (temporalWanted && support.temporal) {
        s.available = true;
        s.provider = "MetalFX temporal";
    } else if (support.spatial) {
        s.available = s.spatial = true;
        s.provider = "MetalFX spatial";
        if (temporalWanted) {
            s.fallback = reason::metalFxNoTemporal(support.deviceName);
        }
    } else {
        s.reason = reason::metalFxNoSpatial(support.deviceName);
    }
    return s;
}

MetalFxChoice chooseMetalFx(const MetalFxSupport& support, bool temporalWanted) {
    const Status s = metalFxStatus(support, temporalWanted);
    if (!s.available) {
        return {MetalFxMode::Off, "OFF: " + s.reason};
    }
    return {s.spatial ? MetalFxMode::Spatial : MetalFxMode::Temporal, s.fallback.empty() ? "" : "FALLBACK: spatial; " + s.fallback};
}

} // namespace eng::upscale
