#pragma once
// Metal backend internals (plan F13). Included by .mm files only; ARC owns every Metal object.
//   - direct binding, no argument buffers;
//   - buffers are in shared storage; textures are private and are filled and read by blits;
//   - Metal tracks the hazards itself (default tracking mode), so barriers are no-ops;
//   - validation: the API validation layer (MTL_DEBUG_LAYER=1). It has no message callback: a wrong call aborts the process,
//     and apps/common/MetalValidation.mm turns that into exit code 4. validationErrorCount() counts what comes back as an
//     error: failed command buffers and failed object creations.
#include "rhi/HandlePool.h"
#include "rhi/Rhi.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace eng::rhi::metal {

inline constexpr uint32_t kFramesInFlight = 2; // Rhi.h beginFrame

// --- MtlFormats.mm: no device needed ----------------------------------------------------------------

struct MetalFeatures {
    bool mac2 = false, apple4 = false, apple7 = false;
    bool bc = false;
    bool unified = false;
    uint32_t osMajor = 0;
    std::string name{};
    bool float32Filter = false;        // supports32BitFloatFiltering
    bool rayTracing = false;           // supportsRaytracing
    bool argumentBuffersTier2 = false; // argumentBuffersSupport
    uint32_t sampleCounts = 1;         // bit n = 2^n samples (DeviceCaps::msaaSampleCounts)
};

MetalFeatures readFeatures(id<MTLDevice> device);
MTLPixelFormat pixelFormat(Format f); // MTLPixelFormatInvalid: no texture format of that kind
bool formatSupported(Format f, const MetalFeatures& m);
// Error{3} without the family Mac2 or Apple4. The Metal3 family is not asked for (plan F13, M2): the paravirtual device of a
// hosted runner denies it although it runs MSL 3.0.
Result<DeviceCaps> capsFrom(const MetalFeatures& m);

// --- MtlValidation.mm -------------------------------------------------------------------------------

bool validationLayerActive(id<MTLDevice> device);
bool isDeviceLoss(NSError* error); // a failed command buffer: the device is gone, not a wrong command

} // namespace eng::rhi::metal
