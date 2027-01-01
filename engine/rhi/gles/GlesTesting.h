#pragma once
// Hooks for the tests of the OpenGL ES backend only (plan F10 Tasks 7 and 8).
#include "rhi/Rhi.h"

#include <memory>
#include <optional>

namespace eng::rhi {

// The device of createDevice() on a driver that claims less than this one has.
struct GlesDriverClaims {
    std::optional<uint32_t> fragmentStorageBlocks; // GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS of an OpenGL ES 3.2 context
    bool noExtensions = false;                     // GL_NUM_EXTENSIONS is 0
};
Result<std::unique_ptr<IDevice>> createGlesDeviceAs(const DeviceDesc& desc, const GlesDriverClaims& claims);

void injectGlError(IDevice& device); // a call with an invalid value; `device` is a GLES device
bool glesHasExtension(IDevice& device, const char* name); // without "GL_"
// A render pass that needs no samples afterwards resolves without a blit. Turns false when the driver refuses such a framebuffer.
bool glesResolvesImplicitly(IDevice& device);
int glesInteger(IDevice& device, uint32_t name); // glGetIntegerv
// What present() shows: draws the back buffer into the window and reads the window back (rows top-down) without the swap. In a
// frame, after the last draw into the back buffer.
Result<Image> windowImage(IDevice& device, SwapchainHandle swapchain);

// Tier 1 needs the 3 storage blocks that every tier 1 `pbr` shader declares in the fragment stage (the clustered lights). The
// specification promises 4; a driver with fewer is a tier 0 device, or Error 3 when DeviceDesc::glesVersionCap is 320.
bool fragmentStorageUsable(const StorageLimits& limits);
// DeviceCaps::vertexStorageBuffers: the shaders have fixed numbers for storage blocks, 0..2 in the fragment stage and 3..7 in
// the vertex stage (plan F10 section 5). `bindings` = GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS.
bool vertexStorageUsable(const StorageLimits& limits, uint32_t bindings);
// The bits of glMemoryBarrier for a buffer with this usage.
uint32_t bufferBarrierBits(BufferUsage usage, BufferState before, BufferState after);

} // namespace eng::rhi
