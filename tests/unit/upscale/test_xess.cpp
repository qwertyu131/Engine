// The Intel XeSS adapter (plan F9 Task 7) against the harness. Suite upscale.xess: ctest unit.upscale.xess.<vulkan | d3d12>,
// only in a build with the SDK.
#include "UpscaleHarness.h"

#include "upscale/xess/XessApi.h"

#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace eng;
using namespace eng::upscale;
using namespace eng::upscale::test;

namespace {

template <class T>
T must(Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}

const Provider& xess() {
    return providers()[2];
}
bool onVulkan() {
    return deviceDesc().backend == rhi::Backend::Vulkan;
}
std::unique_ptr<IUpscaler> make(rhi::IDevice& device, const Options& options = {}) {
    return must(xess().create(device, options));
}

constexpr Quality kAll[] = {Quality::UltraPerformance, Quality::Performance,  Quality::Balanced,
                            Quality::Quality,          Quality::UltraQuality, Quality::Native};

// libxess.dll is looked for in an empty directory while it lives.
struct EmptyDirectory {
    std::filesystem::path path = std::filesystem::temp_directory_path() / (onVulkan() ? "eng_xess_vulkan" : "eng_xess_d3d12");
    EmptyDirectory() {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
        detail::setXessDirectory(path);
    }
    ~EmptyDirectory() {
        detail::setXessDirectory({});
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    EmptyDirectory(const EmptyDirectory&) = delete;
    EmptyDirectory& operator=(const EmptyDirectory&) = delete;
};

// Does something after each frame that was recorded, while the frame is still open.
class After final : public IUpscaler {
public:
    After(IUpscaler& to, std::function<void()> after) : to_(to), after_(std::move(after)) {}
    Kind kind() const override { return to_.kind(); }
    Result<Size> optimalRenderSize(Quality q, Size output) override { return to_.optimalRenderSize(q, output); }
    Result<void> configure(Quality q, Size output) override { return to_.configure(q, output); }
    Result<void> record(rhi::ICommandList& cmd, const Frame& frame) override {
        auto done = to_.record(cmd, frame);
        after_();
        return done;
    }

private:
    IUpscaler& to_;
    std::function<void()> after_;
};

// The needs of XeSS on a GPU without mutable descriptors.
class NoMutableDescriptors final : public rhi::IVulkanNeeds {
public:
    std::string_view name() const override { return "XeSS"; }
    Result<std::vector<std::string>> instanceExtensions() override { return std::vector<std::string>{}; }
    Result<std::vector<std::string>> deviceExtensions(void*, void*) override {
        return std::unexpected(Error{2, detail::xessVulkanLack(false, true)});
    }
    Result<void> patchFeatures(void*, void*, void**) override { return {}; }
};

} // namespace

TEST_SUITE("upscale.xess") {

TEST_CASE("xess: D3D11 needs an Intel Arc GPU") {
    const EmptyDirectory none; // the answer comes before any look at the DLL
    rhi::DeviceDesc d = deviceDesc();
    d.backend = rhi::Backend::D3D11;
    const auto device = must(rhi::createDevice(d));
    const Status s = xess().probe(*device, {});
    CHECK(!s.available);
    CHECK(s.reason == "XeSS on D3D11 needs an Intel Arc GPU");
    const auto made = xess().create(*device, {});
    REQUIRE(!made.has_value());
    CHECK(made.error().message == s.reason);
}

TEST_CASE("xess: a missing DLL is a reason") {
    const std::string missing = "libxess.dll not found next to the executable";
    const auto device = makeDevice(xess());
    {
        const EmptyDirectory none;
        CHECK(xess().probe(*device, {}).reason == missing);
        CHECK(xess().probe(*makeDevice(xess()), {}).reason == missing); // its needs cannot be asked for either
        std::ofstream(none.path / "libxess.dll") << "not a DLL";
        const Status s = xess().probe(*device, {});
        CHECK(!s.available);
        CHECK(s.reason == "XeSS failed to start: libxess.dll: Windows error 193"); // ERROR_BAD_EXE_FORMAT
    }
    CHECK(xess().probe(*device, {}).available);
}

TEST_CASE("xess: the provider names the DP4a path") {
    const auto device = makeDevice(xess());
    const Status s = xess().probe(*device, {});
    CHECK(s.available);
    CHECK_MESSAGE(s.reason.empty(), s.reason);
    CHECK_MESSAGE(s.provider.starts_with("XeSS "), s.provider);
    if (device->caps().vendorId != 0x8086) { // Intel
        CHECK_MESSAGE(s.provider == "XeSS 2.0.2 DP4a", s.provider); // the DLL of SDK 3.0.2 gives this version
        CHECK(!s.xmx);
    }
    CHECK(!s.machineLearning);
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("xess: a Vulkan device without the needs") {
    if (!onVulkan()) {
        CHECK(xess().vulkanNeeds() != nullptr);
        return;
    }
    const auto device = must(rhi::createDevice(deviceDesc()));
    const Status s = xess().probe(*device, {});
    CHECK(!s.available);
    CHECK(s.reason == "the Vulkan device was created without the extensions of XeSS: set r.Upscaler.Mode before the renderer is "
                      "created");
}

TEST_CASE("xess: a missing feature is a reason") {
    CHECK(detail::xessVulkanLack(true, true).empty());
    CHECK(detail::xessVulkanLack(true, false) == "the GPU or its driver lacks shaderStorageImageWriteWithoutFormat");
    if (!onVulkan()) {
        return;
    }
    NoMutableDescriptors lack;
    rhi::IVulkanNeeds* const needs = &lack;
    rhi::DeviceDesc d = deviceDesc();
    d.vulkanNeeds = {&needs, 1};
    const auto device = must(rhi::createDevice(d));
    const Status s = xess().probe(*device, {});
    CHECK(!s.available);
    CHECK(s.reason == "XeSS failed to start: the GPU or its driver lacks VK_EXT_mutable_descriptor_type");
}

TEST_CASE("xess: names map to our ratios") {
    const auto device = makeDevice(xess());
    const auto upscaler = make(*device);
    CHECK(upscaler->kind() == Kind::Xess);
    for (const Size output : {Size{2560, 1440}, Size{1280, 720}, Size{961, 541}, Size{64, 64}, Size{1, 1}}) {
        for (const Quality q : kAll) {
            CAPTURE(output.width);
            CAPTURE(int(q));
            const Size sdk = must(upscaler->optimalRenderSize(q, output)), table = renderSize(q, output);
            CHECK(std::abs(int(sdk.width) - int(table.width)) <= 1); // 2560 wide: 0 or 1
            CHECK(std::abs(int(sdk.height) - int(table.height)) <= 1);
        }
    }
    CHECK(!upscaler->optimalRenderSize(Quality::Quality, {0, 720}).has_value());
}

TEST_CASE("xess: wrong use is an error") {
    const auto device = makeDevice(xess());
    const auto upscaler = make(*device);
    rhi::ICommandList& cmd = device->beginFrame();
    Frame f;
    f.render = {32, 32};
    f.outputSize = {64, 64};
    const auto message = [&] {
        const auto done = upscaler->record(cmd, f);
        return done ? std::string() : done.error().message;
    };
    CHECK(message() == "XeSS: record() before configure()");
    REQUIRE(upscaler->configure(Quality::Performance, {64, 64}).has_value());
    f.jitterPixels = {0.0f, 0.51f};
    CHECK(message() == "XeSS: a jitter of more than half a render pixel");
    f.jitterPixels = {};
    CHECK(!message().empty()); // no textures
    f.render = {33, 32};
    CHECK(message() == "XeSS: a frame of another size than configure() got");
    CHECK(device->submitAndWait().has_value());
}

// Measured on an RTX 3070 Ti, the same to 0.0003 on d3d12 and vulkan; each limit is half way between right and wrong:
//   still    0.0356, bilinear 0.0782: 0.46
//   jitter   flipped 0.0942: 0.38
//   motion   0.0510, flipped 0.1295: 0.39
//   reset    0.0652, fresh 0.0652: 1.00; without the reset 0.0912: 1.40
//   sizes    after 16 frames, against bilinear: 0.44 to 0.50
//   constant 0.0001
TEST_CASE("xess: the contract") {
    ContractOptions o;
    o.limits = {.constant = 0.01, .still = 0.73, .jitter = 0.69, .motion = 0.70, .reset = 1.20, .sizes = 0.75};
    upscalerContract(xess(), o);
}

TEST_CASE("xess: every quality gives a better image than scaling up") {
    const auto device = makeDevice(xess());
    const auto upscaler = make(*device);
    for (const Quality q : kAll) {
        Run r;
        r.quality = q;
        r.output = {640, 360};
        r.frames = 32 + jitterPhases(q);
        const double error = rms(must(run(*device, *upscaler, r)), truth(r)), plain = rms(bilinear(r), truth(r));
        MESSAGE("quality ", int(q), ": ", error, ", bilinear ", plain);
        CHECK(error < 0.75 * plain); // 0.36 to 0.56
    }
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("xess: responsive mask") {
    const auto device = makeDevice(xess());
    Run r;
    r.quality = Quality::Performance;
    r.output = {640, 360};
    r.frames = 64; // the patch is lit in the last one
    r.flicker = true;
    const auto error = [&](IUpscaler& upscaler, bool mask) {
        r.reactiveMask = mask;
        return rms(must(run(*device, upscaler, r)), truth(r));
    };
    const auto first = make(*device), second = make(*device);
    const double with = error(*first, true), without = error(*second, false);
    MESSAGE("with mask ", with, ", without ", without);
    CHECK(with < 0.93 * without); // 0.85
    // The mask is a flag of the context: the other kind of frame remakes it, without anything of the old history.
    CHECK(error(*first, false) == doctest::Approx(without).epsilon(0.01));
    CHECK(error(*second, true) == doctest::Approx(with).epsilon(0.01));
    CHECK(device->validationErrorCount() == 0);
}

// The device of RendererDesc::prepareUpscalers: the needs of every SDK of the build, in the order of providers(). Those of DLSS
// are a list, so NGX is not started (decision D14 of the plan).
TEST_CASE("xess: a device for every upscaler") {
    std::vector<rhi::IVulkanNeeds*> needs;
    for (const Provider& p : providers()) {
        if (!onVulkan()) {
            continue;
        }
        if (rhi::IVulkanNeeds* n = p.vulkanNeeds()) {
            needs.push_back(n);
        }
    }
    rhi::DeviceDesc d = deviceDesc();
    d.vulkanNeeds = needs;
    const auto device = must(rhi::createDevice(d));
    for (rhi::IVulkanNeeds* const n : needs) {
        CAPTURE(std::string(n->name()));
        CHECK(device->foreign()->vulkanNeedsMissing(n->name()) == "");
    }
    const auto upscaler = make(*device);
    Run r;
    r.quality = Quality::Performance;
    r.output = {320, 200};
    r.frames = 32;
    CHECK(rms(must(run(*device, *upscaler, r)), truth(r)) < 0.8 * rms(bilinear(r), truth(r)));
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("xess: a change of size while a frame is open") {
    const auto device = makeDevice(xess());
    const auto upscaler = make(*device);
    // The context goes while the frame that uses it is still open, and another one is initialised.
    After resized(*upscaler, [&] { REQUIRE(upscaler->configure(Quality::Native, {200, 100}).has_value()); });
    Run r;
    r.quality = Quality::Performance;
    r.output = {320, 200};
    for (int i = 0; i < 3; ++i) {
        must(run(*device, resized, r));
    }
    CHECK(device->validationErrorCount() == 0);
}

} // TEST_SUITE
