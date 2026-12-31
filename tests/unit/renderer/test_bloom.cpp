// Bloom (plan F8 Task 6; engine/renderer/Bloom.h, PostChain.h).
//
//   renderer_bloom_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12 [doctest options]
//                                                                 (ctest unit.renderer.bloom.<backend>)
//
// The images are made here (RGBA16_FLOAT) and run through the post chain into a target of the same format, without tonemap
// operator, exposure and encoding: what comes out is linear light. Its own process: it sets cvars at Console.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "RendererTestMain.h"
#include "renderer/Bloom.h"
#include "renderer/PostChain.h"
#include "renderer/RenderSettings.h"

#include <cmath>
#include <limits>

using namespace facade_test;
using namespace eng::renderer;
namespace rhi = eng::rhi;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_bloom_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12", "metal"}, g_desc);
}

namespace {

double fromHalf(uint16_t h) {
    const int e = (h >> 10) & 31, m = h & 1023;
    const double v = e == 0 ? std::ldexp(m, -24) : e == 31 ? (m ? std::nan("") : HUGE_VAL) : std::ldexp(1024 + m, e - 25);
    return h & 0x8000 ? -v : v;
}
uint16_t toHalf(double v) { // rounds down; NaN, infinite and 0 .. 65504
    if (std::isnan(v)) {
        return 0x7e00;
    }
    if (std::isinf(v)) {
        return 0x7c00;
    }
    if (v < std::ldexp(1.0, -14)) {
        return uint16_t(std::ldexp(v, 24));
    }
    int e = 0;
    const double m = std::frexp(v, &e); // [0.5, 1)
    return uint16_t(((e + 14) << 10) | (int(std::ldexp(m, 11)) - 1024));
}

using Rgb = std::array<double, 3>;
struct Picture {
    uint32_t w = 0, h = 0;
    std::vector<Rgb> texels;
    Picture(uint32_t width, uint32_t height, const Rgb& c) : w(width), h(height), texels(size_t(width) * height, c) {}
    Rgb& at(uint32_t x, uint32_t y) { return texels[size_t(y) * w + x]; }
    const Rgb& at(uint32_t x, uint32_t y) const { return texels[size_t(y) * w + x]; }
    double sum(size_t c) const {
        double s = 0;
        for (const Rgb& t : texels) {
            s += t[c];
        }
        return s;
    }
};

struct Chain {
    std::unique_ptr<rhi::IDevice> d;
    std::unique_ptr<TransientPool> pool;
    std::unique_ptr<PostChain> post;
    FrameGraph::Stats stats;

    Chain() {
        rhi::DeviceDesc dd;
        dd.backend = g_desc.backend;
        dd.warp = g_desc.warp;
        dd.gpuValidation = g_desc.gpuValidation;
        dd.d3d11FeatureLevelCap = g_desc.d3d11FeatureLevelCap;
        auto dev = rhi::createDevice(dd);
        REQUIRE(dev.has_value());
        d = std::move(*dev);
        pool = std::make_unique<TransientPool>(*d);
        auto p = PostChain::create(*d, u8(ENG_TEST_SHADER_LIB_DIR));
        REQUIRE(p.has_value());
        post = std::move(*p);
    }
    ~Chain() {
        post.reset();
        pool.reset();
        REQUIRE(d->submitAndWait().has_value());
        CHECK(d->validationErrorCount() == 0);
    }
    Picture run(const Picture& in, uint32_t quality, float intensity) {
        std::vector<uint16_t> halves;
        halves.reserve(in.texels.size() * 4);
        for (const Rgb& t : in.texels) {
            for (const double v : {t[0], t[1], t[2], 1.0}) {
                halves.push_back(toHalf(v));
            }
        }
        rhi::TextureDesc td = postTexture({in.w, in.h}, rhi::Format::RGBA16_FLOAT);
        const rhi::SubresourceData data{std::as_bytes(std::span(halves)), 0};
        auto source = d->createTexture(td, {&data, 1});
        REQUIRE_MESSAGE(source.has_value(), (source ? std::string() : source.error().message));
        td.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc;
        auto target = d->createTexture(td);
        REQUIRE(target.has_value());
        rhi::ResourceState sourceState = rhi::ResourceState::ShaderRead, targetState = rhi::ResourceState::Undefined;

        rhi::ICommandList& cmd = d->beginFrame();
        FrameGraph graph(*d, *pool);
        UpscalerInputs inputs;
        inputs.color = graph.import("picture", *source, &sourceState, std::nullopt, {in.w, in.h});
        inputs.renderSize = inputs.outputSize = {in.w, in.h};
        PostSettings settings;
        settings.forceHdr = true;
        settings.bloomQuality = quality;
        settings.bloomIntensity = intensity;
        FrameParams frame;
        frame.gammaEncode = false;
        frame.tonemap = uint32_t(TonemapOp::None);
        const FgTexture out = graph.import("target", *target, &targetState, rhi::ResourceState::CopySrc, {in.w, in.h});
        auto added = post->addPasses(graph, inputs, out, rhi::Format::RGBA16_FLOAT, settings, frame);
        REQUIRE_MESSAGE(added.has_value(), (added ? std::string() : added.error().message));
        const eng::Result<void> r = graph.execute(cmd);
        stats = graph.stats();
        pool->endFrame();
        REQUIRE(d->submitAndWait().has_value());
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        auto bytes = d->readbackSubresource(*target, 0, 0);
        REQUIRE(bytes.has_value());
        Picture result(in.w, in.h, {});
        for (size_t i = 0; i < result.texels.size(); ++i) {
            for (size_t c = 0; c < 3; ++c) {
                uint16_t h = 0;
                std::memcpy(&h, bytes->data() + (i * 4 + c) * 2, 2);
                result.texels[i][c] = fromHalf(h);
            }
        }
        d->destroy(*source);
        d->destroy(*target);
        return result;
    }
};

double worst(const Picture& a, const Picture& b) {
    double w = 0;
    for (size_t i = 0; i < a.texels.size(); ++i) {
        for (size_t c = 0; c < 3; ++c) {
            const double d = std::abs(a.texels[i][c] - b.texels[i][c]);
            w = d <= w ? w : std::isnan(d) ? HUGE_VAL : d;
        }
    }
    return w;
}

} // namespace

TEST_SUITE("renderer.bloom") {

TEST_CASE("bloomPlan: levels by quality, none without a texel") {
    CHECK(bloomPlan(0, {2560, 1440}).levels == 0);
    CHECK(bloomPlan(1, {2560, 1440}).levels == 3);
    CHECK(bloomPlan(2, {2560, 1440}).levels == 5);
    CHECK(bloomPlan(3, {2560, 1440}).levels == 6);
    CHECK(bloomPlan(9, {2560, 1440}).levels == 6);
    CHECK(bloomPlan(3, {1, 1}).levels == 0);
    CHECK(bloomPlan(3, {2560, 1}).levels == 0);
    CHECK(bloomPlan(3, {3, 3}).levels == 1);
    CHECK(bloomPlan(3, {63, 200}).levels == 5);
    for (uint32_t quality = 1; quality <= 3; ++quality) {
        for (uint32_t w = 1; w < 80; ++w) {
            const BloomPlan p = bloomPlan(quality, {w, 40});
            CHECK((std::min(w, 40u) >> p.levels) >= 1);
            CHECK(p.karis == (p.levels > 0));
        }
    }
}

TEST_CASE("resolvePostSettings: r.Bloom.Quality and r.Bloom.Intensity, quality 1 at T0") {
    (void)renderCVars();
    rhi::DeviceCaps t2, t0;
    t2.tier = 2;
    t0.tier = 0;
    CHECK(resolvePostSettings(t2).bloomQuality == 0); // the pins
    CHECK(resolvePostSettings(t2).bloomIntensity == 0.04f);
    auto& registry = eng::CVarRegistry::get();
    const eng::CVarValue quality = registry.find("r.Bloom.Quality")->value(), intensity = registry.find("r.Bloom.Intensity")->value();
    REQUIRE(registry.set("r.Bloom.Quality", "3", eng::CVarSource::Console));
    REQUIRE(registry.set("r.Bloom.Intensity", "0.25", eng::CVarSource::Console));
    CHECK(resolvePostSettings(t2).bloomQuality == 3);
    CHECK(resolvePostSettings(t0).bloomQuality == 1);
    CHECK(resolvePostSettings(t2).bloomIntensity == 0.25f);
    CHECK(resolvePostSettings(t2).hdrPath());
    (void)registry.find("r.Bloom.Quality")->set(quality, eng::CVarSource::Console);
    (void)registry.find("r.Bloom.Intensity")->set(intensity, eng::CVarSource::Console);
}

TEST_CASE("the number of passes") {
    Chain c;
    const Picture grey(2560, 1440, {0.5, 0.5, 0.5});
    (void)c.run(grey, 0, 0.04f);
    CHECK(c.stats.passes == 1); // tonemap
    CHECK(c.stats.transients == 0);
    (void)c.run(grey, 1, 0.04f);
    CHECK(c.stats.passes == 1 + 3 + 2);
    (void)c.run(grey, 2, 0.04f);
    CHECK(c.stats.passes == 1 + 5 + 4);
    (void)c.run(grey, 3, 0.04f);
    CHECK(c.stats.passes == 1 + 11); // tonemap; 6 steps down, 5 up
    CHECK(c.stats.transients == 11);
}

TEST_CASE("a constant image stays constant") {
    Chain c;
    for (const auto& [w, h] : {std::pair{256u, 128u}, {173u, 91u}, {3u, 3u}, {2u, 7u}, {1u, 1u}}) {
        for (const Rgb& color : {Rgb{0.25, 0.5, 0.75}, Rgb{12.0, 3.0, 0.0}}) {
            CAPTURE(w);
            CAPTURE(h);
            const Picture in(w, h, color);
            for (uint32_t quality = 1; quality <= 3; ++quality) {
                CHECK(worst(c.run(in, quality, 1.0f), in) <= std::max(1.0, color[0]) / 255.0);
            }
        }
    }
}

TEST_CASE("a bright pixel spreads evenly and the light stays") {
    Chain c;
    constexpr uint32_t kN = 256;
    for (uint32_t quality = 1; quality <= 3; ++quality) {
        CAPTURE(quality);
        for (const double bright : {1.0, 4.0, 1000.0}) {
            CAPTURE(bright);
            Picture in(kN, kN, {0, 0, 0});
            in.at(121, 121) = {bright, bright, bright};
            const Picture out = c.run(in, quality, 0.04f);
            CHECK(out.at(121, 121)[0] < bright);
            for (const uint32_t step : {2u, 6u}) { // it reaches its neighbours
                CHECK(out.at(121 + step, 121)[0] > 0);
                CHECK(out.at(121, 121 - step)[0] > 0);
            }
            // The first step down holds a single very bright pixel back (against flicker): that light is missing.
            const double kept = out.sum(0) / in.sum(0);
            MESSAGE("quality " << quality << ", a pixel of " << bright << ": " << kept << " of the light is left");
            CHECK(kept <= 1.02);
            CHECK(kept >= (bright <= 4.0 ? 0.98 : 0.96));
            // Symmetric: transposed in place, and mirrored with the mirrored picture.
            double error = 0, most = 0;
            Picture mirrored(kN, kN, {0, 0, 0});
            mirrored.at(kN - 1 - 121, 121) = {bright, bright, bright};
            const Picture other = c.run(mirrored, quality, 0.04f);
            for (uint32_t y = 0; y < kN; ++y) {
                for (uint32_t x = 0; x < kN; ++x) {
                    error = std::max(error, std::abs(out.at(x, y)[0] - out.at(y, x)[0]));
                    error = std::max(error, std::abs(out.at(x, y)[0] - other.at(kN - 1 - x, y)[0]));
                    most = std::max(most, x == 121 && y == 121 ? 0.0 : out.at(x, y)[0]);
                }
            }
            CHECK(most > 0);
            CHECK(error <= 0.01 * most);
        }
    }
    // A bright area, not a single pixel: nothing is held back but at its border.
    Picture area(kN, kN, {0.1, 0.1, 0.1});
    for (uint32_t y = 100; y < 150; ++y) {
        for (uint32_t x = 90; x < 160; ++x) {
            area.at(x, y) = {5, 5, 5};
        }
    }
    CHECK(c.run(area, 3, 0.04f).sum(0) == doctest::Approx(area.sum(0)).epsilon(0.02));
}

TEST_CASE("NaN and infinite pixels do not spread") {
    Chain c;
    Picture clean(128, 128, {0.2, 0.3, 0.4});
    Picture in = clean;
    const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    in.at(40, 40) = {nan, nan, nan};
    in.at(41, 80) = {nan, 0.3, inf};
    const Picture out = c.run(in, 3, 0.5f), want = c.run(clean, 3, 0.5f);
    for (uint32_t y = 0; y < in.h; ++y) {
        for (uint32_t x = 0; x < in.w; ++x) {
            if (std::max(std::abs(int(x) - 40), std::abs(int(y) - 40)) == 0 || (x == 41 && y == 80)) {
                continue; // the pixel itself is the tonemap pass's
            }
            for (size_t k = 0; k < 3; ++k) {
                REQUIRE(std::isfinite(out.at(x, y)[k]));
                REQUIRE(out.at(x, y)[k] <= 1000.0); // an infinite pixel counts as 65504, held back by its luma
            }
        }
    }
    // The NaN pixel alone is a dark spot at most.
    Picture one = clean;
    one.at(64, 64) = {nan, nan, nan};
    const Picture dark = c.run(one, 3, 0.5f);
    for (uint32_t y = 0; y < in.h; ++y) {
        for (uint32_t x = 0; x < in.w; ++x) {
            if (x != 64 || y != 64) {
                CHECK(std::abs(dark.at(x, y)[1] - want.at(x, y)[1]) <= 0.05);
            }
        }
    }
}

TEST_CASE("r.Bloom.Intensity mixes linearly") {
    Chain c;
    Picture in(64, 64, {0.1, 0.1, 0.1});
    for (uint32_t x = 20; x < 30; ++x) {
        in.at(x, 33) = {2, 1, 0.5};
    }
    CHECK(worst(c.run(in, 2, 0.0f), in) <= 1e-3);
    const Picture bloom = c.run(in, 2, 1.0f), half = c.run(in, 2, 0.5f);
    Picture mean = in;
    for (size_t i = 0; i < mean.texels.size(); ++i) {
        for (size_t k = 0; k < 3; ++k) {
            mean.texels[i][k] = 0.5 * (in.texels[i][k] + bloom.texels[i][k]);
        }
    }
    CHECK(worst(bloom, in) > 0.5);
    CHECK(worst(half, mean) <= 2e-3);
}

TEST_CASE("through the facade: passes, and light around an emissive surface") {
    Fixture f = open(sample("EmissiveStrengthTest"));
    REQUIRE(f.r->settings().set("r.Background.Color", "0,0,0"));
    REQUIRE(f.r->settings().set("r.HDR.Force", "1", eng::CVarSource::Console));
    const eng::Image off = render(f);
    const uint32_t passes = f.r->frameStats().graphPasses;
    REQUIRE(f.r->settings().set("r.Bloom.Quality", "3", eng::CVarSource::Console));
    const eng::Image on = render(f);
    const bool t0 = g_desc.d3d11FeatureLevelCap == 0xa000;
    CHECK(f.r->frameStats().graphPasses == passes + (t0 ? 5 : 11));
    CHECK(f.r->frameStats().sceneRebuilds == 0);
    size_t brighter = 0;
    for (size_t i = 0; i < off.rgba8.size(); i += 4) {
        const int before = off.rgba8[i] + off.rgba8[i + 1] + off.rgba8[i + 2], after = on.rgba8[i] + on.rgba8[i + 1] + on.rgba8[i + 2];
        brighter += before < 30 && after > before + 15 ? 1 : 0;
    }
    CHECK(brighter > 200);
    REQUIRE(f.r->settings().set("r.Bloom.Quality", "0", eng::CVarSource::Console));
    CHECK(render(f).rgba8 == off.rgba8);
    CHECK(f.r->frameStats().graphPasses == passes);
    REQUIRE(f.r->settings().set("r.HDR.Force", "0", eng::CVarSource::Console));
    done(f);
}

} // TEST_SUITE
