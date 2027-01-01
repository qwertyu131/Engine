#include "MetalNative.h"

#include <doctest/doctest.h>

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <bit>
#include <cstdint>

namespace eng::rhi::test {

namespace {

uint16_t half(float v) { // 0 or a normal half float
    const uint32_t bits = std::bit_cast<uint32_t>(v);
    return v == 0.0f ? uint16_t(0) : static_cast<uint16_t>(((bits >> 16) & 0x8000u) | (((bits >> 23 & 0xFFu) - 112) << 10) | (bits >> 13 & 0x3FFu));
}

} // namespace

std::shared_ptr<void> metalLayer() {
    return {(__bridge_retained void*)[CAMetalLayer layer], [](void* p) { CFRelease(p); }};
}

void metalClear(void* device, void* commands, void* texture, const std::array<float, 4>& value) {
    @autoreleasepool {
        const id<MTLTexture> t = (__bridge id<MTLTexture>)texture;
        const NSUInteger texels = t.width * t.height;
        const id<MTLBuffer> source = [(__bridge id<MTLDevice>)device newBufferWithLength:texels * 8
                                                                                 options:MTLResourceStorageModeShared];
        REQUIRE(bool(source != nil));
        auto* const out = static_cast<uint16_t*>(source.contents);
        for (NSUInteger i = 0; i < texels * 4; ++i) {
            out[i] = half(value[i % 4]);
        }
        const id<MTLBlitCommandEncoder> blit = [(__bridge id<MTLCommandBuffer>)commands blitCommandEncoder];
        [blit copyFromBuffer:source
                   sourceOffset:0
              sourceBytesPerRow:t.width * 8
            sourceBytesPerImage:texels * 8
                     sourceSize:MTLSizeMake(t.width, t.height, 1)
                      toTexture:t
               destinationSlice:0
               destinationLevel:0
              destinationOrigin:MTLOriginMake(0, 0, 0)];
        [blit endEncoding];
    }
}

void metalDisturb(void* device, void* commands) {
    @autoreleasepool {
        const id<MTLDevice> d = (__bridge id<MTLDevice>)device;
        NSError* error = nil;
        const id<MTLLibrary> library = [d newLibraryWithSource:@"kernel void nothing(device uint* p [[buffer(0)]]) { p[0] = 1; }"
                                                       options:nil
                                                         error:&error];
        REQUIRE_MESSAGE(bool(library != nil), error.localizedDescription.UTF8String);
        const id<MTLComputePipelineState> pipeline = [d newComputePipelineStateWithFunction:[library newFunctionWithName:@"nothing"]
                                                                                      error:&error];
        REQUIRE(bool(pipeline != nil));
        const id<MTLBuffer> buffer = [d newBufferWithLength:16 options:MTLResourceStorageModePrivate];
        const id<MTLComputeCommandEncoder> compute = [(__bridge id<MTLCommandBuffer>)commands computeCommandEncoder];
        [compute setComputePipelineState:pipeline];
        [compute setBuffer:buffer offset:0 atIndex:0];
        [compute dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
        [compute endEncoding];
    }
}

bool metalDeviceAlive(void* device) {
    @autoreleasepool {
        const id<MTLCommandBuffer> commands = [[(__bridge id<MTLDevice>)device newCommandQueue] commandBuffer];
        [commands commit];
        [commands waitUntilCompleted];
        return commands.status == MTLCommandBufferStatusCompleted;
    }
}

} // namespace eng::rhi::test
