// The two scalers of MetalFX on Metal (plan F13 Task 11). The iOS simulator has no MetalFX framework: ENG_UPSCALE_HAS_METALFX is
// 0 there and the provider says so.
//
// Runtime status (docs/upscalers.md): the spatial scaler runs on the paravirtual device of the CI. That device has no temporal
// scaler, so the temporal one is compiled and was never run by us.
#include "MetalFxUpscaler.h"

#include "upscale/Resolve.h"

#if ENG_UPSCALE_HAS_METALFX

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>

#include <array>
#include <format>
#include <utility>

namespace eng::upscale::detail {

namespace {

Error error(int exitCode, std::string_view what) {
    return Error{exitCode, "MetalFX: " + std::string(what)};
}

id<MTLDevice> nativeDevice(rhi::IDevice& device) {
    return (__bridge id<MTLDevice>)device.nativeHandles().metalDevice;
}

MetalFxSupport readSupport(id<MTLDevice> device) {
    MetalFxSupport s;
    s.framework = true;
    s.spatial = [MTLFXSpatialScalerDescriptor supportsDevice:device];
    s.temporal = [MTLFXTemporalScalerDescriptor supportsDevice:device];
    s.deviceName = device.name.UTF8String;
    return s;
}

// What both kinds share: sizes, textures, the life of the scaler object.
class MetalFx : public IUpscaler {
public:
    explicit MetalFx(rhi::IDevice& device) : device_(nativeDevice(device)), foreign_(*device.foreign()) {}

    Kind kind() const override { return Kind::MetalFx; }

    // MetalFX has no function that gives a render size: ours is the ratio of the quality.
    Result<Size> optimalRenderSize(Quality q, Size output) override {
        if (!output.width || !output.height) {
            return std::unexpected(error(rhi::kExitUsage, "an output without a size"));
        }
        return renderSize(q, output);
    }

    Result<void> configure(Quality q, Size output) override {
        const auto render = optimalRenderSize(q, output);
        if (!render) {
            return std::unexpected(render.error());
        }
        if (made_ && *render == render_ && output == output_) {
            return {};
        }
        render_ = *render;
        output_ = output;
        return remake();
    }

protected:
    // Makes the scaler for render_ and output_; the one before goes when the GPU is done with it.
    virtual Result<void> make() = 0;
    virtual id<NSObject> take() = 0; // the scaler, which the object forgets

    Result<void> remake() {
        release();
        @autoreleasepool {
            auto done = make();
            made_ = done.has_value();
            return done;
        }
    }
    void release() { // also from the destructors
        if (const id<NSObject> old = take()) {
            foreign_.defer([old] { (void)old; });
        }
        made_ = false;
    }

    Result<void> check(const Frame& f) const {
        if (!made_) {
            return std::unexpected(error(rhi::kExitUsage, "record() before configure()"));
        }
        if (f.render != render_ || f.outputSize != output_) {
            return std::unexpected(error(rhi::kExitUsage, "a frame of another size than configure() got"));
        }
        return {};
    }

    // The texture, when it has the usage that the scaler asks for: the validation layer would end the process otherwise.
    Result<id<MTLTexture>> texture(rhi::TextureHandle handle, MTLTextureUsage usage, const char* name) {
        const auto t = foreign_.texture(handle);
        if (!t) {
            return std::unexpected(t.error());
        }
        const id<MTLTexture> native = (__bridge id<MTLTexture>)t->metalTexture;
        if ((native.usage & usage) != usage) {
            return std::unexpected(error(rhi::kExitUsage, std::format("the {} texture has the usage {:#x}, the scaler needs {:#x}", name,
                                                                      uint64_t(native.usage), uint64_t(usage))));
        }
        return native;
    }

    const id<MTLDevice> device_;
    rhi::IForeignAccess& foreign_;
    Size render_, output_;

private:
    bool made_ = false;
};

class Spatial final : public MetalFx {
public:
    using MetalFx::MetalFx;
    ~Spatial() override { release(); }

    bool spatial() const override { return true; }

    Result<void> record(rhi::ICommandList& cmd, const Frame& f) override {
        if (auto r = check(f); !r) {
            return r;
        }
        @autoreleasepool {
            const auto color = texture(f.color, scaler_.colorTextureUsage, "colour");
            const auto output = texture(f.output, scaler_.outputTextureUsage, "output");
            if (!color || !output) {
                return std::unexpected((color ? output : color).error());
            }
            scaler_.colorTexture = *color;
            scaler_.outputTexture = *output;
            scaler_.inputContentWidth = render_.width;
            scaler_.inputContentHeight = render_.height;
            auto done = foreign_.record(cmd, [&](const rhi::ForeignCommands& c) -> Result<void> {
                [scaler_ encodeToCommandBuffer:(__bridge id<MTLCommandBuffer>)c.metalCommandBuffer];
                return {};
            });
            scaler_.colorTexture = nil; // the command buffer keeps them until it has run
            scaler_.outputTexture = nil;
            return done;
        }
    }

private:
    Result<void> make() override {
        MTLFXSpatialScalerDescriptor* d = [[MTLFXSpatialScalerDescriptor alloc] init];
        d.colorTextureFormat = d.outputTextureFormat = MTLPixelFormatRGBA16Float;
        d.inputWidth = render_.width;
        d.inputHeight = render_.height;
        d.outputWidth = output_.width;
        d.outputHeight = output_.height;
        // MTLFXSpatialScaler.h: "light linear data outside the 0-1 range. In this case a reversible tonemapping operation will be done
        // internally to convert to a 0-1 range."
        d.colorProcessingMode = MTLFXSpatialScalerColorProcessingModeHDR;
        scaler_ = [d newSpatialScalerWithDevice:device_];
        if (!scaler_) {
            return std::unexpected(error(rhi::kExitUsage, std::format("no spatial scaler from {} x {} to {} x {}", render_.width,
                                                                      render_.height, output_.width, output_.height)));
        }
        return {};
    }
    id<NSObject> take() override { return std::exchange(scaler_, nil); }

    id<MTLFXSpatialScaler> scaler_ = nil;
};

// The conventions come from MTLFXTemporalScaler.h (macOS SDK 15.5) and from Apple's sample "Applying temporal antialiasing and
// upscaling using MetalFX".
//
// Jitter. The header: "The jitter offset property indicates the pixel offset to sample in order to return to the frame's reference
// frame." A point that belongs at pixel p is drawn at p + Frame::jitterPixels, so p + jitterPixels is where to sample: the value
// as it is, x right, y down. The sample does the same: it moves the projection by -2 * jitter / size in clip space with y turned
// round, which moves the image by that jitter in texture coordinates, and gives the same value to jitterOffsetX and Y.
//
// Motion. The header: "The expectation for a 1.0 scale factor is that each pixel's motion vector will point to where that pixel
// was in the prior frame. Assuming standard Metal device coordinates (0,0 is upper left in the framebuffer), the motion vectors
// for an object that moved down and to the right in the framebuffer texture by 10 pixels would be -10,-10." Ours are uv(current)
// - uv(previous), +10 / size for that object: the scale is minus the render size.
class Temporal final : public MetalFx {
public:
    Temporal(rhi::IDevice& device, TestSigns signs) : MetalFx(device), signs_(signs) {}
    ~Temporal() override { release(); }

    Result<void> record(rhi::ICommandList& cmd, const Frame& f) override {
        if (auto r = check(f); !r) {
            return r;
        }
        // Whether there is a mask is a property of the descriptor, known only from the first frame on.
        if (const bool masked = bool(f.reactive) && maskSupported(); masked != masked_) {
            masked_ = masked;
            if (auto r = remake(); !r) {
                return r;
            }
        }
        @autoreleasepool {
            struct Input {
                rhi::TextureHandle handle;
                MTLTextureUsage usage;
                const char* name;
                id<MTLTexture> native;
            };
            std::array<Input, 4> inputs{{{f.color, scaler_.colorTextureUsage, "colour", nil},
                                         {f.depth, scaler_.depthTextureUsage, "depth", nil},
                                         {f.motion, scaler_.motionTextureUsage, "motion", nil},
                                         {f.output, scaler_.outputTextureUsage, "output", nil}}};
            for (Input& i : inputs) {
                const auto t = texture(i.handle, i.usage, i.name);
                if (!t) {
                    return std::unexpected(t.error());
                }
                i.native = *t;
            }
            if (masked_) {
                if (@available(macOS 14.4, iOS 17.4, *)) {
                    const auto t = texture(f.reactive, scaler_.reactiveTextureUsage, "reactive");
                    if (!t) {
                        return std::unexpected(t.error());
                    }
                    scaler_.reactiveMaskTexture = *t; // "A value greater than 0.0f applies a bias towards the current frame"
                }
            }
            scaler_.colorTexture = inputs[0].native;
            scaler_.depthTexture = inputs[1].native;
            scaler_.motionTexture = inputs[2].native;
            scaler_.outputTexture = inputs[3].native;
            scaler_.inputContentWidth = render_.width;
            scaler_.inputContentHeight = render_.height;
            scaler_.jitterOffsetX = f.jitterPixels[0] * signs_.jitter;
            scaler_.jitterOffsetY = f.jitterPixels[1] * signs_.jitter;
            scaler_.motionVectorScaleX = -float(render_.width) * signs_.motion;
            scaler_.motionVectorScaleY = -float(render_.height) * signs_.motion;
            scaler_.depthReversed = NO; // the default is YES
            scaler_.reset = f.reset || fresh_;
            auto done = foreign_.record(cmd, [&](const rhi::ForeignCommands& c) -> Result<void> {
                [scaler_ encodeToCommandBuffer:(__bridge id<MTLCommandBuffer>)c.metalCommandBuffer];
                return {};
            });
            scaler_.colorTexture = scaler_.depthTexture = scaler_.motionTexture = scaler_.outputTexture = nil;
            if (@available(macOS 14.4, iOS 17.4, *)) {
                scaler_.reactiveMaskTexture = nil;
            }
            fresh_ = fresh_ && !done;
            return done;
        }
    }

private:
    static bool maskSupported() {
        if (@available(macOS 14.4, iOS 17.4, *)) {
            return true;
        }
        return false;
    }

    Result<void> make() override {
        if (@available(macOS 14.0, iOS 17.0, *)) {
            const float scale = float(output_.width) / float(render_.width);
            const float most = [MTLFXTemporalScalerDescriptor supportedInputContentMaxScaleForDevice:device_];
            if (scale > most * 1.01f) { // the render size is rounded
                return std::unexpected(error(rhi::kExitUsage, std::format("the temporal scaler scales at most {:.1f}x here", most)));
            }
        }
        MTLFXTemporalScalerDescriptor* d = [[MTLFXTemporalScalerDescriptor alloc] init];
        d.colorTextureFormat = d.outputTextureFormat = MTLPixelFormatRGBA16Float;
        d.depthTextureFormat = MTLPixelFormatDepth32Float;
        d.motionTextureFormat = MTLPixelFormatRG16Float;
        d.inputWidth = render_.width;
        d.inputHeight = render_.height;
        d.outputWidth = output_.width;
        d.outputHeight = output_.height;
        d.autoExposureEnabled = YES; // as the other SDKs: the colour is without r.Exposure
        if (masked_) {
            if (@available(macOS 14.4, iOS 17.4, *)) {
                d.reactiveMaskTextureEnabled = YES;
                d.reactiveMaskTextureFormat = MTLPixelFormatR8Unorm;
            }
        }
        scaler_ = [d newTemporalScalerWithDevice:device_];
        if (!scaler_) {
            return std::unexpected(error(rhi::kExitUsage, std::format("no temporal scaler from {} x {} to {} x {}", render_.width,
                                                                      render_.height, output_.width, output_.height)));
        }
        fresh_ = true;
        return {};
    }
    id<NSObject> take() override { return std::exchange(scaler_, nil); }

    const TestSigns signs_;
    id<MTLFXTemporalScaler> scaler_ = nil;
    bool masked_ = false;
    bool fresh_ = true; // no frame was recorded with the scaler
};

Status probe(rhi::IDevice& device, const Options& options) {
    if (std::string why = reason::unsupportedDevice(Kind::MetalFx, device.caps()); !why.empty()) {
        Status s;
        s.reason = std::move(why);
        return s;
    }
    @autoreleasepool {
        return metalFxStatus(readSupport(nativeDevice(device)), options.metalFxTemporal);
    }
}

Result<std::unique_ptr<IUpscaler>> create(rhi::IDevice& device, const Options& options) {
    const Status s = probe(device, options);
    if (!s.available) {
        return std::unexpected(Error{rhi::kExitUsage, s.reason});
    }
    if (s.spatial) {
        return std::make_unique<Spatial>(device);
    }
    return std::make_unique<Temporal>(device, options.signs);
}

} // namespace

} // namespace eng::upscale::detail

#else

namespace eng::upscale::detail {

namespace {

Status probe(rhi::IDevice& device, const Options&) {
    Status s;
    s.reason = reason::unsupportedDevice(Kind::MetalFx, device.caps());
    if (s.reason.empty()) {
        s.reason = reason::metalFxSimulator();
    }
    return s;
}

Result<std::unique_ptr<IUpscaler>> create(rhi::IDevice& device, const Options& options) {
    return std::unexpected(Error{rhi::kExitUsage, probe(device, options).reason});
}

} // namespace

} // namespace eng::upscale::detail

#endif

namespace eng::upscale::detail {

Provider metalFxProvider() {
    return {.kind = Kind::MetalFx, .probe = probe, .create = create, .vulkanNeeds = []() -> rhi::IVulkanNeeds* { return nullptr; }};
}

} // namespace eng::upscale::detail
