// The real MetalFX (plan F13 Task 11). What is chosen for which device is tested on every platform: tests/unit/upscale/
// test_resolve.cpp, test_capabilities.cpp, test_upscale_pass.cpp.
//
//   renderer_metalfx_tests --backend=metal [doctest options]        (ctest unit.renderer.metalfx.metal)
//
// A scaler that the device does not have is reported as "NOT RUN: ..."; the paravirtual device of the CI has to give the answers
// that the probe of Task 2 found.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "../upscale/UpscaleHarness.h"
#include "RendererTestMain.h"
#include "golden/Compare.h"
#include "renderer/RenderSettings.h"
#include "upscale/metalfx/MetalFxUpscaler.h"

#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>

#include <algorithm>
#include <cmath>
#include <set>

using namespace facade_test;
namespace rhi = eng::rhi;
namespace up = eng::upscale;
using up::Quality;
using up::test::ImageF;

namespace {

rhi::DeviceDesc g_device;

template <class T>
T must(eng::Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}

up::Provider provider() {
    const auto all = up::providers();
    const auto it = std::ranges::find(all, up::Kind::MetalFx, &up::Provider::kind);
    REQUIRE(it != all.end());
    return *it;
}

up::MetalFxSupport support(rhi::IDevice& device) {
    const id<MTLDevice> d = (__bridge id<MTLDevice>)device.nativeHandles().metalDevice;
    return {true, bool([MTLFXSpatialScalerDescriptor supportsDevice:d]), bool([MTLFXTemporalScalerDescriptor supportsDevice:d]),
            d.name.UTF8String};
}

up::Options spatialOptions() {
    up::Options o;
    o.metalFxTemporal = false;
    return o;
}

struct Cvars { // sets at Console, puts the values back
    std::vector<std::pair<eng::CVar*, eng::CVarValue>> before;
    void set(const char* name, const char* value) {
        (void)eng::renderer::renderCVars();
        eng::CVar* c = eng::CVarRegistry::get().find(name);
        REQUIRE_MESSAGE(c != nullptr, name);
        before.emplace_back(c, c->value());
        REQUIRE(eng::CVarRegistry::get().set(name, value, eng::CVarSource::Console));
    }
    ~Cvars() {
        for (auto it = before.rbegin(); it != before.rend(); ++it) {
            (void)it->first->set(it->second, eng::CVarSource::Console);
        }
    }
};

double flip(const eng::Image& test, const eng::Image& reference) {
    const auto image = [](const eng::Image& i) { return eng::golden::Image{int(i.width), int(i.height), 4, i.rgba8}; };
    const auto r = eng::golden::compare(image(test), image(reference));
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error()));
    return r->flipMean;
}

} // namespace

const rhi::DeviceDesc& eng::upscale::test::deviceDesc() {
    return g_device;
}

int main(int argc, char** argv) {
    g_device.backend = rhi::Backend::Metal;
    return eng::test::rendererTestMain(argc, argv, "renderer_metalfx_tests", {"metal"}, g_desc);
}

TEST_SUITE("renderer.metalfx") {

TEST_CASE("MetalFX: what the device supports") {
    const auto device = must(rhi::createDevice(g_device));
    const up::MetalFxSupport s = support(*device);
    MESSAGE("MetalFX on '" << s.deviceName << "': spatial " << s.spatial << ", temporal " << s.temporal);
    if (s.deviceName == "Apple Paravirtual device") { // plan F13 Task 2, "Results"
        CHECK(s.spatial);
        CHECK(!s.temporal);
    }
    for (const bool temporal : {true, false}) {
        up::Options o;
        o.metalFxTemporal = temporal;
        const up::Status got = provider().probe(*device, o), want = up::metalFxStatus(s, temporal);
        CHECK(got.available == want.available);
        CHECK(got.spatial == want.spatial);
        CHECK(got.provider == want.provider);
        CHECK(got.reason == want.reason);
        CHECK(got.fallback == want.fallback);
        const auto made = provider().create(*device, o);
        REQUIRE(made.has_value() == want.available);
        if (made) {
            CHECK((*made)->spatial() == want.spatial);
        } else {
            CHECK(made.error().message == want.reason);
        }
    }
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("MetalFX spatial: size and mean colour at every quality") {
    const auto device = must(rhi::createDevice(g_device));
    if (!support(*device).spatial) {
        MESSAGE("NOT RUN: no spatial scaler on this device");
        return;
    }
    const auto upscaler = must(provider().create(*device, spatialOptions()));
    for (const Quality q : {Quality::UltraPerformance, Quality::Performance, Quality::Balanced, Quality::Quality,
                            Quality::UltraQuality, Quality::Native}) {
        for (const up::Size output : {up::Size{640, 360}, up::Size{333, 517}}) {
            CAPTURE(std::string(up::qualityName(q)));
            CAPTURE(output.width);
            up::test::Run r;
            r.quality = q;
            r.output = output;
            r.pattern = up::test::Pattern::Constant;
            r.jitter = false;
            CHECK(must(upscaler->optimalRenderSize(q, output)) == up::renderSize(q, output));
            const ImageF flat = must(up::test::run(*device, *upscaler, r));
            REQUIRE(flat.pixels.size() == size_t(output.width) * output.height);
            double worst = 0; // every pixel: the image reaches the last row and column
            for (const auto& p : flat.pixels) {
                for (size_t c = 0; c < 3; ++c) {
                    worst = std::isfinite(p[c]) ? std::max(worst, std::abs(double(p[c]) - 0.18)) : 1e9;
                }
            }
            CHECK(worst < 0.02);
            // The input is the picture without filter, so its mean is that of what the scaler got.
            r.pattern = up::test::Pattern::Box;
            const ImageF box = must(up::test::run(*device, *upscaler, r));
            const ImageF input = up::test::sampled(r, 0, up::renderSize(q, output), {});
            const auto mean = [](const ImageF& i, size_t c) {
                double sum = 0;
                for (const auto& p : i.pixels) {
                    sum += double(p[c]);
                }
                return sum / double(i.pixels.size());
            };
            double off = 0;
            for (size_t c = 0; c < 3; ++c) {
                off = std::max(off, std::abs(mean(box, c) - mean(input, c)));
            }
            MESSAGE(std::string(up::qualityName(q)), " ", output.width, " x ", output.height, ": constant off by ", worst,
                    ", mean colour of the box off by ", off);
            CHECK(off < 0.02);
        }
    }
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("MetalFX spatial: nearer to the native image than the bilinear filter") {
    {
        const auto device = must(rhi::createDevice(g_device));
        if (!support(*device).spatial) {
            MESSAGE("NOT RUN: no spatial scaler on this device");
            return;
        }
    }
    // Performance and 50 % give the same render size. Without the mip bias, TAA and bloom only the scaling is different.
    for (const char* model : {"DamagedHelmet", "TextureCoordinateTest", "BoomBox"}) {
        CAPTURE(std::string(model));
        Cvars cvars;
        cvars.set("r.TAA.Enable", "0");
        cvars.set("r.Bloom.Quality", "0");
        cvars.set("r.HDR.Force", "1");
        cvars.set("r.Upscaler.MipBias", "0");
        cvars.set("r.Upscaler.Quality", "Performance");
        cvars.set("r.Upscale.Filter", "Bilinear");
        Fixture f = open(sample(model));
        REQUIRE(f.r->settings().set("r.Background.Color", "0.2,0.4,0.3"));
        const eng::Image native = render(f);
        cvars.set("r.ScreenPercentage", "50");
        const eng::Image bilinear = render(f);
        CHECK(f.r->frameStats().renderWidth == kSize / 2);
        cvars.set("r.Upscaler.Mode", "MetalFX");
        const eng::Image metalFx = render(f);
        CHECK(f.r->frameStats().renderWidth == kSize / 2);
        const double a = flip(metalFx, native), b = flip(bilinear, native);
        MESSAGE(std::string(model), ": mean FLIP against the native image: MetalFX spatial ", a, ", bilinear ", b);
        CHECK(a < b);
        done(f);
    }
}

TEST_CASE("MetalFX: the renderer with r.Upscaler.Mode = MetalFX") {
    up::MetalFxSupport s;
    {
        const auto device = must(rhi::createDevice(g_device));
        s = support(*device);
    }
    const up::Status want = up::metalFxStatus(s, true);
    Cvars cvars;
    cvars.set("r.Upscaler.Mode", "MetalFX");
    cvars.set("r.Upscaler.Quality", "Quality");
    cvars.set("r.TAA.Enable", "1");
    Fixture f = open(sample("AlphaBlendModeTest"));
    for (int i = 0; i < 4; ++i) {
        (void)render(f);
    }
    CHECK(f.r->frameStats().renderWidth == (want.available ? kSize * 2 / 3 : kSize));
    for (const eng::UpscalerInfo& u : f.r->upscalers()) {
        CHECK(u.active == (u.name == "MetalFX" && want.available));
        if (u.name == "MetalFX") {
            CHECK(u.checked);
            CHECK(u.provider == want.provider);
            CHECK(u.reason == want.reason);
        }
    }
    for (const eng::FeatureStatus& r : f.r->capabilityTable(f.scene)) {
        if (r.feature == "upscaler") {
            MESSAGE("upscaler: ", r.detail);
            CHECK((r.state == eng::FeatureState::Fallback) == !want.fallback.empty());
            CHECK((r.state == eng::FeatureState::Off) == !want.available);
            CHECK(r.detail == (want.available ? want.provider + ", Quality (1.5x)" + (want.fallback.empty() ? "" : "; " + want.fallback)
                                              : want.reason));
        }
    }
    // The size, the quality and the mode change while frames are in flight.
    for (const char* quality : {"Performance", "Native", "Quality"}) {
        cvars.set("r.Upscaler.Quality", quality);
        REQUIRE(f.r->renderFrame().has_value());
        cvars.set("r.Upscaler.Mode", "None");
        REQUIRE(f.r->renderFrame().has_value());
        cvars.set("r.Upscaler.Mode", "MetalFX");
    }
    (void)render(f);
    CHECK(f.r->frameStats().renderWidth == (want.available ? kSize * 2 / 3 : kSize));
    done(f);
}

TEST_CASE("MetalFX: wrong frames are errors, not a stop of the validation layer") {
    const auto device = must(rhi::createDevice(g_device));
    const auto made = provider().create(*device, {});
    if (!made) {
        MESSAGE("NOT RUN: ", made.error().message);
        return;
    }
    up::IUpscaler& upscaler = **made;
    CHECK(!upscaler.optimalRenderSize(Quality::Quality, {0, 64}));
    CHECK(!upscaler.configure(Quality::Quality, {0, 64}));
    const auto texture = [&](uint32_t size, rhi::TextureUsage usage) {
        rhi::TextureDesc d;
        d.width = d.height = size;
        d.format = rhi::Format::RGBA16_FLOAT;
        d.usage = usage;
        return must(device->createTexture(d));
    };
    constexpr rhi::TextureUsage kTarget = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
    up::Frame f;
    f.color = texture(32, kTarget);
    f.output = texture(64, rhi::TextureUsage::CopyDst); // without the usage that the scaler asks for
    f.render = {32, 32};
    f.outputSize = {64, 64};
    rhi::ICommandList& cmd = device->beginFrame();
    CHECK(!upscaler.record(cmd, f)); // before configure()
    REQUIRE(upscaler.configure(Quality::Performance, {64, 64}).has_value());
    f.render = {33, 32};
    CHECK(!upscaler.record(cmd, f));
    f.render = {32, 32};
    CHECK(!upscaler.record(cmd, f)); // the usage
    REQUIRE(device->submitAndWait().has_value());
    CHECK(device->validationErrorCount() == 0);
}

// The checks of every SDK (UpscaleHarness.h) that mean something for one frame: constant, a quad after it, teardown with frames
// in flight, two devices.
TEST_CASE("MetalFX spatial: contract") {
    if (!support(*must(rhi::createDevice(g_device))).spatial) {
        MESSAGE("NOT RUN: no spatial scaler on this device");
        return;
    }
    up::test::ContractOptions o;
    o.options = spatialOptions();
    o.checks = {1, 7, 8, 9};
    up::test::upscalerContract(provider(), o);
}

TEST_CASE("MetalFX temporal: contract") {
    const auto device = must(rhi::createDevice(g_device));
    const up::MetalFxSupport s = support(*device);
    if (!s.temporal) {
        MESSAGE("NOT RUN: ", up::metalFxStatus(s, true).fallback);
        return;
    }
    up::test::upscalerContract(provider());
    const auto upscaler = must(provider().create(*device, {}));
    up::test::Run r; // the mask comes with the first frame: another scaler
    r.quality = Quality::Performance;
    r.frames = 32;
    r.flicker = r.reactiveMask = true;
    CHECK(std::isfinite(up::test::rms(must(up::test::run(*device, *upscaler, r)), up::test::truth(r))));
    CHECK(device->validationErrorCount() == 0);
}

} // TEST_SUITE
