#pragma once
// KHR_gaussian_splatting pass (plan F6b Task 3; SplatMath.h, shaders/splat/). Splat primitives join the back-to-front
// list of the BLEND draws by the distance to their world bounds centre (on a tie the mesh first); neighbours of one
// colour space form a run whose splats are sorted together, back to front, so interleaved clouds blend correctly. A run
// is drawn premultiplied into an RGBA16_FLOAT target against the scene's depth and composited over the scene colour, so
// all blending between splats happens in the splat colour space (README).
//
// GPU path (T1 / T2, plan F6b Task 4): recordSort() dispatches shaders/splat/prepare.hlsl over every element of the frame
// (keys and views) and sorts each run with SplatSorter; the splats are drawn from the storage buffers.
// CPU path (T0, or r.Splat.ForceCpu = 1): prepare() computes keys and views, sorts, and writes one dynamic vertex buffer in sorted order; it keeps
// the buffer while camera, worlds, visibility, budget and SH degree are unchanged.
#include "DrawList.h"
#include "FrameGraph.h"
#include "SplatMath.h"
#include "SplatSort.h"
#include "asset/ModelData.h"
#include "rhi/Rhi.h"
#include "scene/Scene.h"

#include <engine/CVar.h>

#include <array>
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
    CVar* t0MaxSplats = nullptr; // r.Splat.T0MaxSplats: the budget of the CPU-only path, see splatBudget (the smaller of the two wins)
    CVar* forceCpu = nullptr;    // r.Splat.ForceCpu: the CPU path on T1 / T2
};
const SplatCVars& splatCVars();

// The splats a scene may draw per frame on a device (r.Splat.MaxSplats; also r.Splat.T0MaxSplats where the CPU sort is the only
// one: T0, and plan F10 Task 13 a T1 device without the storage buffers of the GPU sort, DeviceLimits.h).
uint32_t splatBudget(const rhi::DeviceCaps& caps);

// The GPU path: T1 / T2 without r.Splat.ForceCpu, on a device whose compute stage binds the 7 storage buffers of
// shaders/splat/prepare.hlsl (plan F11 Task 5: Vulkan guarantees 4). Every other device sorts on the CPU.
bool splatGpuSort(const rhi::DeviceCaps& caps);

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

    void resize(uint32_t width, uint32_t height); // of the colour target
    // Inside a frame: the visible items, merged into runs against the sorted blend list. The CPU path sorts them here, the
    // GPU path (gpuSort()) writes the inputs of recordSort(). `copySize` (plan F8 Task 11): the runs are also drawn into the
    // transmission copy of that size; the order is the same, the views are its own.
    Result<void> prepare(const SplatCamera& camera, std::span<const DrawItem> blend, FgSize copySize = {});
    bool gpuSort() const { return !runs_.empty() && gpuFrame_; }
    // Outside a render pass, before the first record() of the frame: keys, views and the sort of every run.
    Result<void> recordSort(rhi::ICommandList& cmd);
    struct Run { // drawn after `afterBlend` blend items; elements [first, first + count) of the sorted order
        uint32_t afterBlend;
        uint32_t first, count;
        asset::SplatColorSpace colorSpace;
    };
    std::span<const Run> runs() const { return runs_; }
    // The RGBA16_FLOAT layer the runs of a frame are drawn into, one after the other.
    FgTexture createLayer(FrameGraph& graph) const { return createLayer(graph, {width_, height_}); }
    FgTexture createLayer(FrameGraph& graph, FgSize size) const;
    // The callback of a raw pass that uses `layer` and `color` as Color and `depth` as Depth and leaves `layer` in
    // ShaderRead. It opens two render passes: splats -> layer (depth test), layer -> color, and orders its attachment
    // writes against the passes around it.
    struct Output { // what `color` holds
        bool gammaEncode = true;   // the output is a UNORM target: gamma 2.2 values
        bool linearOutput = false; // plan F8 Task 3: `color` is linear RGBA16_FLOAT before `exposure` and `tonemap`
        float exposure = 1.0f;
        uint32_t tonemap = 0; // TonemapOp
    };
    Result<void> record(FgContext& c, const Run& run, FgTexture color, FgTexture depth, FgTexture layer, const Output& output);
    // Plan F8 Task 11: the same into the transmission copy, linear RGBA8_UNORM of the prepared `copySize`, so what is brighter
    // than 1 is cut off. `output` is the one of the main pass; its linearOutput does not matter.
    Result<void> recordIntoCopy(FgContext& c, const Run& run, FgTexture copy, FgTexture copyDepth, FgTexture layer, FgSize size,
                                const Output& output);
    Result<void> prepareLinearOutput(); // the pipeline of Output::linearOutput, made once
    // Of the last prepare(): the elements of all runs, and its CPU milliseconds (with recordSort()).
    uint32_t lastDrawn() const { return lastDrawn_; }
    double lastCpuMs() const { return lastCpuMs_; }
    // Tests: the sorted keys and element indices of the last recordSort() (state ShaderRead); null on the CPU path.
    struct GpuOrder {
        rhi::BufferHandle keys, order;
    };
    GpuOrder gpuOrder() const { return gpuFrame_ ? GpuOrder{gpuKeys_, gpuOrder_} : GpuOrder{}; }

private:
    struct Instance { // one splat primitive of one draw, in scene order (the instance index of SplatRef)
        uint32_t draw, primitive;
        const asset::SplatCloud* cloud;
        std::array<float, 3> centre; // of the primitive's bounds
        uint32_t refFirst = 0, refCount = 0; // its range of refs_
        uint32_t geometryFirst = 0, shFirst = 0; // GPU: of its cloud, in splats / in uints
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
    Result<void> linearComposite(rhi::PipelineHandle& pipeline, rhi::Format format); // makes it once
    struct Target { // of drawRun()
        FgTexture color, depth, layer;
        FgSize size;
        rhi::PipelineHandle composite;
        bool copy; // the views of the transmission copy
    };
    Result<void> drawRun(FgContext& c, const Run& run, const Target& t, const std::array<uint32_t, 2>& mode, float exposure);
    Result<void> select(uint32_t budget); // refs_ and the buffers sized by it
    void warnTransforms(uint32_t draw, const SplatInstance& instance);
    void collect(const SplatCamera& camera, std::span<const DrawItem> blend); // runs_ and visible_
    Result<void> prepareCpu(const SplatCamera& camera, int shDegree);
    Result<void> prepareGpu(const SplatCamera& camera, int shDegree);
    Result<void> uploadClouds(); // once: geometry and SH of every cloud
    Result<rhi::BufferHandle> splatBuffer(uint64_t bytes, bool dynamic, const char* name,
                                          std::span<const std::byte> init = {});

    rhi::IDevice& dev_;
    const asset::ModelData& model_;
    const scene::SceneInstance& scene_;
    bool gpuPath_ = false; // DeviceLimits.h lacksSplatCompute
    rhi::Format colorFormat_ = rhi::Format::RGBA8_UNORM;
    Pass splat_, composite_;
    rhi::PipelineHandle compositeLinear_; // composite_ into RGBA16_FLOAT
    rhi::PipelineHandle compositeCopy_;   // composite_ into RGBA8_UNORM, the transmission copy
    uint32_t width_ = 0, height_ = 0;
    FgSize copySize_; // of the last prepare(), 0 = no copy

    std::vector<Instance> instances_;
    std::vector<SplatRef> refs_;
    uint32_t budget_ = 0; // of refs_; 0 = not selected yet
    std::vector<Run> runs_;
    std::vector<Visible> visible_;
    std::set<int> warnedNodes_;
    uint32_t lastDrawn_ = 0;
    double lastCpuMs_ = 0.0;

    // CPU path.
    rhi::BufferHandle views_;     // dynamic, per-instance SplatView
    rhi::BufferHandle copyViews_; // the same for the transmission copy, `cpuCopySize_`
    FgSize cpuCopySize_;
    bool cpuValid_ = false;   // views_ holds the frame described by the members below
    std::vector<Visible> cpuVisible_;
    std::vector<Run> cpuRuns_;
    SplatCamera cpuCamera_;
    int cpuDegree_ = -1;

    // GPU path (T1 / T2).
    bool gpuFrame_ = false; // the last prepare() took it
    Pass gpuSplat_;         // splat_gpu.hlsl
    rhi::ShaderHandle prepareShader_;
    rhi::PipelineHandle preparePipeline_;
    std::unique_ptr<SplatSorter> sorter_;
    rhi::BufferHandle gpuGeometry_, gpuSh_; // per scene
    rhi::BufferHandle gpuRefs_;             // per budget
    rhi::BufferHandle gpuInstances_;        // dynamic, a row per visible instance
    uint32_t gpuInstanceRows_ = 0;
    rhi::BufferHandle gpuKeys_, gpuOrder_, gpuViews_; // written by prepare.hlsl, `gpuElements_` elements
    uint32_t gpuElements_ = 0;
    rhi::BufferHandle gpuCopyViews_; // gpuViews_ for the transmission copy, made with the first one
    rhi::BindGroupHandle prepareGroup_, prepareCopyGroup_; // from prepareGpu() to recordSort()
};

} // namespace eng::renderer
