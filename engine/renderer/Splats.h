#pragma once
// KHR_gaussian_splatting pass (plan F6b Task 3; SplatMath.h, shaders/splat/). Splat primitives join the back-to-front
// list of the BLEND draws by the distance to their world bounds centre (on a tie the mesh first); neighbours of one
// colour space form a run whose splats are sorted together, back to front, so interleaved clouds blend correctly. A run
// is drawn premultiplied into an RGBA16_FLOAT target against the scene's depth and composited over the scene colour, so
// all blending between splats happens in the splat colour space (README).
//
// CPU path (T0): prepare() computes keys and views, sorts, and writes one dynamic vertex buffer in sorted order; it keeps
// the buffer while camera, worlds, visibility, budget and SH degree are unchanged.
#include "DrawList.h"
#include "SplatMath.h"
#include "asset/ModelData.h"
#include "rhi/Rhi.h"
#include "scene/Scene.h"

#include <engine/CVar.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <set>
#include <span>
#include <vector>

namespace eng::renderer {

// r.Splat.*. Registered here, but MaxSplats and SHDegree (EffectsQuality rows) by engine/settings.
struct SplatCVars {
    CVar* enable = nullptr;      // r.Splat.Enable (RequiresPipelineRebuild): 0 = the README's point-cloud fallback
    CVar* maxSplats = nullptr;   // r.Splat.MaxSplats: splats drawn per scene, read every frame
    CVar* shDegree = nullptr;    // r.Splat.SHDegree: highest evaluated SH degree, read every frame
    CVar* t0MaxSplats = nullptr; // r.Splat.T0MaxSplats: the T0 budget (the smaller of the two wins)
    CVar* forceCpu = nullptr;    // r.Splat.ForceCpu: the CPU path on T1 / T2
};
const SplatCVars& splatCVars();

// The splats a scene on a tier-`tier` device may draw per frame (r.Splat.MaxSplats, on T0 also r.Splat.T0MaxSplats).
uint32_t splatBudget(int tier);

// What a scene instantiates (nodes x instances), hidden nodes included.
struct SplatTotals {
    uint32_t primitives = 0;
    uint64_t splats = 0;
    int shDegree = 0; // the highest of any cloud
};
SplatTotals splatTotals(const asset::ModelData& model, const scene::SceneInstance& scene);

struct SplatItem { // as DrawItem
    uint32_t draw, primitive;
    float distance;
    asset::SplatColorSpace colorSpace;
};

class SplatRenderer { // one per ModelRenderer; created only when the scene has a splat primitive (r.Splat.Enable = 1)
public:
    // `model` and `scene` must outlive the renderer (ModelRenderer's own references).
    static Result<std::unique_ptr<SplatRenderer>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir,
                                                         rhi::Format color, const asset::ModelData& model,
                                                         const scene::SceneInstance& scene);
    ~SplatRenderer();
    SplatRenderer(const SplatRenderer&) = delete;
    SplatRenderer& operator=(const SplatRenderer&) = delete;

    Result<void> resize(uint32_t width, uint32_t height); // the RGBA16_FLOAT target
    // Inside a frame, outside a render pass: the visible items, merged into runs against the sorted blend list; sorts
    // every run.
    Result<void> prepare(rhi::ICommandList& cmd, const SplatCamera& camera, std::span<const DrawItem> blend);
    struct Run { // drawn after `afterBlend` blend items; elements [first, first + count) of the sorted order
        uint32_t afterBlend;
        uint32_t first, count;
        asset::SplatColorSpace colorSpace;
    };
    std::span<const Run> runs() const { return runs_; }
    // Called between render passes; opens its own two: splats -> target (depth test), target -> color. `color` and
    // `depth` are in RenderTarget / DepthWrite on entry and exit.
    Result<void> record(rhi::ICommandList& cmd, const Run& run, rhi::TextureHandle color, rhi::TextureHandle depth,
                        bool gammaEncode);
    // Of the last prepare(): the elements of all runs, and its CPU milliseconds.
    uint32_t lastDrawn() const { return lastDrawn_; }
    double lastCpuMs() const { return lastCpuMs_; }

private:
    struct Instance { // one splat primitive of one draw, in scene order (the instance index of SplatRef)
        uint32_t draw, primitive;
        const asset::SplatCloud* cloud;
        std::array<float, 3> centre; // of the primitive's bounds
        uint32_t refFirst = 0, refCount = 0; // its range of refs_
    };
    struct Visible { // the inputs a frame's order and views depend on, per run item
        uint32_t instance;
        uint32_t run;
        scene::Mat4 world;
        bool operator==(const Visible& o) const { return instance == o.instance && run == o.run && world.m == o.world.m; }
    };
    struct Pass { // a pipeline with its shaders
        rhi::ShaderHandle vs, ps;
        rhi::PipelineHandle pipeline;
    };

    SplatRenderer(rhi::IDevice& d, const asset::ModelData& m, const scene::SceneInstance& s)
        : dev_(d), model_(m), scene_(s) {}
    Result<void> init(const std::filesystem::path& shaderDir, rhi::Format color);
    Result<void> select(uint32_t budget); // refs_ and the buffers sized by it
    void warnTransforms(uint32_t draw, const SplatInstance& instance);
    void collect(const SplatCamera& camera, std::span<const DrawItem> blend); // runs_ and visible_
    Result<void> prepareCpu(const SplatCamera& camera, int shDegree);

    rhi::IDevice& dev_;
    const asset::ModelData& model_;
    const scene::SceneInstance& scene_;
    int tier_ = 0;
    rhi::Format colorFormat_ = rhi::Format::RGBA8_UNORM;
    Pass splat_, composite_;
    rhi::TextureHandle target_;
    rhi::ResourceState targetState_ = rhi::ResourceState::Undefined;
    uint32_t width_ = 0, height_ = 0;

    std::vector<Instance> instances_;
    std::vector<SplatRef> refs_;
    uint32_t budget_ = 0; // of refs_; 0 = not selected yet
    std::vector<Run> runs_;
    std::vector<Visible> visible_;
    std::set<int> warnedNodes_;
    uint32_t lastDrawn_ = 0;
    double lastCpuMs_ = 0.0;

    // CPU path.
    rhi::BufferHandle views_; // dynamic, per-instance SplatView
    bool cpuValid_ = false;   // views_ holds the frame described by the members below
    std::vector<Visible> cpuVisible_;
    std::vector<Run> cpuRuns_;
    SplatCamera cpuCamera_;
    int cpuDegree_ = -1;
};

} // namespace eng::renderer
