#pragma once
// The contract between the renderer and an upscaler (plan F9 Task 3). It knows only the RHI: the SDK adapters work and are
// tested without the renderer (tests/unit/upscale). Mode, quality and the reasons: Resolve.h.
#include "rhi/Foreign.h"
#include "rhi/Rhi.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace eng::upscale {

enum class Kind : uint8_t { None, Fsr1, Fsr, Dlss, Xess, MetalFx };
enum class Quality : uint8_t { UltraPerformance, Performance, Balanced, Quality, UltraQuality, Native }; // r.Upscaler.Quality

struct Size {
    uint32_t width = 0, height = 0;
    bool operator==(const Size&) const = default;
};

// Whether an upscaler can run on this device.
struct Status {
    bool available = false;
    std::string reason;           // empty when available
    std::string provider;         // e.g. "FSR 3.1.6", "DLSS 310.9.16 preset K", "XeSS 2.0.2 DP4a"
    bool machineLearning = false; // FSR 4
    bool xmx = false;             // XeSS on Intel XMX units
    bool spatial = false;         // IUpscaler::spatial(); not set for FSR1
    std::string fallback;         // available, but as a weaker kind: why. Else empty
};
using StatusSet = std::array<Status, 6>; // by Kind; the entry of None is not used

// One frame for an SDK upscaler (FSR1 is a pass of the renderer).
struct Frame {
    // color: linear HDR, jittered, RGBA16_FLOAT; depth: D32_FLOAT, 0 near .. 1 far; motion: RG16_FLOAT, uv(current) -
    // uv(previous) without the jitter; reactive: R8_UNORM, 0 = trust the history, may be null. All of render size and in
    // ComputeRead. output: RGBA16_FLOAT with TextureUsage::Storage and CopyDst (DLSS clears it with a transfer command on
    // Vulkan), of output size and in ComputeWrite. Each texture is in the same state after record().
    rhi::TextureHandle color, depth, motion, reactive, output;
    std::array<float, 2> jitterPixels{}; // the image was moved by this: x right, y down, render pixels
    Size render, outputSize;
    float exposure = 1.0f, znear = 0, zfar = 0, yfov = 0, frameMs = 0; // yfov in radians
    bool infiniteFar = false; // zfar is then a finite stand-in
    bool reset = false;       // the history is invalid
};

struct TestSigns {
    float jitter = 1.0f, motion = 1.0f; // factors on the values that go to the SDK; set only by tests
};

struct Options {
    std::string dlssPreset = "K", fsrVersion = "Analytic"; // r.Upscaler.DLSS.Preset, r.Upscaler.FSR.Version
    float sharpness = 0.2f;                                 // r.Upscaler.Sharpness
    TestSigns signs;
    bool metalFxTemporal = true; // false: the spatial kind of MetalFX. Set only by tests
};

class IUpscaler {
public:
    virtual ~IUpscaler() = default; // releases what the GPU may still use through rhi::IForeignAccess::defer()
    virtual Kind kind() const = 0;
    // Only scales: it reads color and output of Frame and nothing else, and TAA stays in front of it. Fixed for the object.
    virtual bool spatial() const { return false; }
    virtual Result<Size> optimalRenderSize(Quality q, Size output) = 0;
    // Makes or remakes the feature of the SDK; cheap when nothing changed.
    virtual Result<void> configure(Quality q, Size output) = 0;
    // Outside a render pass. Afterwards pipeline and bind groups count as unset (rhi::IForeignAccess::record). The caller
    // keeps the values of Frame::reactive at most 0.9, as the guide of FSR asks (renderer/Taa.cpp ReactivePass does).
    virtual Result<void> record(rhi::ICommandList& cmd, const Frame& frame) = 0;
};

struct Provider {
    Kind kind = Kind::None;
    Status (*probe)(rhi::IDevice& device, const Options& options) = nullptr;
    Result<std::unique_ptr<IUpscaler>> (*create)(rhi::IDevice& device, const Options& options) = nullptr;
    rhi::IVulkanNeeds* (*vulkanNeeds)() = nullptr; // may return null; the object lives as long as the process
    // Set when probe() has side effects outside the process (DLSS: NVIDIA's driver goes to the network). Why the upscaler is
    // off, as far as that is known without them; empty: only probe() can tell.
    std::string (*quickReason)(rhi::IDevice& device) = nullptr;
};

// Fsr, Dlss, Xess: a stub when built without the SDK. A build with the Metal backend has MetalFx as the fourth.
std::span<const Provider> providers();
inline constexpr const char* kFsr1Provider = "FSR 1.0.2"; // the version of third_party/fsr1
// Fsr1, and MetalFx for a build without its provider; the other entries are empty.
StatusSet fixedStatus(rhi::IDevice& device);
StatusSet probeAll(rhi::IDevice& device, const Options& options); // fixedStatus() and probe() of every provider

namespace detail { // <sdk>/*.cpp, for Registry.cpp
std::span<const Provider>& testProviders(); // not empty: providers() returns these. Set only by tests
Provider fsrProvider();
Provider dlssProvider();
Provider xessProvider();
Provider metalFxProvider(); // only with the Metal backend
} // namespace detail

} // namespace eng::upscale
