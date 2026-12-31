#include "MetalValidation.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

namespace eng::app {

namespace {

// Only async-signal-safe calls.
void onAbort(int) {
    static const char text[] = "abort while Metal API validation is on; the cause is the text above, if any\n";
    const ssize_t written = write(STDERR_FILENO, text, sizeof(text) - 1);
    (void)written;
    _exit(4);
}

} // namespace

void prepareMetalValidation(bool validation) {
    if (!validation) {
        return;
    }
    setenv("MTL_DEBUG_LAYER", "1", 0);
    setenv("MTL_DEBUG_LAYER_ERROR_MODE", "assert", 0);
    setenv("MTL_DEBUG_LAYER_WARNING_MODE", "nslog", 0);
    std::signal(SIGABRT, onAbort);
}

int metalValidationSelfTest() {
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) {
            std::fputs("metal validation self test: no Metal device\n", stderr);
            return 3;
        }
        MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                      width:4
                                                                                     height:4
                                                                                  mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget;
        td.storageMode = MTLStorageModePrivate;
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = [device newTextureWithDescriptor:td];
        // The command buffer is never committed: nothing is in flight when the process ends here.
        id<MTLCommandBuffer> commands = [[device newCommandQueue] commandBuffer];
        id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }
    std::fputs("metal validation self test: the wrong call was not reported\n", stderr);
    return 1;
}

} // namespace eng::app
