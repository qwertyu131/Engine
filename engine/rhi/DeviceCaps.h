#pragma once
// Moved to the public facade headers (spec K-D, plan F3 Task 4): include/engine/rhi/DeviceCaps.h.
#include <engine/rhi/DeviceCaps.h>

namespace eng::rhi {

// DeviceCaps::maxStorageBuffers of an API without a storage limit per stage kind: maxBindingsPerStage.storage in every
// stage that vertexStorageBuffers / storageBuffers / computeShaders names. Call it when those four are set.
StorageLimits uniformStorageLimits(const DeviceCaps& caps);

} // namespace eng::rhi
