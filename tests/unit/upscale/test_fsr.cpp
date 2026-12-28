// The AMD FSR SDK adapter (plan F9 Task 5) against the harness. Suite upscale.fsr: ctest unit.upscale.fsr.<vulkan | d3d12>, only
// in a build with the SDK.
#include "UpscaleHarness.h"

#include "core/Log.h"
#include "upscale/fsr/FsrApi.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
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

const Provider& fsr() {
    return providers()[0];
}
bool onVulkan() {
    return deviceDesc().backend == rhi::Backend::Vulkan;
}

// Validation is off on Vulkan (fsr.cmake) but for the devices of validatedDevice().
std::unique_ptr<rhi::IDevice> validatedDevice(bool needs = true) {
    rhi::DeviceDesc d = deviceDesc();
    d.validation = true;
    rhi::IVulkanNeeds* const list[] = {fsr().vulkanNeeds()};
    if (needs && list[0]) {
        d.vulkanNeeds = list;
    }
    return must(rhi::createDevice(d));
}

std::unique_ptr<IUpscaler> make(rhi::IDevice& device, const Options& options = {}) {
    return must(fsr().create(device, options));
}

// Every line of the log while it lives; the lines still go to stderr.
class LogCapture {
public:
    LogCapture() {
        log::setSink([this](log::Level level, std::string_view line) {
            const std::scoped_lock lock(mutex_);
            lines_.emplace_back(line);
            std::fprintf(stderr, "[%s] %s\n", std::string(log::levelName(level)).c_str(), lines_.back().c_str());
        });
    }
    ~LogCapture() { log::setSink({}); }
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    std::vector<std::string> with(std::string_view start) const {
        const std::scoped_lock lock(mutex_);
        std::vector<std::string> out;
        std::ranges::copy_if(lines_, std::back_inserter(out), [&](const std::string& l) { return l.starts_with(start); });
        return out;
    }

private:
    mutable std::mutex mutex_;
    std::vector<std::string> lines_;
};

// Changes the frames of the harness, and does something after each.
class Changed final : public IUpscaler {
public:
    Changed(IUpscaler& to, std::function<void(Frame&)> change, std::function<void()> after = [] {})
        : to_(to), change_(std::move(change)), after_(std::move(after)) {}
    Kind kind() const override { return to_.kind(); }
    Result<Size> optimalRenderSize(Quality q, Size output) override { return to_.optimalRenderSize(q, output); }
    Result<void> configure(Quality q, Size output) override { return to_.configure(q, output); }
    Result<void> record(rhi::ICommandList& cmd, const Frame& frame) override {
        Frame f = frame;
        change_(f);
        auto done = to_.record(cmd, f);
        after_();
        return done;
    }

private:
    IUpscaler& to_;
    std::function<void(Frame&)> change_;
    std::function<void()> after_;
};

// `frames` runs of one frame. On Vulkan with validation the error of submitAndWait() is expected (see imageDevice) and the
// history goes on; any other error fails.
void runFrames(rhi::IDevice& device, IUpscaler& upscaler, Run r, uint32_t frames) {
    r.frames = 1;
    for (uint32_t i = 0; i < frames; ++i) {
        const auto done = run(device, upscaler, r);
        const bool expected = done.has_value() || (onVulkan() && done.error().exitCode == rhi::kExitValidation);
        REQUIRE_MESSAGE(expected, (done ? std::string() : done.error().message));
    }
}

} // namespace

TEST_SUITE("upscale.fsr") {

TEST_CASE("fsr: no D3D11 backend") {
    rhi::DeviceDesc d = deviceDesc();
    d.backend = rhi::Backend::D3D11;
    const auto device = must(rhi::createDevice(d));
    const Status s = fsr().probe(*device, {});
    CHECK(!s.available);
    CHECK(s.reason == "the AMD FSR SDK 2.4 has no D3D11 backend");
    const auto made = fsr().create(*device, {});
    REQUIRE(!made.has_value());
    CHECK(made.error().message == s.reason);
}

TEST_CASE("fsr: a missing DLL is a reason") {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / (onVulkan() ? "eng_fsr_vulkan" : "eng_fsr_d3d12");
    struct Restore {
        std::filesystem::path dir;
        ~Restore() {
            detail::setFsrDirectory({});
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
    } restore{dir};
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    detail::setFsrDirectory(dir);
    const auto device = makeDevice(fsr());
    const std::string end = onVulkan() ? "_vk.dll" : "_dx12.dll";
    CHECK(fsr().probe(*device, {}).reason == "amd_fidelityfx_loader" + end + " not found next to the executable");
    std::ofstream(dir / ("amd_fidelityfx_loader" + end)) << "not a DLL";
    CHECK(fsr().probe(*device, {}).reason == "amd_fidelityfx_upscaler" + end + " not found next to the executable");
    std::ofstream(dir / ("amd_fidelityfx_upscaler" + end)) << "not a DLL";
    const Status s = fsr().probe(*device, {});
    CHECK(!s.available);
    CHECK(s.reason == "FSR failed to start: amd_fidelityfx_loader" + end + ": Windows error 193"); // ERROR_BAD_EXE_FORMAT
    detail::setFsrDirectory({});
    CHECK(fsr().probe(*device, {}).available);
}

TEST_CASE("fsr: the provider is 3.1 on NVIDIA") { // and on every other GPU: the default never takes machine learning
    const auto device = validatedDevice();
    const Status s = fsr().probe(*device, {});
    CHECK(s.available);
    CHECK_MESSAGE(s.reason.empty(), s.reason);
    CHECK_MESSAGE(s.provider.starts_with("FSR 3.1."), s.provider); // 3.1.6 with SDK 2.4.0
    CHECK(!s.machineLearning);
}

TEST_CASE("fsr: the other versions") {
    const auto device = validatedDevice();
    const auto status = [&](const char* version) {
        Options o;
        o.fsrVersion = version;
        return fsr().probe(*device, o);
    };
    const Status two = status("2");
    CHECK(two.available);
    CHECK_MESSAGE(two.provider.starts_with("FSR 2.3."), two.provider);
    CHECK(!two.machineLearning);
    const Status automatic = status("Auto"); // machine learning only on the GPUs that AMD lists
    CHECK(automatic.available);
    CHECK_MESSAGE(automatic.machineLearning == automatic.provider.starts_with("FSR 4."), automatic.provider);
    if (device->caps().vendorId == 0x10DE) {
        CHECK(automatic.provider == fsr().probe(*device, {}).provider);
    }
    const Status unknown = status("7");
    CHECK(!unknown.available);
    CHECK(unknown.reason == "FSR failed to start: no version \"7\": Analytic, Auto or 2");
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("fsr: a Vulkan device without the needs") {
    if (!onVulkan()) {
        CHECK(fsr().vulkanNeeds() != nullptr);
        return;
    }
    const auto device = validatedDevice(false);
    const Status s = fsr().probe(*device, {});
    CHECK(!s.available);
    CHECK(s.reason == "the Vulkan device was created without the extensions of FSR: set r.Upscaler.Mode before the renderer is "
                      "created");
}

TEST_CASE("fsr: the render sizes are those of the quality table") {
    const auto device = makeDevice(fsr());
    const auto upscaler = make(*device);
    CHECK(upscaler->kind() == Kind::Fsr);
    for (const Size output : {Size{2560, 1440}, Size{1280, 720}, Size{961, 541}, Size{64, 64}}) {
        for (const Quality q : {Quality::UltraPerformance, Quality::Performance, Quality::Balanced, Quality::Quality,
                                Quality::UltraQuality, Quality::Native}) {
            CAPTURE(output.width);
            CAPTURE(int(q));
            const Size sdk = must(upscaler->optimalRenderSize(q, output)), table = renderSize(q, output);
            CHECK(table.width - sdk.width <= 1); // the SDK rounds down, the table up
            CHECK(table.height - sdk.height <= 1);
        }
    }
    CHECK(!upscaler->optimalRenderSize(Quality::Quality, {0, 720}).has_value());
}

TEST_CASE("fsr: wrong use is an error") {
    const auto device = makeDevice(fsr());
    const auto upscaler = make(*device);
    rhi::ICommandList& cmd = device->beginFrame();
    Frame f;
    f.render = {32, 32};
    f.outputSize = {64, 64};
    CHECK(!upscaler->record(cmd, f).has_value()); // not configured
    REQUIRE(upscaler->configure(Quality::Performance, {64, 64}).has_value());
    CHECK(!upscaler->record(cmd, f).has_value()); // no textures
    f.render = {33, 32};
    CHECK(!upscaler->record(cmd, f).has_value()); // larger than configured
    CHECK(device->submitAndWait().has_value());
}

// Measured on an RTX 3070 Ti, the same to 0.0005 on d3d12 and vulkan; each limit is half way between right and wrong:
//            FSR 3.1.6                        FSR 2.3.4
//   still    0.0397, bilinear 0.0782: 0.51    0.0235: 0.30
//   jitter   flipped 0.0831: 0.48             flipped 0.0955: 0.25
//   motion   0.0545, flipped 0.1017: 0.54     0.0494, flipped 0.1187: 0.42
//   reset    0.0636, fresh 0.0636: 1.00; without the reset 0.0859: 1.35
//   sizes    after 16 frames, against bilinear: 0.50 to 0.67
//   constant 0.0002 to 0.0004
TEST_CASE("fsr: the contract") {
    ContractOptions o;
    o.limits = {.constant = 0.01, .still = 0.75, .jitter = 0.74, .motion = 0.77, .reset = 1.17, .sizes = 0.83};
    upscalerContract(fsr(), o);
}

TEST_CASE("fsr: the contract with version 2") {
    ContractOptions o;
    o.limits = {.constant = 0.01, .still = 0.65, .jitter = 0.62, .motion = 0.71};
    o.options.fsrVersion = "2";
    o.checks = {1, 2, 3, 4, 8};
    upscalerContract(fsr(), o);
}

// By hand, with --no-skip: AMD's sample notes a GPU crash on NVIDIA at some changes in its user interface.
TEST_CASE("fsr: fifty times the changes of size" * doctest::skip()) {
    ContractOptions o;
    o.limits.sizes = 0.83;
    o.checks = {6};
    o.repeatSizes = 50;
    upscalerContract(fsr(), o);
}

TEST_CASE("fsr: every version and quality gives a better image than scaling up") {
    const auto device = makeDevice(fsr());
    for (const std::string version : {"Analytic", "2"}) {
        Options o;
        o.fsrVersion = version;
        const auto upscaler = make(*device, o);
        for (const Quality q : {Quality::UltraPerformance, Quality::Performance, Quality::Balanced, Quality::Quality,
                                Quality::UltraQuality, Quality::Native}) {
            Run r;
            r.quality = q;
            r.output = {640, 360};
            r.frames = 32 + jitterPhases(q);
            const double error = rms(must(run(*device, *upscaler, r)), truth(r)), plain = rms(bilinear(r), truth(r));
            MESSAGE(version, " quality ", int(q), ": ", error, ", bilinear ", plain);
            CHECK(error < 0.8 * plain);
        }
    }
    CHECK(device->validationErrorCount() == 0);
}

TEST_CASE("fsr: sharpness raises the contrast") {
    const auto device = makeDevice(fsr());
    const auto contrast = [&](float sharpness) { // the mean step between neighbours of the green channel
        Options o;
        o.sharpness = sharpness;
        const auto upscaler = make(*device, o);
        Run r;
        r.output = {640, 360};
        r.frames = 32;
        const ImageF image = must(run(*device, *upscaler, r));
        double sum = 0;
        for (uint32_t y = 0; y < image.height; ++y) {
            for (uint32_t x = 1; x < image.width; ++x) {
                sum += std::abs(double(image.at(x, y)[1]) - image.at(x - 1, y)[1]);
            }
        }
        return sum / (double(image.width - 1) * image.height);
    };
    const double none = contrast(0.0f), some = contrast(0.2f), all = contrast(1.0f);
    MESSAGE("sharpness 0: ", none, ", 0.2: ", some, ", 1: ", all);
    CHECK(none < some);
    CHECK(some < all);
}

TEST_CASE("fsr: an infinite far plane") {
    const auto device = makeDevice(fsr());
    const auto upscaler = make(*device);
    Changed infinite(*upscaler, [](Frame& f) {
        f.infiniteFar = true;
        f.zfar = f.znear * 10000.0f; // the stand-in of the renderer
    });
    Run r;
    r.quality = Quality::Performance;
    r.output = {640, 360};
    r.frames = 64;
    CHECK(rms(must(run(*device, infinite, r)), truth(r)) < 0.8 * rms(bilinear(r), truth(r)));
}

TEST_CASE("fsr: the debug checker is silent") {
    LogCapture log;
    {
        const auto device = validatedDevice();
        for (const char* version : {"Analytic", "2"}) {
            Options o;
            o.fsrVersion = version;
            const auto upscaler = make(*device, o);
            Run r;
            r.output = {640, 360};
            r.reactiveMask = true;
            runFrames(*device, *upscaler, r, 32);
            Changed infinite(*upscaler, [](Frame& f) {
                f.infiniteFar = true;
                f.zfar = f.znear * 10000.0f;
            });
            runFrames(*device, infinite, r, 4);
        }
    }
    const std::vector<std::string> messages = log.with("FSR:");
    CHECK_MESSAGE(messages.empty(), (messages.empty() ? std::string() : messages.front()));
}

TEST_CASE("fsr: a frame time in seconds is reported") { // the debug checker is connected
    LogCapture log;
    const auto device = validatedDevice();
    const auto upscaler = make(*device);
    Changed seconds(*upscaler, [](Frame& f) { f.frameMs /= 1000.0f; });
    Run r;
    r.output = {640, 360};
    runFrames(*device, seconds, r, 2);
    const std::vector<std::string> messages = log.with("FSR:");
    REQUIRE(!messages.empty());
    CHECK_MESSAGE(messages.front().find("frameTimeDelta") != std::string::npos, messages.front());
}

TEST_CASE("fsr: the validation layer") {
    // Silent on D3D12. On Vulkan the shaders of SDK 2.4.0 declare 32-bit formats for storage images of other formats (T5-Q1
    // in the plan). Nothing but that one warning may come: not in the frames, at a change of size, or when all is destroyed.
    LogCapture log;
    {
        const auto device = validatedDevice();
        for (const char* version : {"Analytic", "2"}) {
            Options o;
            o.fsrVersion = version;
            const auto upscaler = make(*device, o);
            for (const Size output : {Size{640, 360}, Size{320, 200}}) {
                Run r;
                r.quality = Quality::Performance;
                r.output = output;
                r.reactiveMask = true;
                runFrames(*device, *upscaler, r, 20);
                // The context goes while the frame that uses it is still open.
                Changed resized(*upscaler, [](Frame&) {}, [&] {
                    REQUIRE(upscaler->configure(Quality::Native, {200, 100}).has_value());
                });
                runFrames(*device, resized, r, 3);
            }
        }
    }
    CHECK(log.with("d3d12 ").empty()); // "d3d12 debug layer", "d3d12 rhi validation"
    const std::vector<std::string> messages = log.with("vulkan validation:");
    CHECK(messages.empty() != onVulkan()); // when a later SDK is clean, --no-validation goes
    for (const std::string& m : messages) {
        CHECK_MESSAGE((m.find("vkCmdDispatch(): the storage image descriptor") != std::string::npos &&
                       m.find("is accessed by a OpTypeImage that has a Format operand") != std::string::npos),
                      m);
    }
}

TEST_CASE("fsr: reactive mask") {
    const auto device = makeDevice(fsr());
    Run r;
    r.quality = Quality::Performance;
    r.output = {640, 360};
    r.frames = 64; // the patch is lit in the last one
    r.flicker = true;
    const auto error = [&](bool mask) {
        r.reactiveMask = mask;
        const auto upscaler = make(*device);
        // At most 0.9, as the renderer's mask: the harness writes 1.
        return rms(must(run(*device, *upscaler, r)), truth(r));
    };
    const double with = error(true), without = error(false);
    MESSAGE("with mask ", with, ", without ", without);
    CHECK(with < without);
}

} // TEST_SUITE
