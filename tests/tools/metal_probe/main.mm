// metal_probe: what can the Metal device of this machine do? (plan F13 Task 2)
//
//   metal_probe --out probe.json [--simulator <metal_probe built for iphonesimulator>]
//       Runs every check in its own process, so that a crash stops only that check, and writes one JSON object.
//       The file is written again after each check: a hang does not lose the earlier results.
//   metal_probe --check <name> [--setenv]
//       Runs one check in this process and prints its result as one JSON line.
//
// Exit code of the first form: 0 when all checks were run (check.py judges the values), 2 for a usage error.
// No engine code is used here. Results from a hosted runner are results on its paravirtual device, not on Apple hardware.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <TargetConditionals.h>
#if TARGET_OS_OSX
#import <MetalFX/MetalFX.h>
#endif

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <sys/sysctl.h>
#include <unistd.h>

using Json = NSMutableDictionary<NSString*, id>;

namespace {

constexpr NSUInteger kSize = 64;

[[noreturn]] void fail(NSString* text) { throw std::runtime_error(text.UTF8String); }

NSString* describe(NSError* error) { return error ? error.description : @"no NSError"; }

// ---------------------------------------------------------------------------------------------- helpers of the checks

struct Gpu {
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
};

Gpu openGpu(Json* out) {
    Gpu gpu;
    gpu.device = MTLCreateSystemDefaultDevice();
    if (!gpu.device) fail(@"MTLCreateSystemDefaultDevice returned nil");
    out[@"deviceClass"] = NSStringFromClass([(NSObject*)gpu.device class]);
    gpu.queue = [gpu.device newCommandQueue];
    if (!gpu.queue) fail(@"newCommandQueue returned nil");
    return gpu;
}

// Nothing may be in flight when the process ends (finding 7), so every command buffer is awaited.
void finish(id<MTLCommandBuffer> commands) {
    [commands commit];
    [commands waitUntilCompleted];
    if (commands.status != MTLCommandBufferStatusCompleted)
        fail([NSString stringWithFormat:@"command buffer status %lu: %@", (unsigned long)commands.status, describe(commands.error)]);
}

id<MTLLibrary> compile(const Gpu& gpu, NSString* source) {
    MTLCompileOptions* options = [MTLCompileOptions new];
    options.languageVersion = MTLLanguageVersion3_0;
    NSError* error = nil;
    id<MTLLibrary> library = [gpu.device newLibraryWithSource:source options:options error:&error];
    if (!library) fail([@"newLibraryWithSource: " stringByAppendingString:describe(error)]);
    return library;
}

id<MTLRenderPipelineState> renderPipeline(const Gpu& gpu, NSString* source) {
    id<MTLLibrary> library = compile(gpu, source);
    MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = [library newFunctionWithName:@"vs"];
    desc.fragmentFunction = [library newFunctionWithName:@"fs"];
    desc.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    NSError* error = nil;
    id<MTLRenderPipelineState> pipeline = [gpu.device newRenderPipelineStateWithDescriptor:desc error:&error];
    if (!pipeline) fail([@"newRenderPipelineState: " stringByAppendingString:describe(error)]);
    return pipeline;
}

id<MTLComputePipelineState> computePipeline(const Gpu& gpu, NSString* source) {
    NSError* error = nil;
    id<MTLComputePipelineState> pipeline =
        [gpu.device newComputePipelineStateWithFunction:[compile(gpu, source) newFunctionWithName:@"cs"] error:&error];
    if (!pipeline) fail([@"newComputePipelineState: " stringByAppendingString:describe(error)]);
    return pipeline;
}

id<MTLTexture> texture(const Gpu& gpu, MTLPixelFormat format, NSUInteger width, NSUInteger height, MTLTextureUsage usage) {
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:width height:height mipmapped:NO];
    desc.storageMode = MTLStorageModePrivate;
    desc.usage = usage;
    id<MTLTexture> result = [gpu.device newTextureWithDescriptor:desc];
    if (!result) fail(@"newTextureWithDescriptor returned nil");
    return result;
}

id<MTLBuffer> sharedBuffer(const Gpu& gpu, NSUInteger bytes) {
    id<MTLBuffer> buffer = [gpu.device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
    if (!buffer) fail(@"newBufferWithLength returned nil");
    std::memset(buffer.contents, 0xCD, bytes); // a readback that never happened must not look right
    return buffer;
}

MTLRenderPassDescriptor* clearPass(id<MTLTexture> target, MTLClearColor color) {
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = target;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = color;
    return pass;
}

// Four bytes per pixel, rows without padding.
void copyToBuffer(id<MTLCommandBuffer> commands, id<MTLTexture> from, id<MTLBuffer> to) {
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    [blit copyFromTexture:from
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(from.width, from.height, 1)
                        toBuffer:to
               destinationOffset:0
          destinationBytesPerRow:from.width * 4
        destinationBytesPerImage:from.width * from.height * 4];
    [blit endEncoding];
}

NSArray* pixelAt(id<MTLBuffer> buffer, NSUInteger index) {
    const auto* p = static_cast<const uint8_t*>(buffer.contents) + index * 4;
    return @[ @(p[0]), @(p[1]), @(p[2]), @(p[3]) ];
}

// ---------------------------------------------------------------------------------------------- checks

void checkDevice(Json* out) {
    const Gpu gpu = openGpu(out);
    id<MTLDevice> device = gpu.device;
    out[@"name"] = device.name;
    // Raw values: Xcode 16.4 does not know the newest names.
    const struct { NSString* name; NSInteger value; } families[] = {
        {@"Apple1", 1001}, {@"Apple2", 1002}, {@"Apple3", 1003}, {@"Apple4", 1004}, {@"Apple5", 1005}, {@"Apple6", 1006},
        {@"Apple7", 1007}, {@"Apple8", 1008}, {@"Apple9", 1009}, {@"Apple10", 1010}, {@"Mac2", 2002}, {@"Common1", 3001},
        {@"Common2", 3002}, {@"Common3", 3003}, {@"Metal3", 5001}, {@"Metal4", 5002}};
    Json* supported = [Json dictionary];
    for (const auto& family : families) supported[family.name] = @([device supportsFamily:(MTLGPUFamily)family.value]);
    out[@"families"] = supported;
    out[@"hasUnifiedMemory"] = @(device.hasUnifiedMemory);
    out[@"maxBufferLength"] = @(device.maxBufferLength);
    out[@"recommendedMaxWorkingSetSize"] = @(device.recommendedMaxWorkingSetSize);
    out[@"argumentBuffersSupport"] = @(device.argumentBuffersSupport); // 0 = tier 1, 1 = tier 2
    out[@"readWriteTextureSupport"] = @(device.readWriteTextureSupport);
    if (@available(macOS 11.0, iOS 16.4, *)) out[@"supportsBCTextureCompression"] = @(device.supportsBCTextureCompression);
#if TARGET_OS_OSX
    out[@"depth24Stencil8"] = @(device.depth24Stencil8PixelFormatSupported);
#endif
    NSMutableArray* samples = [NSMutableArray array];
    for (NSUInteger count = 1; count <= 16; count *= 2)
        if ([device supportsTextureSampleCount:count]) [samples addObject:@(count)];
    out[@"sampleCounts"] = samples;
    out[@"os"] = NSProcessInfo.processInfo.operatingSystemVersionString;
}

NSString* const kTriangle = @R"(
#include <metal_stdlib>
using namespace metal;
vertex float4 vs(uint id [[vertex_id]]) {
    const float2 p[3] = {float2(-0.5, -0.5), float2(0.5, -0.5), float2(0.0, 0.5)};
    return float4(p[id], 0.0, 1.0);
}
fragment float4 fs() { return float4(1.0, 0.2, 0.4, 1.0); }
)";

void checkTriangle(Json* out) {
    const Gpu gpu = openGpu(out);
    id<MTLRenderPipelineState> pipeline = renderPipeline(gpu, kTriangle);
    id<MTLTexture> target = texture(gpu, MTLPixelFormatRGBA8Unorm, kSize, kSize, MTLTextureUsageRenderTarget);
    id<MTLBuffer> pixels = sharedBuffer(gpu, kSize * kSize * 4);
    id<MTLCommandBuffer> commands = [gpu.queue commandBuffer];
    id<MTLRenderCommandEncoder> pass = [commands renderCommandEncoderWithDescriptor:clearPass(target, MTLClearColorMake(0, 0, 1, 1))];
    [pass setRenderPipelineState:pipeline];
    [pass drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [pass endEncoding];
    copyToBuffer(commands, target, pixels);
    finish(commands);
    out[@"centre"] = pixelAt(pixels, kSize * kSize / 2 + kSize / 2);
    out[@"corner"] = pixelAt(pixels, 0);
}

// Clears to 0.75 and then to 0.25, so that neither old memory nor a lost second clear looks right.
void checkDepthClear(Json* out) {
    const Gpu gpu = openGpu(out);
    id<MTLComputePipelineState> readDepth = computePipeline(gpu, @R"(
#include <metal_stdlib>
using namespace metal;
kernel void cs(depth2d<float, access::read> depth [[texture(0)]], device float* values [[buffer(0)]],
               uint2 id [[thread_position_in_grid]]) {
    values[id.y * 64 + id.x] = depth.read(id);
}
)");
    constexpr int kIterations = 20;
    int wrongBlit = 0, wrongShader = 0;
    for (int i = 0; i < kIterations; ++i) {
        @autoreleasepool {
            id<MTLTexture> depth =
                texture(gpu, MTLPixelFormatDepth32Float, kSize, kSize, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
            id<MTLBuffer> blitted = sharedBuffer(gpu, kSize * kSize * 4);
            id<MTLBuffer> read = sharedBuffer(gpu, kSize * kSize * 4);
            id<MTLCommandBuffer> commands = [gpu.queue commandBuffer];
            for (double value : {0.75, 0.25}) {
                MTLRenderPassDescriptor* desc = [MTLRenderPassDescriptor renderPassDescriptor];
                desc.depthAttachment.texture = depth;
                desc.depthAttachment.loadAction = MTLLoadActionClear;
                desc.depthAttachment.storeAction = MTLStoreActionStore;
                desc.depthAttachment.clearDepth = value;
                [[commands renderCommandEncoderWithDescriptor:desc] endEncoding];
            }
            copyToBuffer(commands, depth, blitted);
            id<MTLComputeCommandEncoder> compute = [commands computeCommandEncoder];
            [compute setComputePipelineState:readDepth];
            [compute setTexture:depth atIndex:0];
            [compute setBuffer:read offset:0 atIndex:0];
            [compute dispatchThreadgroups:MTLSizeMake(kSize / 8, kSize / 8, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            [compute endEncoding];
            finish(commands);
            auto firstWrong = [&](id<MTLBuffer> buffer, NSString* path) {
                const auto* values = static_cast<const float*>(buffer.contents);
                for (NSUInteger p = 0; p < kSize * kSize; ++p) {
                    if (values[p] == 0.25f) continue;
                    if (!out[@"firstWrong"])
                        out[@"firstWrong"] = [NSString stringWithFormat:@"iteration %d, %@, pixel %lu: %g", i, path, (unsigned long)p,
                                                                        (double)values[p]];
                    return 1;
                }
                return 0;
            };
            wrongBlit += firstWrong(blitted, @"blit");
            wrongShader += firstWrong(read, @"shader");
        }
    }
    out[@"iterations"] = @(kIterations);
    out[@"wrongBlit"] = @(wrongBlit);
    out[@"wrongShader"] = @(wrongShader);
}

// Column i of the target samples texture i with sampler i % 16, row y reads texel row y. The u coordinate is outside
// [0, 1]: the even samplers repeat (texel column y), the odd ones clamp (texel column 3). So every binding shows itself.
void checkSample(Json* out, int textureCount) {
    constexpr int kSamplers = 16, kTexels = 4;
    const Gpu gpu = openGpu(out);
    NSMutableString* source = [NSMutableString stringWithString:@R"(
#include <metal_stdlib>
using namespace metal;
vertex float4 vs(uint id [[vertex_id]]) { return float4(id == 1 ? 3.0 : -1.0, id == 2 ? 3.0 : -1.0, 0.0, 1.0); }
fragment float4 fs(float4 position [[position]])"];
    for (int i = 0; i < textureCount; ++i) [source appendFormat:@",\n    texture2d<float> t%d [[texture(%d)]]", i, i];
    for (int i = 0; i < kSamplers; ++i) [source appendFormat:@",\n    sampler s%d [[sampler(%d)]]", i, i];
    [source appendString:@") {\n    float v = (floor(position.y) + 0.5) / 4.0;\n    float2 uv = float2(v + 1.0, v);\n"
                          "    switch (int(position.x)) {\n"];
    for (int i = 0; i < textureCount; ++i) [source appendFormat:@"    case %d: return t%d.sample(s%d, uv);\n", i, i, i % kSamplers];
    [source appendString:@"    }\n    return float4(0.0);\n}\n"];
    id<MTLRenderPipelineState> pipeline = renderPipeline(gpu, source);

    id<MTLTexture> target = texture(gpu, MTLPixelFormatRGBA8Unorm, (NSUInteger)textureCount, kTexels, MTLTextureUsageRenderTarget);
    id<MTLBuffer> pixels = sharedBuffer(gpu, (NSUInteger)(textureCount * kTexels * 4));
    id<MTLCommandBuffer> commands = [gpu.queue commandBuffer];

    NSMutableArray<id<MTLTexture>>* textures = [NSMutableArray array];
    id<MTLBlitCommandEncoder> upload = [commands blitCommandEncoder];
    for (int i = 0; i < textureCount; ++i) {
        id<MTLBuffer> texels = sharedBuffer(gpu, kTexels * kTexels * 4);
        auto* p = static_cast<uint8_t*>(texels.contents);
        for (int y = 0; y < kTexels; ++y)
            for (int x = 0; x < kTexels; ++x, p += 4) {
                p[0] = (uint8_t)(i * 8);
                p[1] = (uint8_t)(x * 60);
                p[2] = (uint8_t)(y * 60);
                p[3] = 255;
            }
        id<MTLTexture> t = texture(gpu, MTLPixelFormatRGBA8Unorm, kTexels, kTexels, MTLTextureUsageShaderRead);
        [upload copyFromBuffer:texels
                   sourceOffset:0
              sourceBytesPerRow:kTexels * 4
            sourceBytesPerImage:kTexels * kTexels * 4
                     sourceSize:MTLSizeMake(kTexels, kTexels, 1)
                      toTexture:t
               destinationSlice:0
               destinationLevel:0
              destinationOrigin:MTLOriginMake(0, 0, 0)];
        [textures addObject:t];
    }
    [upload endEncoding];

    id<MTLRenderCommandEncoder> pass = [commands renderCommandEncoderWithDescriptor:clearPass(target, MTLClearColorMake(1, 1, 1, 1))];
    [pass setRenderPipelineState:pipeline];
    for (int i = 0; i < textureCount; ++i) [pass setFragmentTexture:textures[(NSUInteger)i] atIndex:(NSUInteger)i];
    for (int i = 0; i < kSamplers; ++i) {
        MTLSamplerDescriptor* desc = [MTLSamplerDescriptor new];
        desc.sAddressMode = i % 2 == 0 ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
        [pass setFragmentSamplerState:[gpu.device newSamplerStateWithDescriptor:desc] atIndex:(NSUInteger)i];
    }
    [pass drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [pass endEncoding];
    copyToBuffer(commands, target, pixels);
    finish(commands);

    int wrong = 0;
    for (int y = 0; y < kTexels; ++y)
        for (int i = 0; i < textureCount; ++i) {
            NSArray* expected = @[ @(i * 8), @((i % 2 == 0 ? y : kTexels - 1) * 60), @(y * 60), @255 ];
            NSArray* actual = pixelAt(pixels, (NSUInteger)(y * textureCount + i));
            if ([actual isEqualToArray:expected]) continue;
            if (wrong++ == 0)
                out[@"firstWrong"] = [NSString stringWithFormat:@"texture %d, row %d: (%@), expected (%@)", i, y,
                                                                [actual componentsJoinedByString:@", "],
                                                                [expected componentsJoinedByString:@", "]];
        }
    out[@"textures"] = @(textureCount);
    out[@"samplers"] = @(kSamplers);
    out[@"pixels"] = @(textureCount * kTexels);
    out[@"wrong"] = @(wrong);
}

NSString* const kFill = @R"(
#include <metal_stdlib>
using namespace metal;
kernel void cs(device uint* values [[buffer(0)]], uint id [[thread_position_in_grid]]) { values[id] = id * 3 + 7; }
)";

id<MTLCommandBuffer> fill(const Gpu& gpu, id<MTLComputePipelineState> pipeline, id<MTLBuffer> buffer, NSUInteger count) {
    id<MTLCommandBuffer> commands = [gpu.queue commandBuffer];
    id<MTLComputeCommandEncoder> compute = [commands computeCommandEncoder];
    [compute setComputePipelineState:pipeline];
    [compute setBuffer:buffer offset:0 atIndex:0];
    [compute dispatchThreadgroups:MTLSizeMake(count / 64, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    [compute endEncoding];
    finish(commands);
    return commands;
}

void checkCompute(Json* out) {
    constexpr NSUInteger kCount = 1024;
    const Gpu gpu = openGpu(out);
    id<MTLBuffer> buffer = sharedBuffer(gpu, kCount * 4);
    fill(gpu, computePipeline(gpu, kFill), buffer, kCount);
    const auto* values = static_cast<const uint32_t*>(buffer.contents);
    int wrong = 0;
    for (uint32_t i = 0; i < kCount; ++i) wrong += values[i] != i * 3 + 7;
    out[@"values"] = @(kCount);
    out[@"wrong"] = @(wrong);
}

void checkTimestamps(Json* out) {
    constexpr NSUInteger kCount = 1 << 20;
    const Gpu gpu = openGpu(out);
    id<MTLComputePipelineState> pipeline = computePipeline(gpu, kFill);
    id<MTLBuffer> buffer = sharedBuffer(gpu, kCount * 4);
    NSMutableArray* milliseconds = [NSMutableArray array];
    bool positive = true, ordered = true;
    double last = 0;
    for (int i = 0; i < 5; ++i) {
        id<MTLCommandBuffer> commands = fill(gpu, pipeline, buffer, kCount);
        const double start = commands.GPUStartTime, end = commands.GPUEndTime;
        positive = positive && start > 0 && end > start;
        ordered = ordered && start >= last;
        last = end;
        [milliseconds addObject:[NSString stringWithFormat:@"%.4f", (end - start) * 1000]];
    }
    out[@"milliseconds"] = milliseconds;
    out[@"positive"] = @(positive);
    out[@"ordered"] = @(ordered);
}

// A wrong call on purpose: a draw without a pipeline.
void checkWrongCall(Json* out) {
    const Gpu gpu = openGpu(out);
    id<MTLTexture> target = texture(gpu, MTLPixelFormatRGBA8Unorm, kSize, kSize, MTLTextureUsageRenderTarget);
    id<MTLCommandBuffer> commands = [gpu.queue commandBuffer];
    id<MTLRenderCommandEncoder> pass = [commands renderCommandEncoderWithDescriptor:clearPass(target, MTLClearColorMake(0, 0, 1, 1))];
    std::fputs("probe: before the wrong call\n", stderr);
    [pass drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    std::fputs("probe: after the wrong call\n", stderr);
    [pass endEncoding];
    finish(commands);
    out[@"completed"] = @YES;
}

#if TARGET_OS_OSX
void checkMetalFx(Json* out) {
    const Gpu gpu = openGpu(out);
    out[@"spatial"] = @([MTLFXSpatialScalerDescriptor supportsDevice:gpu.device]);
    out[@"temporal"] = @([MTLFXTemporalScalerDescriptor supportsDevice:gpu.device]);
}
#endif

void checkLayer(Json* out) {
    const Gpu gpu = openGpu(out);
    CAMetalLayer* layer = [CAMetalLayer layer];
    layer.device = gpu.device;
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = NO; // the drawable is read back
    layer.drawableSize = CGSizeMake(kSize, kSize);
    NSMutableArray* frames = [NSMutableArray array];
    out[@"framesRgba"] = frames;
    for (int i = 0; i < 3; ++i) {
        @autoreleasepool {
            id<CAMetalDrawable> drawable = [layer nextDrawable];
            if (!drawable) fail([NSString stringWithFormat:@"nextDrawable returned nil in frame %d", i]);
            id<MTLBuffer> pixels = sharedBuffer(gpu, kSize * kSize * 4);
            id<MTLCommandBuffer> commands = [gpu.queue commandBuffer];
            [[commands renderCommandEncoderWithDescriptor:clearPass(drawable.texture, MTLClearColorMake(0.25, 0.5, 0.75, 1))] endEncoding];
            copyToBuffer(commands, drawable.texture, pixels);
            [commands presentDrawable:drawable];
            finish(commands);
            NSArray* bgra = pixelAt(pixels, 0);
            [frames addObject:@[ bgra[2], bgra[1], bgra[0], bgra[3] ]];
        }
    }
}

void runCheck(const std::string& name, Json* out) {
    if (name == "device") checkDevice(out);
    else if (name == "triangle") checkTriangle(out);
    else if (name == "depth_clear") checkDepthClear(out);
    else if (name == "sample") checkSample(out, 30);
    else if (name == "sample31") checkSample(out, 31);
    else if (name == "compute") checkCompute(out);
    else if (name == "timestamps") checkTimestamps(out);
    else if (name == "wrong_call") checkWrongCall(out);
#if TARGET_OS_OSX
    else if (name == "metalfx") checkMetalFx(out);
#endif
    else if (name == "layer") checkLayer(out);
    else fail([@"unknown check " stringByAppendingString:@(name.c_str())]);
}

NSData* toJson(id object, NSJSONWritingOptions options) {
    return [NSJSONSerialization dataWithJSONObject:object options:options error:nil];
}

int childMain(const std::string& name) {
    Json* out = [Json dictionary];
    int code = 0;
    try {
        runCheck(name, out);
    } catch (const std::exception& error) {
        out[@"error"] = @(error.what());
        code = 1;
    }
    NSData* line = toJson(out, NSJSONWritingSortedKeys);
    std::fwrite(line.bytes, 1, line.length, stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
    return code;
}

// ---------------------------------------------------------------------------------------------- driver

#if TARGET_OS_OSX
using Env = NSDictionary<NSString*, NSString*>;

NSString* textOf(NSString* path) {
    NSData* data = [NSData dataWithContentsOfFile:path];
    NSString* text = data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
    return text ? text : @"(not UTF-8)";
}

// The results travel through annotations of limited size: the start and the end of a long text are kept.
NSString* shorten(NSString* text) {
    constexpr NSUInteger kHead = 700, kTail = 400;
    text = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (text.length <= kHead + kTail) return text;
    return [NSString stringWithFormat:@"%@\n[cut]\n%@", [text substringToIndex:kHead], [text substringFromIndex:text.length - kTail]];
}

// {exit, signal, timedOut, seconds, stderr, result | stdout}. The MTL_ variables of this process are not inherited.
Json* run(NSString* program, NSArray<NSString*>* arguments, Env* extra, double timeout) {
    NSString* base = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    NSString* outPath = [base stringByAppendingString:@".out"];
    NSString* errPath = [base stringByAppendingString:@".err"];
    for (NSString* path in @[ outPath, errPath ]) [NSFileManager.defaultManager createFileAtPath:path contents:nil attributes:nil];
    NSMutableDictionary<NSString*, NSString*>* env = [NSProcessInfo.processInfo.environment mutableCopy];
    for (NSString* key in env.allKeys)
        if ([key hasPrefix:@"MTL_"]) [env removeObjectForKey:key];
    [env addEntriesFromDictionary:extra];

    NSTask* task = [NSTask new];
    task.executableURL = [NSURL fileURLWithPath:program];
    task.arguments = arguments;
    task.environment = env;
    task.standardInput = NSFileHandle.fileHandleWithNullDevice;
    task.standardOutput = [NSFileHandle fileHandleForWritingAtPath:outPath];
    task.standardError = [NSFileHandle fileHandleForWritingAtPath:errPath];
    Json* record = [Json dictionary];
    NSDate* start = [NSDate date];
    NSError* error = nil;
    if (![task launchAndReturnError:&error]) {
        record[@"exit"] = @127;
        record[@"stderr"] = describe(error);
        return record;
    }
    bool timedOut = false;
    while (task.running) {
        if (-start.timeIntervalSinceNow > timeout) {
            timedOut = true;
            kill(task.processIdentifier, SIGKILL);
            break;
        }
        usleep(20000);
    }
    [task waitUntilExit];
    const bool signalled = task.terminationReason == NSTaskTerminationReasonUncaughtSignal;
    record[@"exit"] = signalled ? @0 : @(task.terminationStatus);
    record[@"signal"] = signalled ? @(task.terminationStatus) : @0;
    record[@"timedOut"] = @(timedOut);
    record[@"seconds"] = [NSString stringWithFormat:@"%.2f", -start.timeIntervalSinceNow];
    record[@"stderr"] = shorten(textOf(errPath));
    NSString* output = textOf(outPath);
    for (NSString* line in [output componentsSeparatedByString:@"\n"]) {
        if (![line hasPrefix:@"{\""]) continue;
        id result = [NSJSONSerialization JSONObjectWithData:[line dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if (result) record[@"result"] = result;
    }
    if (!record[@"result"]) record[@"stdout"] = output;
    for (NSString* path in @[ outPath, errPath ]) [NSFileManager.defaultManager removeItemAtPath:path error:nil];
    return record;
}

NSString* selfPath() { return NSBundle.mainBundle.executablePath; }

Json* runSelf(NSString* check, Env* env) { return run(selfPath(), @[ @"--check", check ], env, 30); }

Json* simctl(NSArray<NSString*>* arguments, Env* env, double timeout) {
    return run(@"/usr/bin/xcrun", [@[ @"simctl" ] arrayByAddingObjectsFromArray:arguments], env, timeout);
}

// Boots the first iPhone of the newest iOS runtime, runs the simulator build in it and shuts down only that device.
Json* checkSimulator(NSString* binary) {
    Json* out = [Json dictionary];
    Json* list = simctl(@[ @"list", @"devices", @"available", @"--json" ], @{}, 90);
    NSData* text = [list[@"stdout"] dataUsingEncoding:NSUTF8StringEncoding];
    NSDictionary* devices = text.length ? [NSJSONSerialization JSONObjectWithData:text options:0 error:nil][@"devices"] : nil;
    NSString *runtime = nil, *udid = nil;
    for (NSString* key in devices) {
        if (![key containsString:@".iOS-"]) continue;
        if (runtime && [key compare:runtime options:NSNumericSearch] != NSOrderedDescending) continue;
        for (NSDictionary* device in devices[key]) {
            if (![device[@"name"] hasPrefix:@"iPhone"] || ![device[@"state"] isEqual:@"Shutdown"]) continue;
            runtime = key;
            udid = device[@"udid"];
            out[@"simulatedDevice"] = device[@"name"];
            break;
        }
    }
    if (!udid) {
        [list removeObjectForKey:@"stdout"];
        out[@"error"] = @"no iPhone simulator is available";
        out[@"list"] = list;
        return out;
    }
    out[@"runtime"] = runtime;
    Json* boot = simctl(@[ @"bootstatus", udid, @"-b" ], @{}, 240); // -b: boots it first
    [boot removeObjectForKey:@"stdout"];
    out[@"boot"] = boot;
    if ([boot[@"exit"] isEqual:@0] && [boot[@"signal"] isEqual:@0]) {
        Env* layer = @{@"SIMCTL_CHILD_MTL_DEBUG_LAYER" : @"1"};
        out[@"device"] = simctl(@[ @"spawn", udid, binary, @"--check", @"device" ], layer, 60);
        out[@"triangle"] = simctl(@[ @"spawn", udid, binary, @"--check", @"triangle" ], layer, 60);
        out[@"triangleWithoutLayer"] = simctl(@[ @"spawn", udid, binary, @"--check", @"triangle" ], @{}, 60);
    }
    Json* shutdown = simctl(@[ @"shutdown", udid ], @{}, 60);
    out[@"shutdownExit"] = shutdown[@"exit"];
    return out;
}

NSString* sysctlText(const char* name) {
    char value[256] = {};
    size_t size = sizeof(value) - 1;
    return sysctlbyname(name, value, &size, nullptr, 0) == 0 ? @(value) : @"?";
}

int driverMain(NSString* outPath, NSString* simulatorBinary) {
    Json* checks = [Json dictionary];
    Json* root = [Json dictionary];
    NSString* imageVersion = NSProcessInfo.processInfo.environment[@"ImageVersion"];
    NSString* xcode = run(@"/usr/bin/xcodebuild", @[ @"-version" ], @{}, 60)[@"stdout"];
    root[@"schema"] = @1;
    root[@"sourceSha256"] = @PROBE_SOURCE_SHA256;
    root[@"host"] = @{
        @"os" : NSProcessInfo.processInfo.operatingSystemVersionString,
        @"arch" : sysctlText("hw.machine"),
        @"model" : sysctlText("hw.model"),
        @"imageVersion" : imageVersion ? imageVersion : @"",
        @"xcode" : xcode ? [xcode stringByReplacingOccurrencesOfString:@"\n" withString:@" "] : @"",
    };
    root[@"checks"] = checks;
    auto save = [&] {
        [toJson(root, NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys | NSJSONWritingWithoutEscapingSlashes)
            writeToFile:outPath
             atomically:YES];
    };
    auto add = [&](NSString* name, Json* record) {
        checks[name] = record;
        save();
        std::fprintf(stderr, "probe: %s done\n", name.UTF8String);
    };

    Env* layer = @{@"MTL_DEBUG_LAYER" : @"1"};
    for (NSString* name in @[ @"device", @"triangle", @"depth_clear", @"sample", @"compute", @"sample31", @"timestamps", @"metalfx" ])
        add(name, runSelf(name, layer));
    add(@"validation.shader", runSelf(@"sample", @{@"MTL_DEBUG_LAYER" : @"1", @"MTL_SHADER_VALIDATION" : @"1"}));
    add(@"layer", runSelf(@"layer", layer));

    // The wrong calls come late: an abort must not disturb the checks above.
    Json* api = [Json dictionary];
    api[@"withoutLayer"] = runSelf(@"compute", @{});
    api[@"setenvInMain"] = run(selfPath(), @[ @"--check", @"compute", @"--setenv" ], @{}, 30);
    for (NSString* mode in @[ @"assert", @"nslog" ])
        api[mode] = runSelf(@"wrong_call", @{@"MTL_DEBUG_LAYER" : @"1", @"MTL_DEBUG_LAYER_ERROR_MODE" : mode});
    add(@"validation.api", api);
    if (simulatorBinary) add(@"simulator", checkSimulator(simulatorBinary));
    return 0;
}
#endif

} // namespace

int main(int argc, char** argv) {
    @autoreleasepool {
        std::string check, out, simulator;
        bool ok = true;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--setenv") setenv("MTL_DEBUG_LAYER", "1", 1); // is this early enough? (validation.api, setenvInMain)
            else if (arg == "--check" && i + 1 < argc) check = argv[++i];
            else if (arg == "--out" && i + 1 < argc) out = argv[++i];
            else if (arg == "--simulator" && i + 1 < argc) simulator = argv[++i];
            else ok = false;
        }
        if (ok && !check.empty()) return childMain(check);
#if TARGET_OS_OSX
        if (ok && !out.empty()) return driverMain(@(out.c_str()), simulator.empty() ? nil : @(simulator.c_str()));
#endif
        std::fputs("usage: metal_probe --out <json> [--simulator <binary>] | --check <name> [--setenv]\n", stderr);
        return 2;
    }
}
