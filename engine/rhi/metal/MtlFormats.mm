#include "MtlCommon.h"

namespace eng::rhi::metal {

MetalFeatures readFeatures(id<MTLDevice>) { return {}; }
MTLPixelFormat pixelFormat(Format) { return MTLPixelFormatInvalid; }
bool formatSupported(Format, const MetalFeatures&) { return false; }
Result<DeviceCaps> capsFrom(const MetalFeatures&) {
    return std::unexpected(Error{kExitUsage, "metal: capsFrom is not implemented"});
}
bool validationLayerActive(id<MTLDevice>) { return false; }
bool isDeviceLoss(NSError*) { return false; }

} // namespace eng::rhi::metal
