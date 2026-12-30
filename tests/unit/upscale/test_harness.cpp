// The harness of the upscaler tests tests itself (plan F9 Task 3): an exact temporal upscaler, written with plain RHI passes,
// must rebuild the pattern from the jittered inputs, and must fail when the sign of the jitter or of the motion is wrong.
// Suite upscale.harness: ctest unit.upscale.harness.<vulkan | d3d11 | d3d12>.
#include "Averager.h"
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

namespace {

std::unique_ptr<rhi::IDevice> makeDevice() {
    return must(rhi::createDevice(deviceDesc()));
}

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
    for (const Pattern pattern : {Pattern::Constant, Pattern::A, Pattern::B, Pattern::Box}) {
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
