// The harness of the upscaler tests tests itself (plan F9 Task 3): an exact temporal upscaler, written with plain RHI passes,
// must rebuild the pattern from the jittered inputs, and must fail when the sign of the jitter or of the motion is wrong.
// Suite upscale.harness: ctest unit.upscale.harness.<vulkan | d3d11 | d3d12>.
#include "UpscaleHarness.h"

#include "renderer/Jitter.h"
#include "rhi/ShaderLibrary.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace eng;
using namespace eng::upscale;
using namespace eng::upscale::test;
using rhi::ResourceState;
using rhi::TextureUsage;

namespace {

template <class T>
T must(Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}

std::unique_ptr<rhi::IDevice> makeDevice() {
    return must(rhi::createDevice(deviceDesc()));
}

// Puts every input texel back to where its scene point is in the last frame of the run and averages what falls into an output
// pixel. A pixel without a sample shows the nearest texel of the last input.
class Averager final : public IUpscaler {
public:
    enum class Show : uint8_t {
        Average,
        Inputs, // (depth, motion.x, motion.y, reactive) of the last frame
    };
    // `frames`: the length of the run. The signs are used as an SDK adapter uses them: on the values of Frame.
    Averager(rhi::IDevice& device, const Run& r, Show show = Show::Average)
        : device_(device), signs_(r.signs), frames_(r.frames), show_(show) {
        using rhi::Format;
        average_ = pipeline("PSAverage", {Format::RGBA16_FLOAT, Format::RGBA16_FLOAT}, true);
        resolve_ = pipeline("PSResolve", {Format::RGBA16_FLOAT}, false);
        inputs_ = pipeline("PSInputs", {Format::RGBA16_FLOAT}, false);
    }
    ~Averager() override {
        freeTextures();
        for (const rhi::PipelineHandle p : {average_, resolve_, inputs_}) {
            device_.destroy(p);
        }
    }

    std::vector<Frame> seen;
    std::string failWith;  // record() returns this error
    bool onlyLast = false; // no average: every frame starts anew
    Quality configured = Quality::Native;

    Kind kind() const override { return Kind::None; }
    Result<Size> optimalRenderSize(Quality q, Size output) override { return renderSize(q, output); }
    Result<void> configure(Quality q, Size output) override {
        configured = q;
        if (output == size_) {
            return {};
        }
        size_ = output;
        fresh_ = true;
        freeTextures();
        for (rhi::TextureHandle& t : sums_) {
            rhi::TextureDesc d;
            d.width = output.width;
            d.height = output.height;
            d.format = rhi::Format::RGBA16_FLOAT;
            d.usage = TextureUsage::RenderTarget | TextureUsage::Sampled;
            d.debugName = "averager";
            t = must(device_.createTexture(d));
        }
        return {};
    }

    Result<void> record(rhi::ICommandList& cmd, const Frame& f) override {
        if (!failWith.empty()) {
            return std::unexpected(Error{5, failWith});
        }
        const bool first = std::exchange(fresh_, false);
        seen.push_back(f);
        std::vector<rhi::TextureHandle> inputs = {f.color, f.depth, f.motion};
        if (f.reactive) {
            inputs.push_back(f.reactive);
        }
        barrier(cmd, inputs, ResourceState::ComputeRead, ResourceState::ShaderRead);
        const float left = float(frames_ - seen.size());
        const float params[8] = {float(f.render.width),
                                 float(f.render.height),
                                 float(f.outputSize.width),
                                 float(f.outputSize.height),
                                 f.jitterPixels[0] * signs_.jitter,
                                 f.jitterPixels[1] * signs_.jitter,
                                 signs_.motion * left,
                                 0.0f};
        const rhi::BufferBinding cb = device_.allocTransient(sizeof(params));
        REQUIRE(cb.buffer);
        std::memcpy(cb.cpu, params, sizeof(params));

        const std::vector<rhi::TextureHandle> sums(sums_.begin(), sums_.end());
        barrier(cmd, sums, first ? ResourceState::Undefined : ResourceState::ShaderRead, ResourceState::RenderTarget);
        const rhi::LoadOp load = first || onlyLast || f.reset ? rhi::LoadOp::Clear : rhi::LoadOp::Load;
        draw(cmd, average_, sums, load, f.outputSize, {{"AverageParams", cb}, {"colorTexture", f.color}, {"motionTexture", f.motion}});
        barrier(cmd, sums, ResourceState::RenderTarget, ResourceState::ShaderRead);

        barrier(cmd, {f.output}, ResourceState::ComputeWrite, ResourceState::RenderTarget);
        if (show_ == Show::Average) {
            draw(cmd, resolve_, {f.output}, rhi::LoadOp::Clear, f.outputSize,
                 {{"AverageParams", cb}, {"colorTexture", f.color}, {"sumTexture", sums_[0]}, {"countTexture", sums_[1]}});
        } else {
            draw(cmd, inputs_, {f.output}, rhi::LoadOp::Clear, f.outputSize,
                 {{"AverageParams", cb}, {"depthTexture", f.depth}, {"motionTexture", f.motion},
                  {"reactiveTexture", f.reactive ? f.reactive : f.depth}});
        }
        barrier(cmd, {f.output}, ResourceState::RenderTarget, ResourceState::ComputeWrite);
        barrier(cmd, inputs, ResourceState::ShaderRead, ResourceState::ComputeRead);
        return {};
    }

private:
    rhi::PipelineHandle pipeline(const char* ps, std::vector<rhi::Format> formats, bool add) {
        const auto shader = [&](const char* entry) {
            return must(device_.createShader(must(rhi::ShaderLibrary::load(rhi::pathFromUtf8(ENG_TEST_RHI_SHADER_DIR), "upscale_pattern",
                                                                           entry, device_.caps().backend, "default"))));
        };
        rhi::GraphicsPipelineDesc pd;
        pd.vs = shader("VSFull");
        pd.ps = shader(ps);
        pd.blend.assign(formats.size(), {add, add}); // the shader writes alpha 0: a sum
        pd.colorFormats = std::move(formats);
        pd.debugName = ps;
        const rhi::PipelineHandle p = must(device_.createGraphicsPipeline(pd));
        device_.destroy(pd.vs);
        device_.destroy(pd.ps);
        return p;
    }
    static void barrier(rhi::ICommandList& cmd, const std::vector<rhi::TextureHandle>& textures, ResourceState from, ResourceState to) {
        std::vector<rhi::TextureBarrier> b;
        for (const rhi::TextureHandle t : textures) {
            b.push_back({t, from, to});
        }
        cmd.barrier(std::span<const rhi::TextureBarrier>(b));
    }
    void draw(rhi::ICommandList& cmd, rhi::PipelineHandle p, const std::vector<rhi::TextureHandle>& targets, rhi::LoadOp load, Size size,
              std::vector<rhi::BindGroupEntry> entries) {
        rhi::RenderPassDesc rp;
        for (const rhi::TextureHandle t : targets) {
            rp.colors.push_back({t, load, rhi::StoreOp::Store, {0, 0, 0, 0}});
        }
        const rhi::BindGroupHandle group = must(device_.createBindGroup({p, 3, std::move(entries)}));
        cmd.beginRenderPass(rp);
        cmd.setViewport({0, 0, float(size.width), float(size.height), 0, 1});
        cmd.setScissor({0, 0, size.width, size.height});
        cmd.setPipeline(p);
        cmd.setBindGroup(3, group);
        cmd.draw(3, 1, 0, 0);
        cmd.endRenderPass();
        device_.destroy(group);
    }
    void freeTextures() {
        for (rhi::TextureHandle& t : sums_) {
            if (t) {
                device_.destroy(t);
            }
            t = {};
        }
    }

    rhi::IDevice& device_;
    TestSigns signs_;
    uint32_t frames_;
    Show show_;
    Size size_;
    bool fresh_ = true; // the sums are new textures
    rhi::PipelineHandle average_, resolve_, inputs_;
    std::array<rhi::TextureHandle, 2> sums_{}; // sum of the samples, their number
};

// The Averager as a provider. Its runs with a moving pattern must have 64 frames.
template <int JitterSign, int MotionSign>
Provider averagerProvider() {
    return {
        .kind = Kind::None,
        .probe =
            [](rhi::IDevice&, const Options&) {
                Status s;
                s.available = true;
                return s;
            },
        .create = [](rhi::IDevice& device, const Options& o) -> Result<std::unique_ptr<IUpscaler>> {
            Run r;
            r.frames = 64;
            r.signs = {o.signs.jitter * JitterSign, o.signs.motion * MotionSign};
            return std::make_unique<Averager>(device, r);
        },
        .vulkanNeeds = [] { return static_cast<rhi::IVulkanNeeds*>(nullptr); },
    };
}

ContractOptions averagerContract(std::vector<int> checks) {
    ContractOptions o;
    o.output = {240, 160};
    o.pixelsPerFrame = {0.37f, -0.23f}; // see the motion test
    o.checks = std::move(checks);
    return o;
}

double error(rhi::IDevice& device, const Run& r) {
    Averager a(device, r);
    return rms(must(run(device, a, r)), truth(r));
}

} // namespace

TEST_SUITE("upscale.harness") {

TEST_CASE("the inputs are the pattern of the CPU, moved by the jitter") {
    const auto device = makeDevice();
    for (const Pattern pattern : {Pattern::Constant, Pattern::A, Pattern::B}) {
        CAPTURE(int(pattern));
        Run r;
        r.quality = Quality::Native; // one input texel per output pixel: the output is the last input
        r.output = {200, 120};
        r.pixelsPerFrame = {3.25f, -1.5f};
        r.pattern = pattern;
        r.flicker = true;
        for (const uint32_t frames : {1u, 6u}) {
            CAPTURE(frames);
            r.frames = frames;
            Averager a(*device, r);
            a.onlyLast = true;
            const uint32_t last = frames - 1;
            const ImageF want = sampled(r, last, r.output, renderer::jitterOffset(last, jitterPhases(r.quality)));
            const ImageF got = must(run(*device, a, r));
            REQUIRE(got.pixels.size() == want.pixels.size());
            // A sample next to an edge may fall on the other side of it.
            size_t different = 0;
            for (size_t i = 0; i < want.pixels.size(); ++i) {
                bool same = true;
                for (size_t c = 0; c < 3; ++c) {
                    same = same && std::abs(got.pixels[i][c] - want.pixels[i][c]) <= 0.002f * std::max(1.0f, want.pixels[i][c]);
                }
                different += same ? 0 : 1;
            }
            CHECK(different <= want.pixels.size() / 1000);
        }
    }
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("what a frame carries") {
    const auto device = makeDevice();
    Run r;
    r.quality = Quality::Performance;
    r.output = {192, 100};
    r.pixelsPerFrame = {2.0f, -1.5f};
    r.frames = 5;
    r.reset = true;
    r.flicker = r.reactiveMask = true;
    Averager a(*device, r, Averager::Show::Inputs);
    const ImageF got = must(run(*device, a, r));
    CHECK(a.configured == Quality::Performance);
    REQUIRE(a.seen.size() == r.frames);
    for (uint32_t i = 0; i < r.frames; ++i) {
        CAPTURE(i);
        const Frame& f = a.seen[i];
        CHECK(f.render == Size{96, 50});
        CHECK(f.outputSize == r.output);
        CHECK(f.jitterPixels == renderer::jitterOffset(i, jitterPhases(r.quality)));
        CHECK(f.reset == (i == 0));
        CHECK(f.exposure == 1.0f);
        CHECK(f.znear == kZnear);
        CHECK(f.zfar == kZfar);
        CHECK(f.yfov == kYfov);
        CHECK(f.frameMs == kFrameMs);
        CHECK(!f.infiniteFar);
        CHECK(f.reactive);
    }
    size_t masked = 0;
    bool same = true;
    for (const std::array<float, 4>& p : got.pixels) {
        same = same && std::abs(p[0] - kPlaneDepth) < 1e-3f && std::abs(p[1] - 2.0f / 192.0f) < 1e-5f &&
               std::abs(p[2] + 1.5f / 100.0f) < 1e-5f && (p[3] == 0.0f || std::abs(p[3] - 0.9f) < 0.003f); // 229 or 230 of 255
        masked += p[3] != 0.0f ? 1 : 0;
    }
    CHECK(same);
    CHECK(masked > 0);
    CHECK(masked < got.pixels.size() / 10);

    r.reset = r.reactiveMask = false;
    Averager b(*device, r);
    must(run(*device, b, r));
    CHECK(!b.seen.front().reset);
    CHECK(!b.seen.front().reactive);
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("jitter: the average of 64 inputs is the truth, with the wrong sign it is not") {
    // Measured, equal on vulkan, d3d11 and d3d12 (RTX 3070 Ti):  single   average  flipped
    //                                             Performance  0.1008   0.0151   0.1303
    //                                             Quality      0.0978   0.0190   0.0952
    const auto device = makeDevice();
    for (const Quality q : {Quality::Performance, Quality::Quality}) {
        Run r;
        r.quality = q;
        r.output = {240, 160};
        const double single = error(*device, r); // the nearest texel of one input
        r.frames = 64;
        const double average = error(*device, r);
        r.signs.jitter = -1.0f;
        const double flipped = error(*device, r);
        MESSAGE("quality ", int(q), ": single ", single, ", average ", average, ", flipped ", flipped);
        CHECK(average < 0.5 * single);
        CHECK(flipped > 0.5 * single);
    }
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("motion: the average follows a moving pattern, with the wrong sign it does not") {
    // No multiple of a quarter pixel: the movement would step in time with the jitter, so that some output pixels never get a
    // sample. An exact average of 64 frames then has an error of 0.0444 at 0.75, -0.5 and of 0.1177 at 1, 0.
    // Measured on all three backends: single 0.1008, average 0.0142, flipped 0.1693.
    const auto device = makeDevice();
    Run r;
    r.quality = Quality::Performance;
    r.output = {240, 160};
    r.pixelsPerFrame = {0.37f, -0.23f};
    const double single = error(*device, r);
    r.frames = 64;
    const double average = error(*device, r);
    r.signs.motion = -1.0f;
    const double flipped = error(*device, r);
    MESSAGE("single ", single, ", average ", average, ", flipped ", flipped);
    CHECK(average < 0.5 * single);
    CHECK(flipped > 0.5 * single);
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("an error of the upscaler is the error of the run, and the device goes on") {
    const auto device = makeDevice();
    Run r;
    r.output = {64, 64};
    r.frames = 2;
    Averager bad(*device, r);
    bad.failWith = "no such luck";
    const auto failed = run(*device, bad, r);
    REQUIRE(!failed.has_value());
    CHECK(failed.error().message == "no such luck");
    Averager good(*device, r);
    CHECK(run(*device, good, r).has_value());
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("the contract holds for the exact upscaler") {
    upscalerContract(averagerProvider<1, 1>(), averagerContract({1, 2, 3, 4, 5, 6, 7, 8, 9}));
}
TEST_CASE("the contract finds a wrong jitter sign" * doctest::should_fail()) {
    upscalerContract(averagerProvider<-1, 1>(), averagerContract({3}));
}
TEST_CASE("the contract finds a wrong motion sign" * doctest::should_fail()) {
    upscalerContract(averagerProvider<1, -1>(), averagerContract({4}));
}

TEST_CASE("rms") {
    Run r;
    r.output = {64, 48};
    const ImageF a = truth(r);
    CHECK(rms(a, a) == 0.0);
    CHECK(rms(bilinear(r), a) > 0.01);
    ImageF b = a;
    b.pixels[0] = {1e6f, 1e6f, 1e6f, 1.0f}; // in the border
    CHECK(rms(a, b) == 0.0);
    b.pixels[size_t(20) * 64 + 20][1] = std::numeric_limits<float>::quiet_NaN();
    CHECK(std::isinf(rms(a, b)));
    CHECK(std::isinf(rms(b, a)));
    r.output = {64, 47};
    CHECK(std::isinf(rms(a, truth(r))));
    r.output = {64, 32};
    CHECK(std::isinf(rms(truth(r), truth(r)))); // nothing inside the border
    r.output = {64, 48};
    r.pattern = Pattern::Constant;
    CHECK(rms(truth(r), bilinear(r)) < 1e-6);
}

} // TEST_SUITE
