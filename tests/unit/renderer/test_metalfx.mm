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
#include "Compare.h"
#include "renderer/RenderSettings.h"
#include "upscale/metalfx/MetalFxUpscaler.h"

#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <span>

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

// An edge and a line, by the native API, in every colour processing mode: the scaler does not shift the image, and it sharpens (the
// values next to the edge go beyond those of the picture).
TEST_CASE("MetalFX spatial: sharper edges than the bilinear filter, in the right place") {
    const auto device = must(rhi::createDevice(g_device));
    if (!support(*device).spatial) {
        MESSAGE("NOT RUN: no spatial scaler on this device");
        return;
    }
    const id<MTLDevice> native = (__bridge id<MTLDevice>)device->nativeHandles().metalDevice;
    constexpr uint32_t kIn = 32, kOut = 64;
    std::vector<std::array<__fp16, 4>> picture(kIn * kIn); // an edge between the columns 7 and 8, a line in column 20
    for (uint32_t i = 0; i < picture.size(); ++i) {
        const uint32_t x = i % kIn;
        const auto v = static_cast<__fp16>(x < 8 || x == 20 ? 0.75f : 0.125f);
        picture[i] = {v, v, v, static_cast<__fp16>(1.0f)};
    }
    rhi::TextureDesc d;
    d.width = d.height = kIn;
    d.format = rhi::Format::RGBA16_FLOAT;
    d.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::RenderTarget;
    const rhi::SubresourceData data{std::as_bytes(std::span(picture)), 0};
    const auto input = must(device->createTexture(d, {&data, 1}));
    d.width = d.height = kOut;
    d.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Storage | rhi::TextureUsage::CopySrc;
    const auto output = must(device->createTexture(d));
    const std::pair<const char*, MTLFXSpatialScalerColorProcessingMode> modes[] = {
        {"HDR", MTLFXSpatialScalerColorProcessingModeHDR},
        {"linear", MTLFXSpatialScalerColorProcessingModeLinear},
        {"perceptual", MTLFXSpatialScalerColorProcessingModePerceptual}};
    for (const auto& [name, mode] : modes) {
        MTLFXSpatialScalerDescriptor* const sd = [[MTLFXSpatialScalerDescriptor alloc] init];
        sd.colorTextureFormat = sd.outputTextureFormat = MTLPixelFormatRGBA16Float;
        sd.inputWidth = sd.inputHeight = kIn;
        sd.outputWidth = sd.outputHeight = kOut;
        sd.colorProcessingMode = mode;
        const id<MTLFXSpatialScaler> scaler = [sd newSpatialScalerWithDevice:native];
        REQUIRE(bool(scaler != nil));
        scaler.colorTexture = (__bridge id<MTLTexture>)must(device->foreign()->texture(input)).metalTexture;
        scaler.outputTexture = (__bridge id<MTLTexture>)must(device->foreign()->texture(output)).metalTexture;
        REQUIRE(device->foreign()->record(device->beginFrame(), [&](const rhi::ForeignCommands& c) -> eng::Result<void> {
            [scaler encodeToCommandBuffer:(__bridge id<MTLCommandBuffer>)c.metalCommandBuffer];
            return {};
        }).has_value());
        REQUIRE(device->submitAndWait().has_value());
        const std::vector<std::byte> bytes = must(device->readbackSubresource(output, 0, 0));
        REQUIRE(bytes.size() == size_t(kOut) * kOut * 8);
        std::vector<std::array<__fp16, 4>> got(size_t(kOut) * kOut);
        std::memcpy(got.data(), bytes.data(), bytes.size());
        std::string row;
        double off = 0, bilinearOff = 0; // against the picture with every pixel twice, which is what a render of the output size gives
        for (uint32_t x = 11; x < 46; ++x) {
            const float v = float(got[size_t(kOut) / 2 * kOut + x][0]), want = float(picture[x / 2][0]);
            const float next = float(picture[x % 2 ? x / 2 + 1 : x / 2 - 1][0]);
            row += std::format("{:.3f} ", v);
            off += std::abs(double(v - want));
            bilinearOff += std::abs(0.25 * double(next - want)); // the filter takes 3/4 of the own pixel and 1/4 of the next one
        }
        MESSAGE("MetalFX ", std::string(name), ", usage ", uint32_t(scaler.colorTextureUsage), " and ", uint32_t(scaler.outputTextureUsage),
                ", off by ", off, ", bilinear by ", bilinearOff, ", columns 11 to 45: ", row);
        CHECK(off < 0.75 * bilinearOff);
        CHECK(std::abs(float(got[size_t(kOut) / 2 * kOut + 4][0]) - 0.75f) < 0.02f);
        CHECK(std::abs(float(got[size_t(kOut) / 2 * kOut + 30][0]) - 0.125f) < 0.02f);
    }
    CHECK(device->validationErrorCount() == 0);
}

// Against a render of the output size the mean FLIP of MetalFX is above that of the bilinear filter in most scenes, because it sharpens:
// without any scaling (Native) it is about as large. FSR1 does the same. So the values are reported, and the checks are that no image
// moved by a pixel is nearer, and that MetalFX is about as near as FSR1 (plan F13, "Task 11, as built", T11-Q1).
TEST_CASE("MetalFX spatial: distance to the native image") {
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
        const auto shifted = [&](int dx, int dy) { // the image moved by whole pixels
            eng::Image out = metalFx;
            for (int y = 0; y < int(kSize); ++y) {
                for (int x = 0; x < int(kSize); ++x) {
                    const int sx = std::clamp(x - dx, 0, int(kSize) - 1), sy = std::clamp(y - dy, 0, int(kSize) - 1);
                    std::copy_n(&metalFx.rgba8[size_t(sy * int(kSize) + sx) * 4], 4, &out.rgba8[size_t(y * int(kSize) + x) * 4]);
                }
            }
            return flip(out, native);
        };
        const double moved[] = {shifted(-1, 0), shifted(1, 0), shifted(0, -1), shifted(0, 1)};
        MESSAGE("MetalFX moved left, right, up, down: ", moved[0], " ", moved[1], " ", moved[2], " ", moved[3]);
        CHECK(a < *std::ranges::min_element(moved));
        cvars.set("r.Upscaler.Quality", "Native");
        MESSAGE("MetalFX without scaling: ", flip(render(f), native));
        cvars.set("r.Upscaler.Quality", "Performance");
        cvars.set("r.Upscaler.Mode", "FSR1");
        const double fsr1 = flip(render(f), native);
        MESSAGE("FSR1, to compare with MetalFX: ", fsr1);
        CHECK(a < 1.25 * fsr1); // measured: 1.05, 1.10 and 1.08
        const auto settled = [&] {
            for (int i = 0; i < 32; ++i) {
                REQUIRE(f.r->renderFrame().has_value());
            }
            return render(f);
        };
        cvars.set("r.TAA.Enable", "1");
        const eng::Image fsr1Taa = settled();
        cvars.set("r.Upscaler.Mode", "MetalFX");
        const eng::Image metalFxTaa = settled();
        cvars.set("r.Upscaler.Mode", "None");
        const eng::Image bilinearTaa = settled();
        cvars.set("r.ScreenPercentage", "100");
        const eng::Image nativeTaa = settled();
        MESSAGE("with TAA: MetalFX spatial ", flip(metalFxTaa, nativeTaa), ", bilinear ", flip(bilinearTaa, nativeTaa), ", FSR1 ",
                flip(fsr1Taa, nativeTaa));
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
    f.output = texture(64, rhi::TextureUsage::Sampled); // without the usage that the scaler asks for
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
