// NVIDIA DLSS (plan F9 Task 6, engine/upscale/dlss). Only in a build with the SDK.
// Suite upscale.dlss: ctest unit.upscale.dlss.<vulkan | d3d11 | d3d12>, validation on. The signs of the jitter and the motion
// are right when the checks 3 and 4 of the contract pass: they fail with either sign flipped.
#include "UpscaleHarness.h"

#include "rhi/ShaderLibrary.h" // pathFromUtf8
#include "upscale/dlss/NgxInstance.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace eng;
using namespace eng::upscale;
using namespace eng::upscale::test;
using rhi::Backend;
using rhi::Format;
using rhi::ResourceState;
using rhi::TextureUsage;

namespace {

template <class T>
T must(Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}
void must(Result<void> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
}

const Provider& dlss() {
    const auto all = providers();
    const auto it = std::ranges::find(all, Kind::Dlss, &Provider::kind);
    REQUIRE(it != all.end());
    return *it;
}

std::unique_ptr<IUpscaler> make(rhi::IDevice& device, const Options& options = {}) {
    return must(dlss().create(device, options));
}

} // namespace

TEST_SUITE("upscale.dlss") {

// Measured with DLSS 310.9.16, preset K, driver 621.40, RTX 3070 Ti; the three backends agree to 6 digits. The limits are half
// way between right and wrong.
//
//                          Performance              Native (DLAA)
//   constant               0.00013                  0.00012
//   still / bilinear       0.0334 / 0.0782 = 0.427  0.0282 / 0.0544 = 0.518   wrong: 1
//   jitter / flipped       0.0334 / 0.1036 = 0.323  0.0282 / 0.0641 = 0.440   wrong: 1
//   motion / flipped       0.0396 / 0.0862 = 0.459  0.0303 / 0.0523 = 0.579   wrong: 1
//   reset / fresh          1                        1
//   no reset / fresh       1.029                    1.088
//   sizes / bilinear       0.45 .. 0.52
//
// DLSS drops most of a history that does not fit by itself, so check 5 looks at the first frame of the new pattern; the case
// "a reset gives the image of a fresh upscaler" below separates much more clearly.
ContractOptions contractOptions(Quality quality) {
    const bool native = quality == Quality::Native;
    ContractOptions o;
    o.quality = quality;
    o.limits.still = native ? 0.76 : 0.71;
    o.limits.jitter = native ? 0.72 : 0.66;
    o.limits.motion = native ? 0.79 : 0.73;
    o.limits.reset = native ? 1.044 : 1.014;
    o.limits.sizes = 0.76;
    o.resetFrames = 1;
    return o;
}

TEST_CASE("dlss: the contract of every upscaler") {
    upscalerContract(dlss(), contractOptions(Quality::Performance));
}

TEST_CASE("dlss: Native is DLAA") { // render size == output size
    const auto device = makeDevice(dlss());
    const auto upscaler = make(*device);
    CHECK(must(upscaler->optimalRenderSize(Quality::Native, {1280, 720})) == Size{1280, 720});
    ContractOptions o = contractOptions(Quality::Native);
    o.checks = {1, 2, 3, 4, 5};
    upscalerContract(dlss(), o);
}

TEST_CASE("dlss: a reset gives the image of a fresh upscaler") {
    const auto device = makeDevice(dlss());
    for (const Quality q : {Quality::Performance, Quality::Native}) {
        CAPTURE(int(q));
        Run first;
        first.quality = q;
        first.output = {1280, 720};
        first.frames = 32;
        Run second = first;
        second.pattern = Pattern::B;
        second.frames = 2;
        const auto fresh = make(*device);
        const ImageF want = must(run(*device, *fresh, second));
        double difference[2]{};
        for (const bool reset : {false, true}) {
            const auto upscaler = make(*device);
            must(run(*device, *upscaler, first));
            second.reset = reset;
            difference[reset] = rms(must(run(*device, *upscaler, second)), want);
        }
        MESSAGE("difference from a fresh upscaler: ", difference[1], ", without the reset ", difference[0]);
        CHECK(difference[1] < 0.001);
        CHECK(difference[0] > 0.01);
    }
}

TEST_CASE("dlss: a device goes on when another one stops NGX") { // on D3D11 the runtime unloads the DLL for all devices
    Run r;
    r.quality = Quality::Performance;
    r.output = {640, 360};
    r.frames = 2;
    const auto a = makeDevice(dlss());
    const auto upscaler = make(*a);
    must(run(*a, *upscaler, r));
    {
        const auto b = makeDevice(dlss());
        CHECK(dlss().probe(*b, {}).available); // starts NGX and stops it
        must(run(*a, *upscaler, r));
        must(run(*b, *make(*b), r));
    }
    must(run(*a, *upscaler, r));
    CHECK(a->validationErrorCount() == 0);
}

TEST_CASE("dlss: the provider and the sizes") {
    const auto device = makeDevice(dlss());
    const Status s = dlss().probe(*device, {});
    REQUIRE_MESSAGE(s.available, s.reason);
    CHECK(s.provider == "DLSS 310.9.16 preset K");
    CHECK(detail::liveNgxInstances() == 0); // the probe shuts NGX down again
    const auto upscaler = make(*device);
    CHECK(detail::liveNgxInstances() == 1);
    CHECK(upscaler->kind() == Kind::Dlss);
    for (const Quality q : {Quality::UltraPerformance, Quality::Performance, Quality::Balanced, Quality::Quality, Quality::Native}) {
        const Size got = must(upscaler->optimalRenderSize(q, {2560, 1440}));
        const Size table = renderSize(q, {2560, 1440});
        MESSAGE("2560 x 1440, quality ", int(q), ": ", got.width, " x ", got.height, ", table ", table.width, " x ", table.height);
        CHECK(std::abs(float(got.width) / float(table.width) - 1.0f) < 0.02f); // Balanced is 1.724
        CHECK(std::abs(float(got.height) / float(table.height) - 1.0f) < 0.02f);
    }
}

TEST_CASE("dlss: UltraQuality is refused with a reason") {
    const auto device = makeDevice(dlss());
    const auto upscaler = make(*device);
    const auto size = upscaler->optimalRenderSize(Quality::UltraQuality, {1280, 720});
    REQUIRE(!size.has_value());
    CHECK(size.error().message == "DLSS has no 1.3x mode");
    const auto configured = upscaler->configure(Quality::UltraQuality, {1280, 720});
    REQUIRE(!configured.has_value());
    CHECK(configured.error().message == "DLSS has no 1.3x mode");
}

TEST_CASE("dlss: a missing DLL is a reason") {
    const auto device = makeDevice(dlss());
    struct Restore {
        std::filesystem::path directory = detail::ngxDllDirectory();
        ~Restore() { detail::ngxDllDirectory() = directory; }
    } restore;
    detail::ngxDllDirectory() = restore.directory / "no-such-directory";
    const Status s = dlss().probe(*device, {});
    CHECK(!s.available);
    CHECK(s.reason == "nvngx_dlss.dll not found next to the executable");
    CHECK(detail::liveNgxInstances() == 0);
}

TEST_CASE("dlss: an unknown preset is an error, Default is not") {
    const auto device = makeDevice(dlss());
    Options o;
    o.dlssPreset = "Z";
    CHECK(!dlss().create(*device, o).has_value());
    o.dlssPreset = "Default";
    const auto upscaler = make(*device, o);
    Run r;
    r.output = {320, 180};
    r.frames = 2;
    must(run(*device, *upscaler, r));
}

TEST_CASE("dlss: a device that DLSS cannot use is refused before NGX starts") {
    rhi::DeviceDesc desc = deviceDesc();
    if (desc.backend == Backend::Vulkan) { // no software device here: a device without the extensions
        const auto device = must(rhi::createDevice(desc));
        const Status s = dlss().probe(*device, {});
        CHECK(!s.available);
        CHECK(s.reason == "the Vulkan device was created without the extensions of DLSS: set r.Upscaler.Mode before the renderer is "
                          "created");
        CHECK(!dlss().create(*device, {}).has_value());
        CHECK(detail::liveNgxInstances() == 0);
        return;
    }
    const auto check = [&](const std::string& reason) {
        const auto device = must(rhi::createDevice(desc));
        const Status s = dlss().probe(*device, {});
        CHECK(!s.available);
        CHECK(s.reason == reason);
        const auto upscaler = dlss().create(*device, {});
        REQUIRE(!upscaler.has_value());
        CHECK(upscaler.error().message == reason);
        CHECK(detail::liveNgxInstances() == 0);
    };
    desc.warp = true;
    check("software rasterizer");
    if (desc.backend == Backend::D3D11) {
        desc.warp = false;
        desc.d3d11FeatureLevelCap = 0xa000;
        check("DLSS needs feature level 11_0");
    }
}

TEST_CASE("dlss: the alpha of the output is that of the input") { // the plan left it open: 1 or that
    const auto device = makeDevice(dlss());
    const auto upscaler = make(*device);
    const Size output{640, 360};
    const Size render = must(upscaler->optimalRenderSize(Quality::Performance, output));
    must(upscaler->configure(Quality::Performance, output));
    const auto texture = [&](Size size, Format format, TextureUsage usage) {
        rhi::TextureDesc d;
        d.width = size.width;
        d.height = size.height;
        d.format = format;
        d.usage = usage;
        d.debugName = "dlss alpha";
        return must(device->createTexture(d));
    };
    constexpr TextureUsage kColor = TextureUsage::RenderTarget | TextureUsage::Sampled;
    Frame f;
    f.color = texture(render, Format::RGBA16_FLOAT, kColor);
    f.depth = texture(render, Format::D32_FLOAT, TextureUsage::DepthStencil | TextureUsage::Sampled);
    f.motion = texture(render, Format::RG16_FLOAT, kColor);
    f.output = texture(output, Format::RGBA16_FLOAT, kColor | TextureUsage::Storage | TextureUsage::CopyDst | TextureUsage::CopySrc);
    f.render = render;
    f.outputSize = output;
    for (const auto& [alpha, bits] : {std::pair{0.25f, uint16_t(0x3400)}, std::pair{0.0f, uint16_t(0)}, std::pair{1.0f, uint16_t(0x3C00)}}) {
        CAPTURE(bits);
        for (int i = 0; i < 4; ++i) {
            rhi::ICommandList& cmd = device->beginFrame();
            const auto barrier = [&](std::vector<rhi::TextureBarrier> b) { cmd.barrier(std::span<const rhi::TextureBarrier>(b)); };
            barrier({{f.color, ResourceState::Undefined, ResourceState::RenderTarget},
                     {f.motion, ResourceState::Undefined, ResourceState::RenderTarget},
                     {f.depth, ResourceState::Undefined, ResourceState::DepthWrite},
                     {f.output, ResourceState::Undefined, ResourceState::ComputeWrite}});
            rhi::RenderPassDesc rp;
            rp.colors.push_back({f.color, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0.18f, 0.18f, 0.18f, alpha}});
            rp.colors.push_back({f.motion, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0, 0, 0, 0}});
            rp.depth = {f.depth, rhi::LoadOp::Clear, rhi::StoreOp::Store, kPlaneDepth};
            cmd.beginRenderPass(rp);
            cmd.endRenderPass();
            barrier({{f.color, ResourceState::RenderTarget, ResourceState::ComputeRead},
                     {f.motion, ResourceState::RenderTarget, ResourceState::ComputeRead},
                     {f.depth, ResourceState::DepthWrite, ResourceState::ComputeRead}});
            const auto recorded = upscaler->record(cmd, f);
            must(device->submitAndWait());
            must(recorded);
        }
        const std::vector<std::byte> bytes = must(device->readbackSubresource(f.output, 0, 0));
        std::vector<std::array<uint16_t, 4>> half(bytes.size() / 8);
        std::memcpy(half.data(), bytes.data(), half.size() * 8);
        const auto [least, most] = std::ranges::minmax(half, {}, [](const auto& p) { return p[3]; });
        CHECK(least[3] == bits);
        CHECK(most[3] == bits);
        CHECK(half[half.size() / 2][0] != 0);
    }
    for (const rhi::TextureHandle t : {f.color, f.depth, f.motion, f.output}) {
        device->destroy(t);
    }
    CHECK(device->validationErrorCount() == 0);
}

// After record() pipeline and groups count as unset on every backend (plan T2-Q1 A): the draw after it sets them again.
TEST_CASE("dlss: D3D11 context state is kept") {
    if (deviceDesc().backend != Backend::D3D11) {
        return;
    }
    const auto device = makeDevice(dlss());
    const auto upscaler = make(*device);
    Run r;
    r.output = {320, 180};
    r.frames = 16;
    // Each frame draws the pattern, records, and draws a quad; run() checks the quad, the output shows the pattern.
    const ImageF out = must(run(*device, *upscaler, r));
    const ImageF want = truth(r);
    CHECK(rms(out, want) < rms(bilinear(r), want));
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("dlss: no update is requested") {
    size_t files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(rhi::pathFromUtf8(ENG_TEST_DLSS_SOURCE_DIR))) {
        std::ifstream in(entry.path(), std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        CAPTURE(entry.path().string());
        REQUIRE(!text.empty());
        CHECK(text.find("NVSDK_NGX_UpdateFeature") == std::string::npos);
        ++files;
    }
    CHECK(files >= 4);
}

} // TEST_SUITE
