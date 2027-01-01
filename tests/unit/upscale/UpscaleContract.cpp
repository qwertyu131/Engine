// upscalerContract (UpscaleHarness.h): the tests that every SDK upscaler must pass (plan F9 Tasks 5 to 7).
#include "UpscaleHarness.h"

#include <doctest/doctest.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#if defined(ENG_RHI_HAS_METAL)
#include "../rhi/MetalNative.h"
#endif

#if defined(_WIN32) || defined(ENG_RHI_HAS_METAL)
#define ENG_TEST_FRAMES 1
#else
#define ENG_TEST_FRAMES 0
#endif

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <utility>

namespace eng::upscale::test {

namespace {

using rhi::ResourceState;
using rhi::TextureHandle;
using rhi::TextureUsage;

template <class T>
T must(Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}
void must(Result<void> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
}

// Ends a frame without waiting for the GPU: a swapchain of size 0. Elsewhere than on Windows and Metal it waits.
class Frames {
public:
    explicit Frames(rhi::IDevice& device) : device_(device) {
#if ENG_TEST_FRAMES
        rhi::SwapchainDesc d;
#ifdef _WIN32
        REQUIRE(window_ != nullptr);
        d.nativeWindow = window_;
#else
        d.nativeWindow = layer_.get();
#endif
        d.vsync = false;
        swapchain_ = must(device.createSwapchain(d));
#endif
    }
#ifdef _WIN32
    ~Frames() { DestroyWindow(window_); } // the device destroys the swapchain
#endif
    Frames(const Frames&) = delete;
    Frames& operator=(const Frames&) = delete;
    void end() {
#if ENG_TEST_FRAMES
        must(device_.present(swapchain_));
#else
        must(device_.submitAndWait());
#endif
    }

private:
    rhi::IDevice& device_;
#ifdef _WIN32
    HWND window_ = CreateWindowExW(0, L"STATIC", L"upscaler contract", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
#elif ENG_TEST_FRAMES
    std::shared_ptr<void> layer_ = rhi::test::metalLayer();
#endif
#if ENG_TEST_FRAMES
    rhi::SwapchainHandle swapchain_;
#endif
};

// One frame with cleared inputs. Everything it uses is destroyed at once, while the frame may still run.
void clearedFrame(rhi::IDevice& device, IUpscaler& upscaler, Quality quality, Size output, Frames& frames) {
    using rhi::Format;
    constexpr TextureUsage kColor = TextureUsage::RenderTarget | TextureUsage::Sampled;
    constexpr TextureUsage kDepth = TextureUsage::DepthStencil | TextureUsage::Sampled;
    const Size render = must(upscaler.optimalRenderSize(quality, output));
    must(upscaler.configure(quality, output));
    const auto texture = [&](Size size, Format format, TextureUsage usage) {
        rhi::TextureDesc d;
        d.width = size.width;
        d.height = size.height;
        d.format = format;
        d.usage = usage;
        d.debugName = "upscaler contract";
        return must(device.createTexture(d));
    };
    Frame f;
    f.color = texture(render, Format::RGBA16_FLOAT, kColor);
    f.depth = texture(render, Format::D32_FLOAT, kDepth);
    f.motion = texture(render, Format::RG16_FLOAT, kColor);
    f.output = texture(output, Format::RGBA16_FLOAT, kColor | TextureUsage::Storage | TextureUsage::CopyDst);
    f.render = render;
    f.outputSize = output;
    f.znear = kZnear;
    f.zfar = kZfar;
    f.yfov = kYfov;
    f.frameMs = kFrameMs;
    rhi::ICommandList& cmd = device.beginFrame();
    const auto barrier = [&](std::vector<rhi::TextureBarrier> b) { cmd.barrier(std::span<const rhi::TextureBarrier>(b)); };
    barrier({{f.color, ResourceState::Undefined, ResourceState::RenderTarget},
             {f.motion, ResourceState::Undefined, ResourceState::RenderTarget},
             {f.depth, ResourceState::Undefined, ResourceState::DepthWrite},
             {f.output, ResourceState::Undefined, ResourceState::ComputeWrite}});
    rhi::RenderPassDesc rp;
    rp.colors.push_back({f.color, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0.18f, 0.18f, 0.18f, 1}});
    rp.colors.push_back({f.motion, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0, 0, 0, 0}});
    rp.depth = {f.depth, rhi::LoadOp::Clear, rhi::StoreOp::Store, kPlaneDepth};
    cmd.beginRenderPass(rp);
    cmd.endRenderPass();
    barrier({{f.color, ResourceState::RenderTarget, ResourceState::ComputeRead},
             {f.motion, ResourceState::RenderTarget, ResourceState::ComputeRead},
             {f.depth, ResourceState::DepthWrite, ResourceState::ComputeRead}});
    const auto recorded = upscaler.record(cmd, f);
    for (const TextureHandle t : {f.color, f.depth, f.motion, f.output}) {
        device.destroy(t);
    }
    frames.end();
    must(recorded);
}

class Contract {
public:
    Contract(const Provider& p, const ContractOptions& o) : p_(p), o_(o) {}

    std::unique_ptr<IUpscaler> make(rhi::IDevice& device, TestSigns signs = {}) const {
        Options options = o_.options;
        options.signs = signs;
        return must(p_.create(device, options));
    }
    Run still(uint32_t frames, Pattern pattern = Pattern::A) const {
        Run r;
        r.quality = o_.quality;
        r.output = o_.output;
        r.frames = frames;
        r.pattern = pattern;
        return r;
    }
    // By a fresh upscaler.
    ImageF fresh(rhi::IDevice& device, const Run& r, TestSigns signs = {}) const {
        const auto upscaler = make(device, signs);
        return must(run(device, *upscaler, r));
    }

    void constant(rhi::IDevice& device) const {
        const Run r = still(32, Pattern::Constant);
        const double error = rms(fresh(device, r), truth(r)); // infinite for a pixel that is not finite
        MESSAGE("constant: ", error);
        CHECK(error <= o_.limits.constant);
    }
    void stillAndJitter(rhi::IDevice& device, bool checkStill, bool checkJitter) const {
        const Run r = still(32 + jitterPhases(o_.quality));
        const ImageF want = truth(r);
        const double error = rms(fresh(device, r), want);
        if (checkStill) {
            const double input = rms(bilinear(r), want);
            MESSAGE("still: ", error, ", bilinear ", input, ", ratio ", error / input);
            CHECK(error < o_.limits.still * input);
        }
        if (checkJitter) {
            const double flipped = rms(fresh(device, r, {-1.0f, 1.0f}), want);
            MESSAGE("jitter: ", error, ", flipped ", flipped, ", ratio ", error / flipped);
            CHECK(error < o_.limits.jitter * flipped);
        }
    }
    void motion(rhi::IDevice& device) const {
        Run r = still(64);
        r.pixelsPerFrame = o_.pixelsPerFrame;
        const ImageF want = truth(r);
        const double error = rms(fresh(device, r), want);
        const double flipped = rms(fresh(device, r, {1.0f, -1.0f}), want);
        MESSAGE("motion: ", error, ", flipped ", flipped, ", bilinear ", rms(bilinear(r), want), ", ratio ", error / flipped);
        CHECK(error < o_.limits.motion * flipped);
    }
    void reset(rhi::IDevice& device) const {
        const Run first = still(32);
        Run second = still(o_.resetFrames, Pattern::B); // few frames: later the history of A is gone anyway
        const ImageF want = truth(second);
        const double freshError = rms(fresh(device, second), want);
        double errors[2]{};
        for (const bool reset : {false, true}) {
            const auto upscaler = make(device);
            must(run(device, *upscaler, first));
            second.reset = reset;
            errors[reset] = rms(must(run(device, *upscaler, second)), want);
        }
        MESSAGE("reset: ", errors[1], ", fresh ", freshError, ", without the reset ", errors[0]);
        CHECK(errors[1] <= o_.limits.reset * freshError);
        CHECK(errors[0] > o_.limits.reset * freshError); // else this check proves nothing
    }
    void sizes(rhi::IDevice& device) const {
        const std::pair<Quality, Size> steps[] = {{Quality::Quality, {1280, 720}},
                                                  {Quality::Performance, {1280, 720}},
                                                  {Quality::Performance, {960, 540}},
                                                  {Quality::Performance, {64, 64}},
                                                  {Quality::Quality, {1280, 720}}};
        struct Want {
            ImageF image;
            double bilinear;
        };
        std::vector<Want> wants;
        const auto runOf = [](const std::pair<Quality, Size>& step) {
            Run r;
            r.quality = step.first;
            r.output = step.second;
            r.frames = 16;
            return r;
        };
        for (const auto& step : steps) {
            Want w{truth(runOf(step)), 0};
            w.bilinear = rms(bilinear(runOf(step)), w.image);
            wants.push_back(std::move(w));
        }
        const auto upscaler = make(device);
        for (uint32_t i = 0; i < o_.repeatSizes; ++i) {
            for (size_t s = 0; s < std::size(steps); ++s) {
                CAPTURE(i);
                CAPTURE(s);
                const double error = rms(must(run(device, *upscaler, runOf(steps[s]))), wants[s].image);
                if (i == 0) {
                    MESSAGE("sizes: step ", s, ": ", error, ", bilinear ", wants[s].bilinear);
                }
                CHECK(error < o_.limits.sizes * wants[s].bilinear); // the pattern fills the output of this size
            }
        }
    }
    void after(rhi::IDevice& device) const { fresh(device, still(4)); }
    void teardown() const {
        auto device = makeDevice(p_);
        Frames frames(*device);
        auto upscaler = make(*device);
        clearedFrame(*device, *upscaler, o_.quality, o_.output, frames);
        clearedFrame(*device, *upscaler, o_.quality, {o_.output.width / 2, o_.output.height / 2}, frames);
        clearedFrame(*device, *upscaler, o_.quality, o_.output, frames);
        upscaler.reset();
        CHECK(device->validationErrorCount() == 0);
        device.reset();
    }
    void twice() const {
        const Run r = still(8);
        const ImageF want = truth(r);
        double first = 0;
        for (int i = 0; i < 2; ++i) {
            const auto device = makeDevice(p_);
            const double error = rms(fresh(*device, r), want);
            CHECK(device->validationErrorCount() == 0);
            if (i == 0) {
                first = error;
            }
            CHECK(error == doctest::Approx(first).epsilon(0.05));
        }
        auto a = makeDevice(p_);
        const auto b = makeDevice(p_);
        auto ua = make(*a);
        const auto ub = make(*b);
        CHECK(rms(must(run(*a, *ua, r)), want) == doctest::Approx(first).epsilon(0.05));
        CHECK(rms(must(run(*b, *ub, r)), want) == doctest::Approx(first).epsilon(0.05));
        CHECK(a->validationErrorCount() == 0);
        ua.reset();
        a.reset();
        Run again = r; // the other device goes on
        again.reset = true;
        CHECK(rms(must(run(*b, *ub, again)), want) == doctest::Approx(first).epsilon(0.05));
        CHECK(b->validationErrorCount() == 0);
    }

private:
    const Provider& p_;
    const ContractOptions& o_;
};

} // namespace

std::unique_ptr<rhi::IDevice> makeDevice(const Provider& p) {
    rhi::DeviceDesc desc = deviceDesc();
    rhi::IVulkanNeeds* const needs = p.vulkanNeeds ? p.vulkanNeeds() : nullptr;
    if (needs && desc.backend == rhi::Backend::Vulkan) {
        desc.vulkanNeeds = {&needs, 1};
    }
    return must(rhi::createDevice(desc));
}

void upscalerContract(const Provider& p, const ContractOptions& o) {
    const Contract c(p, o);
    const auto wanted = [&](int check) { return std::ranges::find(o.checks, check) != o.checks.end(); };
    {
        const auto device = makeDevice(p);
        const Status status = p.probe(*device, o.options);
        REQUIRE_MESSAGE(status.available, status.reason);
        CHECK(status.reason.empty());
        MESSAGE("provider: ", status.provider);
        if (wanted(1)) {
            c.constant(*device);
        }
        if (wanted(2) || wanted(3)) {
            c.stillAndJitter(*device, wanted(2), wanted(3));
        }
        if (wanted(4)) {
            c.motion(*device);
        }
        if (wanted(5)) {
            c.reset(*device);
        }
        if (wanted(6)) {
            c.sizes(*device);
        }
        if (wanted(7)) {
            c.after(*device);
        }
        CHECK(device->validationErrorCount() == 0);
    }
    if (wanted(8)) {
        c.teardown();
    }
    if (wanted(9)) {
        c.twice();
    }
}

} // namespace eng::upscale::test
