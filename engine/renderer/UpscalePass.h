#pragma once
// The upscaler SDKs in the frame (plan F9 Task 8): the graph pass around an upscale::IUpscaler, and the choice of the upscaler
// from the r.Upscaler.* cvars. FSR1 is a pass of its own (Fsr1.h); here it is only a possible choice.
#include "PostChain.h"
#include "upscale/Resolve.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace eng::renderer {

class UpscalePass { // owns the IUpscaler
public:
    static Result<std::unique_ptr<UpscalePass>> create(rhi::IDevice& device, std::unique_ptr<upscale::IUpscaler> upscaler);
    UpscalePass(const UpscalePass&) = delete;
    UpscalePass& operator=(const UpscalePass&) = delete;

    upscale::Kind kind() const { return upscaler_->kind(); }
    bool spatial() const { return upscaler_->spatial(); } // then addPass() uses only the colour of the inputs
    // Before the passes of a frame are added: the render size for `output`. Cheap when nothing changed.
    Result<FgSize> configure(upscale::Quality quality, FgSize output);
    // Returns linear HDR of the output size, RGBA16_FLOAT with TextureUsage::Storage. When the upscaler fails while the graph
    // runs, the texture is black, the graph goes on, and takeError() has the reason.
    Result<FgTexture> addPass(FrameGraph& graph, const UpscalerInputs& in);
    std::optional<std::string> takeError() { return std::exchange(error_, std::nullopt); }

private:
    explicit UpscalePass(std::unique_ptr<upscale::IUpscaler> upscaler) : upscaler_(std::move(upscaler)) {}

    std::unique_ptr<upscale::IUpscaler> upscaler_;
    std::optional<std::string> error_;
    bool fresh_ = true; // no frame yet: there is no history
    bool masked_ = false; // a frame since configure() had a reactive mask: every later one gets one too
    struct Configured {
        upscale::Quality quality;
        FgSize output, render;
    };
    std::optional<Configured> configured_;
};

// What a Vulkan device needs so that `mode` works; with `prepare`, or for Auto, so that every mode can be set later. Empty for
// None, FSR1 and MetalFX. It starts no SDK, but the device loads libxess.dll, which knows what XeSS needs.
std::vector<rhi::IVulkanNeeds*> upscalerNeeds(upscale::Mode mode, bool prepare);

// The upscaler of one renderer. It probes an SDK only when the mode asks for it (DLSS makes NVIDIA's driver use the network,
// decision D14 of the plan), falls back as upscale::choose() says, and logs each reason once.
class UpscalerChoice {
public:
    explicit UpscalerChoice(rhi::IDevice& device);
    ~UpscalerChoice();
    UpscalerChoice(const UpscalerChoice&) = delete;
    UpscalerChoice& operator=(const UpscalerChoice&) = delete;

    // Outside a frame: reads the cvars, and makes or removes the upscaler.
    void update(FgSize output);
    void idle(); // in place of update(), for a frame without a glTF scene: no upscaler, no SDK
    // After the frame: an upscaler that failed in it is off from now on.
    void frameDone();

    // Of the last update(). pass() is null for None and FSR1.
    upscale::Kind kind() const { return kind_; }
    upscale::Quality quality() const { return quality_; }
    UpscalePass* pass() const { return pass_.get(); }
    void apply(PostSettings& settings) const;

    // The status for the mode of the cvars: probes what the mode asks for and nothing else.
    const upscale::StatusSet& status();
    // The same without the network (upscale::Provider::quickReason) for what the mode does not ask for. `checked`: false where
    // only a probe can tell. With `probeAll` everything is probed.
    upscale::StatusSet report(bool probeAll, std::array<bool, 6>& checked);
    // What is known by now: it probes nothing.
    upscale::StatusSet known(std::array<bool, 6>& checked) const;

private:
    struct Failure {
        std::string reason;
        bool always = true; // false: only with this quality and size
        upscale::Quality quality{};
        FgSize output{};
    };
    void probe(const upscale::Provider& p);
    void probeFor(upscale::Mode mode);
    upscale::StatusSet effective() const; // with the failures
    void fail(upscale::Kind kind, Failure failure);
    void logOnce(const std::string& reason);
    void readOptions(); // a changed one gives the upscaler that reads it a new chance

    rhi::IDevice& device_;
    upscale::StatusSet probed_;
    std::array<bool, 6> done_{}; // probed
    std::array<std::optional<Failure>, 6> failures_;
    upscale::StatusSet status_; // the last answer of status()
    std::unique_ptr<UpscalePass> pass_;
    upscale::Options options_, passOptions_; // of the cvars, and those that pass_ was made with
    upscale::Kind kind_ = upscale::Kind::None;
    upscale::Quality quality_ = upscale::Quality::Quality;
    FgSize output_;
    std::vector<std::string> logged_;
};

// The cvars. In reference mode the mode is None, unless it was set at Console.
upscale::Mode upscalerMode();
upscale::Quality upscalerQuality();
upscale::Options upscalerOptions();

} // namespace eng::renderer
