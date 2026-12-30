#pragma once
// Hooks for the tests of the OpenGL ES backend only (plan F10 Tasks 7 and 8).
#include "rhi/Rhi.h"

namespace eng::rhi {

void injectGlError(IDevice& device); // a call with an invalid value; `device` is a GLES device
int glesInteger(IDevice& device, uint32_t name); // glGetIntegerv
// What present() shows: draws the back buffer into the window and reads the window back (rows top-down) without the swap. In a
// frame, after the last draw into the back buffer.
Result<Image> windowImage(IDevice& device, SwapchainHandle swapchain);

// DeviceCaps::vertexStorageBuffers: the shaders have fixed numbers for storage blocks, 0..2 in the fragment stage and 3..7 in
// the vertex stage (plan F10 section 5). `bindings` = GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS.
bool vertexStorageUsable(const StorageLimits& limits, uint32_t bindings);
// The bits of glMemoryBarrier for a buffer with this usage.
uint32_t bufferBarrierBits(BufferUsage usage, BufferState before, BufferState after);

} // namespace eng::rhi
