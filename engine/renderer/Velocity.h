#pragma once
// Motion vectors (plan F8 Task 4): RG16_FLOAT, uv(current) - uv(previous) of every render pixel, both without jitter. The
// camera's motion comes from the scene depth, then every opaque or MASK draw that moved since the last frame is drawn over
// it with its previous pose. BLEND and transmissive draws and splats write none. Not on T0.
#include "DrawList.h"
#include "FrameGraph.h"
#include "GpuModel.h"
#include "Permutation.h"
#include "upscale/Upscaler.h"

#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

namespace eng::renderer {

struct MotionFrame {
    std::array<float, 16> viewProj{}, prevViewProj{}; // both unjittered
    std::array<float, 2> jitterPixels{};              // of this frame's scene depth
    bool reset = false;                               // no previous frame: the motion is 0
};

// What the last frame drew.
struct PreviousPose {
    ObjectCB object{};
    std::vector<float> joints, weights;   // contents of the draw's joint / morph weight buffers, else empty
    std::vector<PbrVertex> vertices;      // stream 0 of a CPU-deformed draw, else empty
};

// The bindings and state of a draw in the main pass, asked for only when it moved.
struct VelocityDraw {
    using Resource = std::variant<rhi::BufferBinding, rhi::TextureHandle, rhi::SamplerHandle>;
    PermutationKey key; // SKIN / MORPH
    rhi::VertexLayout layout;
    rhi::CullMode cull = rhi::CullMode::None;
    std::map<std::string, Resource> resources; // by shader name: Material, base colour, Object, joints, morph targets
};

class VelocityPass {
public:
    static Result<std::unique_ptr<VelocityPass>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir);
    ~VelocityPass();
    VelocityPass(const VelocityPass&) = delete;
    VelocityPass& operator=(const VelocityPass&) = delete;

    // The draw moves in the coming frame: `pose` is what the last frame had. The first call for a draw in a frame counts.
    void keepPrevious(uint32_t draw, uint32_t primitive, PreviousPose pose);
    void resetHistory();
    // Inside a frame: the camera motion, then every draw of `opaque` that keepPrevious() got and that the last frame drew
    // too (one that was hidden has no history and moves with the camera only). `describe` gives a draw's state.
    Result<FgTexture> addPasses(FrameGraph& graph, FgTexture depth, FgSize size, const MotionFrame& motion,
                                std::span<const DrawItem> opaque, const std::function<VelocityDraw(const DrawItem&)>& describe);
    uint32_t lastMovedDraws() const { return movedDraws_; }

private:
    using Key = std::pair<uint32_t, uint32_t>; // draw, primitive
    using Resource = VelocityDraw::Resource;
    struct Shaders {
        rhi::ShaderHandle vs, ps;
        std::vector<rhi::BindGroupLayout> layouts;
    };
    struct Buffer { // dynamic, holds a previous pose; `size` in bytes
        rhi::BufferHandle handle;
        uint64_t size = 0;
    };
    struct Buffers {
        Buffer joints, weights, vertices;
    };
    using PipelineKey = std::tuple<uint8_t, rhi::CullMode, rhi::FrontFace, rhi::PrimitiveTopology>;

    explicit VelocityPass(rhi::IDevice& device) : dev_(device) {}
    Result<void> load(Shaders& out, const char* shader, const std::string& key);
    Result<rhi::PipelineHandle> pipeline(const VelocityDraw& draw, const DrawItem& item);
    Result<void> upload(Buffer& buffer, std::span<const std::byte> data, rhi::BufferUsage usage, const char* name);
    Result<rhi::BindGroupHandle> group(rhi::PipelineHandle pipeline, const Shaders& shaders, uint32_t space,
                                       const std::map<std::string, Resource>& resources);

    rhi::IDevice& dev_;
    std::filesystem::path shaderDir_;
    Shaders camera_;
    rhi::PipelineHandle cameraPipeline_;
    std::map<uint8_t, Shaders> shaders_; // by FeatureGroup bits
    std::map<PipelineKey, rhi::PipelineHandle> pipelines_;
    std::map<Key, PreviousPose> kept_; // for the coming frame
    std::map<Key, Buffers> buffers_;
    std::vector<uint64_t> drawn_; // by draw: the last frame that drew it, 0 = none
    uint64_t frame_ = 1;
    uint32_t movedDraws_ = 0;
};

// Clip space of this frame -> clip space of the last frame (column-major), for points and for the infinitely far
// background. Exactly the identity when both cameras are equal.
struct Reprojection {
    std::array<float, 16> points{}, background{};
};
Reprojection reprojection(const std::array<float, 16>& viewProj, const std::array<float, 16>& prevViewProj);

// A step of the animation time that still is motion: 0 .. 0.25 s. False for NaN.
inline bool continuousStep(double seconds) { return seconds >= 0.0 && seconds <= 0.25; }

// Tells the renderer when the history of the active scene is not of the frame before (plan F8 Task 4): another scene, output
// size, r.ScreenPercentage or r.TAA.* value, another upscaler or quality of it, or a time step below 0 or above 0.25 s.
class HistoryGuard {
public:
    struct State {
        uint32_t scene = 0, width = 0, height = 0;
        bool taa = false;
        uint32_t screenPercentage = 100;
        uint32_t taaSamples = 8;
        float taaHistoryWeight = 0.9f;
        upscale::Kind upscaler = upscale::Kind::None; // plan F9 Task 8
        upscale::Quality quality = upscale::Quality::Quality;
        bool operator==(const State&) const = default;
    };
    // Once per frame: true = reset. The first frame does.
    bool changed(const State& state, double time) {
        const bool r = !last_ || *last_ != state || !continuousStep(time - time_);
        step_ = r ? 0.0 : time - time_;
        last_ = state;
        time_ = time;
        return r;
    }
    double step() const { return step_; } // seconds from the frame before to that of the last changed(); 0 on a reset

private:
    std::optional<State> last_;
    double time_ = 0.0, step_ = 0.0;
};

} // namespace eng::renderer
