#pragma once
// The native Metal code of test_foreign.cpp, which is C++ (plan F13 Task 11). Pointers: id<MTLDevice>, id<MTLCommandBuffer>,
// id<MTLTexture>, CAMetalLayer*, without a transfer of ownership.
#if defined(__APPLE__)
#include <Availability.h>
#endif

#include <array>
#include <memory>

namespace eng::rhi::test {

std::shared_ptr<void> metalLayer();
// By a blit: RGBA16_FLOAT, `value` with an exact half float per channel.
void metalClear(void* device, void* commands, void* texture, const std::array<float, 4>& value);
void metalDisturb(void* device, void* commands); // leaves behind what its own compute encoder had bound
bool metalDeviceAlive(void* device);             // it still runs a command buffer

// The build and the system have MTLSamplerDescriptor.lodBias, without which SamplerDesc::mipLodBias has no effect on Metal.
inline bool metalSamplerBias() {
#if (defined(__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000) || \
    (defined(__IPHONE_OS_VERSION_MAX_ALLOWED) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 260000)
    if (__builtin_available(macOS 26.0, iOS 26.0, *)) {
        return true;
    }
#endif
    return false;
}

} // namespace eng::rhi::test
