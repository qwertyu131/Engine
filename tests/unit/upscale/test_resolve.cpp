// The upscaler resolver (plan F9 Task 3): quality table, cvar values, Auto order, the reasons of the status table. No GPU.
// The reasons are compared with the literal texts of the plan.
#include "settings/Scalability.h"
#include "upscale/Resolve.h"
#include "upscale/Upscaler.h"
#include "upscale/metalfx/MetalFxUpscaler.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <vector>

#include "../renderer/FakeDevice.h"

using namespace eng;
using namespace eng::upscale;
using rhi::Backend;

namespace {

constexpr Quality kQualities[] = {Quality::UltraPerformance, Quality::Performance,  Quality::Balanced,
                                  Quality::Quality,          Quality::UltraQuality, Quality::Native};

std::string lower(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

Status on() {
    Status s;
    s.available = true;
    return s;
}
Status off(std::string reason) {
    Status s;
    s.reason = std::move(reason);
    return s;
}
Status& at(StatusSet& set, Kind k) {
    return set[size_t(k)];
}

StatusSet allOn() {
    StatusSet set;
    for (const Kind k : {Kind::Fsr1, Kind::Fsr, Kind::Dlss, Kind::Xess}) {
        at(set, k) = on();
    }
    at(set, Kind::MetalFx) = off("MetalFX exists only on Apple platforms");
    return set;
}

rhi::DeviceCaps caps(Backend backend, int tier = 2, bool software = false) {
    rhi::DeviceCaps c;
    c.backend = backend;
    c.tier = tier;
    c.software = software;
    return c;
}

} // namespace

TEST_SUITE("upscale.resolve") {

TEST_CASE("quality table") {
    const float ratios[] = {3.0f, 2.0f, 1.7f, 1.5f, 1.3f, 1.0f};
    const uint32_t phases[] = {72, 32, 24, 18, 14, 8};
    for (size_t i = 0; i < std::size(kQualities); ++i) {
        CAPTURE(i);
        CHECK(ratio(kQualities[i]) == doctest::Approx(ratios[i]));
        CHECK(jitterPhases(kQualities[i]) == phases[i]);
    }
    CHECK(renderSize(Quality::Quality, {2560, 1440}) == Size{1707, 960});
    CHECK(renderSize(Quality::Performance, {2560, 1440}) == Size{1280, 720});
    CHECK(renderSize(Quality::UltraPerformance, {2560, 1440}) == Size{854, 480});
    CHECK(renderSize(Quality::Native, {1, 1}) == Size{1, 1});
    CHECK(renderSize(Quality::UltraPerformance, {1, 1}) == Size{1, 1});
    CHECK(renderSize(Quality::Performance, {0, 0}) == Size{1, 1});
    // Whole results stay whole: 1.3 and 1.7 have no exact float.
    for (uint32_t n = 1; n <= 2000; ++n) {
        REQUIRE(renderSize(Quality::UltraQuality, {13 * n, 17 * n}).width == 10 * n);
        REQUIRE(renderSize(Quality::Balanced, {13 * n, 17 * n}).height == 10 * n);
    }
}

TEST_CASE("mip bias") {
    CHECK(mipBias(Kind::Dlss, {1280, 720}, {2560, 1440}) == doctest::Approx(-2.0f));
    CHECK(mipBias(Kind::Fsr, {1280, 720}, {2560, 1440}) == doctest::Approx(-2.0f));
    CHECK(mipBias(Kind::Xess, {1280, 720}, {2560, 1440}) == doctest::Approx(-1.0f));
    CHECK(mipBias(Kind::Fsr1, {1280, 720}, {2560, 1440}) == doctest::Approx(-1.0f));
    CHECK(mipBias(Kind::Dlss, {2560, 1440}, {2560, 1440}) == doctest::Approx(-1.0f));
    CHECK(mipBias(Kind::Xess, {2560, 1440}, {2560, 1440}) == 0.0f);
    CHECK(mipBias(Kind::Xess, {2560, 1440}, {1280, 720}) == 0.0f); // never above 0
    CHECK(mipBias(Kind::None, {1280, 720}, {2560, 1440}) == 0.0f); // no upscaler, no bias
    CHECK(mipBias(Kind::MetalFx, {1280, 720}, {2560, 1440}) == doctest::Approx(-2.0f)); // temporal
    CHECK(mipBias(Kind::MetalFx, {1280, 720}, {2560, 1440}, true) == doctest::Approx(-1.0f)); // spatial
}

TEST_CASE("every value of the cvars parses") {
    const auto modes = settings::cvarValueSet("r.Upscaler.Mode");
    REQUIRE(modes.size() == 7);
    for (size_t i = 0; i < modes.size(); ++i) {
        CAPTURE(modes[i]);
        CHECK(parseMode(modes[i]) == static_cast<Mode>(i));
        CHECK(parseMode(lower(modes[i])) == static_cast<Mode>(i));
    }
    const auto qualities = settings::cvarValueSet("r.Upscaler.Quality");
    REQUIRE(qualities.size() == std::size(kQualities));
    for (size_t i = 0; i < qualities.size(); ++i) {
        CAPTURE(qualities[i]);
        CHECK(parseQuality(qualities[i]) == kQualities[i]);
        CHECK(parseQuality(lower(qualities[i])) == kQualities[i]);
    }
    for (const char* bad : {"", "DLS", "DLSS ", "Quality"}) {
        CHECK(!parseMode(bad));
    }
    for (const char* bad : {"", "Ultra", "DLSS"}) {
        CHECK(!parseQuality(bad));
    }
}

TEST_CASE("Auto takes the order of the spec") {
    StatusSet set = allOn();
    at(set, Kind::Xess).xmx = true;
    at(set, Kind::Fsr).machineLearning = true;
    const auto chosen = [&] {
        const Choice c = choose(Mode::Auto, Quality::Quality, set);
        CHECK(c.reason.empty() == (c.kind != Kind::None));
        return c.kind;
    };
    CHECK(chosen() == Kind::Dlss);
    at(set, Kind::Dlss) = off("off");
    CHECK(chosen() == Kind::Xess); // XMX units, before FSR with machine learning
    at(set, Kind::Xess).xmx = false;
    CHECK(chosen() == Kind::Fsr); // machine learning
    at(set, Kind::Fsr).machineLearning = false;
    CHECK(chosen() == Kind::Fsr); // analytic, before XeSS with DP4a
    at(set, Kind::Fsr) = off("off");
    CHECK(chosen() == Kind::Xess); // DP4a
    at(set, Kind::Xess) = off("off");
    CHECK(chosen() == Kind::Fsr1);
    at(set, Kind::Fsr1) = off("the last one");
    CHECK(chosen() == Kind::None);
    CHECK(choose(Mode::Auto, Quality::Quality, set).reason == "the last one");
}

TEST_CASE("Auto leaves out what does not offer the quality") {
    StatusSet set = allOn();
    CHECK(choose(Mode::Auto, Quality::UltraQuality, set).kind == Kind::Fsr); // DLSS has no 1.3x mode
    at(set, Kind::Dlss) = at(set, Kind::Fsr) = at(set, Kind::Xess) = off("off");
    CHECK(choose(Mode::Auto, Quality::Performance, set).kind == Kind::Fsr1);
    const Choice native = choose(Mode::Auto, Quality::Native, set);
    CHECK(native.kind == Kind::None);
    CHECK(native.reason == "FSR1 does not anti-alias: nothing to do at 1.0x");
}

TEST_CASE("an explicit mode never falls back to another one") {
    const std::pair<Mode, Kind> modes[] = {{Mode::Fsr1, Kind::Fsr1},
                                           {Mode::Fsr, Kind::Fsr},
                                           {Mode::Dlss, Kind::Dlss},
                                           {Mode::Xess, Kind::Xess},
                                           {Mode::MetalFx, Kind::MetalFx}};
    for (const auto& [mode, kind] : modes) {
        CAPTURE(int(mode));
        StatusSet set = allOn();
        at(set, kind) = on();
        const Choice yes = choose(mode, Quality::Quality, set);
        CHECK(yes.kind == kind);
        CHECK(yes.reason.empty());
        at(set, kind) = off("not today");
        const Choice no = choose(mode, Quality::Quality, set);
        CHECK(no.kind == Kind::None);
        CHECK(no.reason == "not today");
    }
    const Choice none = choose(Mode::None, Quality::Quality, allOn());
    CHECK(none.kind == Kind::None);
    CHECK(none.reason.empty());
}

TEST_CASE("DLSS UltraQuality, FSR1 Native and FSR1 UltraPerformance are refused") {
    const StatusSet set = allOn();
    const auto refused = [&](Mode m, Quality q) {
        const Choice c = choose(m, q, set);
        CHECK((c.kind == Kind::None) == !c.reason.empty());
        return c.reason;
    };
    CHECK(refused(Mode::Dlss, Quality::UltraQuality) == "DLSS has no 1.3x mode");
    CHECK(refused(Mode::Fsr1, Quality::Native) == "FSR1 does not anti-alias: nothing to do at 1.0x");
    CHECK(refused(Mode::Fsr1, Quality::UltraPerformance) == "FSR1 scales at most 2.0x per axis");
    int count = 0;
    for (const Mode m : {Mode::Fsr1, Mode::Fsr, Mode::Dlss, Mode::Xess}) {
        for (const Quality q : kQualities) {
            count += refused(m, q).empty() ? 0 : 1;
        }
    }
    CHECK(count == 3);
    // An upscaler that is off says so, whatever the quality is.
    StatusSet without = allOn();
    at(without, Kind::Dlss) = off("DLSS needs an NVIDIA RTX GPU");
    CHECK(choose(Mode::Dlss, Quality::UltraQuality, without).reason == "DLSS needs an NVIDIA RTX GPU");
}

// The status table of the plan with every SDK present.
TEST_CASE("status table: what the device alone rules out") {
    const auto why = [](Kind k, const rhi::DeviceCaps& c) { return reason::unsupportedDevice(k, c); };
    for (const Backend b : {Backend::Vulkan, Backend::D3D11, Backend::D3D12}) {
        CAPTURE(rhi::toString(b));
        const bool d3d11 = b == Backend::D3D11;
        CHECK(why(Kind::Fsr1, caps(b)) == "");
        CHECK(why(Kind::Fsr1, caps(b, 2, true)) == "");
        CHECK(why(Kind::Fsr, caps(b)) == (d3d11 ? "the AMD FSR SDK 2.4 has no D3D11 backend" : ""));
        CHECK(why(Kind::Dlss, caps(b)) == "");
        CHECK(why(Kind::Xess, caps(b)) == (d3d11 ? "XeSS on D3D11 needs an Intel Arc GPU" : ""));
        CHECK(why(Kind::MetalFx, caps(b)) == "MetalFX exists only on Apple platforms");
        // WARP, tested after the reasons of the table.
        CHECK(why(Kind::Fsr, caps(b, 2, true)) == (d3d11 ? "the AMD FSR SDK 2.4 has no D3D11 backend" : "software rasterizer"));
        CHECK(why(Kind::Dlss, caps(b, 2, true)) == "software rasterizer");
        CHECK(why(Kind::Xess, caps(b, 2, true)) == (d3d11 ? "XeSS on D3D11 needs an Intel Arc GPU" : "software rasterizer"));
    }
    CHECK(why(Kind::MetalFx, caps(Backend::Metal)) == ""); // go on with the device
    CHECK(why(Kind::Fsr1, caps(Backend::D3D11, 0)) == "");
    CHECK(why(Kind::Dlss, caps(Backend::D3D11, 0)) == "DLSS needs feature level 11_0");
    CHECK(why(Kind::Dlss, caps(Backend::D3D11, 0, true)) == "DLSS needs feature level 11_0");
    CHECK(why(Kind::Dlss, caps(Backend::D3D11, 1)) == "");
}

TEST_CASE("the other reasons") {
    CHECK(reason::builtWithout(Kind::Fsr) == "built without the AMD FSR SDK");
    CHECK(reason::builtWithout(Kind::Dlss) == "built without the NVIDIA DLSS SDK");
    CHECK(reason::builtWithout(Kind::Xess) == "built without the Intel XeSS SDK");
    CHECK(reason::dllMissing("libxess.dll") == "libxess.dll not found next to the executable");
    CHECK(reason::vulkanNeedsMissing(Kind::Fsr) == "the Vulkan device was created without the extensions of FSR: set "
                                                   "r.Upscaler.Mode before the renderer is created");
    CHECK(reason::dlssGpu() == "DLSS needs an NVIDIA RTX GPU");
    CHECK(reason::dlssDriver(528, 2) == "DLSS needs driver 528.02 or newer");
    CHECK(reason::dlssDriver(0, 0) == "DLSS needs a newer driver"); // NGX did not say which
    CHECK(reason::notChecked() == "not checked");
    CHECK(reason::failedToRender(Kind::Dlss, "result -5") == "DLSS failed: result -5");
    CHECK(reason::failedToStart(Kind::Xess, "result -5") == "XeSS failed to start: result -5");
    // The adapters begin their errors with the name of the upscaler: it stands there once.
    CHECK(reason::failedToRender(Kind::Fsr, "FSR: the dispatch: runtime error") == "FSR failed: the dispatch: runtime error");
    CHECK(reason::failedToRender(Kind::Xess, "XeSS failed to start: unsupported device") == "XeSS failed to start: unsupported device");
    CHECK(reason::failedToRender(Kind::Dlss, "DLSS does not offer this quality at 8 x 8") == "DLSS does not offer this quality at 8 x 8");
    CHECK(reason::failedToRender(Kind::Fsr, "FSRX: no") == "FSR failed: FSRX: no");
}

TEST_CASE("MetalFX is off with the platform reason, FSR1 is on") {
    test::FakeDevice device;
    const StatusSet set = probeAll(device, {});
    CHECK(!set[size_t(Kind::MetalFx)].available);
    CHECK(set[size_t(Kind::MetalFx)].reason == "MetalFX exists only on Apple platforms");
    CHECK(choose(Mode::MetalFx, Quality::Quality, set).reason == "MetalFX exists only on Apple platforms");
    CHECK(set[size_t(Kind::Fsr1)].available);
    CHECK(set[size_t(Kind::Fsr1)].reason.empty());
    CHECK(set[size_t(Kind::Fsr1)].provider == "FSR 1.0.2");
}

// Plan F13 Task 11. No Apple device is needed: the support is a value.
TEST_CASE("MetalFX: the choice") {
    struct Row {
        MetalFxSupport support;
        bool temporalWanted;
        MetalFxMode mode;
        const char* reason;
    };
    const char* const kGpu = "Apple Paravirtual device";
    const Row rows[] = {
        {{false, false, false, ""}, true, MetalFxMode::Off, "OFF: MetalFX exists only on Apple platforms"},
        {{true, false, false, kGpu}, true, MetalFxMode::Off,
         "OFF: MTLFXSpatialScalerDescriptor supportsDevice is false on 'Apple Paravirtual device'"},
        {{true, true, false, kGpu}, true, MetalFxMode::Spatial,
         "FALLBACK: spatial; temporal scaler not supported by 'Apple Paravirtual device'"},
        {{true, true, true, "Apple M1"}, true, MetalFxMode::Temporal, ""},
        // Spatial asked for: the temporal one does not matter, and it is no stand-in.
        {{true, true, false, kGpu}, false, MetalFxMode::Spatial, ""},
        {{true, true, true, "Apple M1"}, false, MetalFxMode::Spatial, ""},
        {{true, false, true, "Apple M1"}, false, MetalFxMode::Off,
         "OFF: MTLFXSpatialScalerDescriptor supportsDevice is false on 'Apple M1'"},
        {{true, false, true, "Apple M1"}, true, MetalFxMode::Temporal, ""},
    };
    for (size_t i = 0; i < std::size(rows); ++i) {
        CAPTURE(i);
        const Row& row = rows[i];
        const MetalFxChoice c = chooseMetalFx(row.support, row.temporalWanted);
        CHECK(int(c.mode) == int(row.mode));
        CHECK(c.reason == row.reason);
        const Status s = metalFxStatus(row.support, row.temporalWanted); // the same for the status of the provider
        CHECK(s.available == (row.mode != MetalFxMode::Off));
        CHECK(s.spatial == (row.mode == MetalFxMode::Spatial));
        CHECK(s.provider == (row.mode == MetalFxMode::Off ? "" : s.spatial ? "MetalFX spatial" : "MetalFX temporal"));
        CHECK((s.reason.empty() ? s.fallback.empty() ? "" : "FALLBACK: spatial; " + s.fallback : "OFF: " + s.reason) == row.reason);
    }
}

TEST_CASE("three providers in every build, on Apple MetalFX as well") {
    const auto all = providers();
#if defined(ENG_RHI_HAS_METAL)
    const Kind kinds[] = {Kind::Fsr, Kind::Dlss, Kind::Xess, Kind::MetalFx};
#else
    const Kind kinds[] = {Kind::Fsr, Kind::Dlss, Kind::Xess};
#endif
    REQUIRE(all.size() == std::size(kinds));
    for (size_t i = 0; i < all.size(); ++i) {
        CHECK(all[i].kind == kinds[i]);
        CHECK(all[i].probe != nullptr);
        CHECK(all[i].create != nullptr);
        CHECK(all[i].vulkanNeeds != nullptr);
    }
}

#if ENG_TEST_NO_UPSCALER_SDK // tests/unit/upscale/CMakeLists.txt
TEST_CASE("built without SDKs: three reasons") {
    test::FakeDevice device;
    const std::pair<Kind, std::string> want[] = {{Kind::Fsr, "built without the AMD FSR SDK"},
                                                 {Kind::Dlss, "built without the NVIDIA DLSS SDK"},
                                                 {Kind::Xess, "built without the Intel XeSS SDK"}};
    const StatusSet set = probeAll(device, {});
    REQUIRE(providers().size() >= std::size(want));
    for (size_t i = 0; i < std::size(want); ++i) {
        const auto& [kind, text] = want[i];
        const Provider& p = providers()[i];
        CHECK(p.kind == kind);
        CHECK(!set[size_t(kind)].available);
        CHECK(set[size_t(kind)].reason == text);
        CHECK(p.vulkanNeeds() == nullptr);
        const auto made = p.create(device, {});
        REQUIRE(!made.has_value());
        CHECK(made.error().message == text);
    }
    CHECK(choose(Mode::Auto, Quality::Quality, set).kind == Kind::Fsr1);
}
#endif

} // TEST_SUITE
