#pragma once
// Passes of a glTF scene, declared in the frame graph (plan F8 Task 2, FrameGraph.h): "shadow", "transmission",
// "transmission.mips", "splats.sort", "main.0", then "splats.<n>" and "main.<n>" in turns; each only when it has something to
// draw ("main.0" always).
// The main pass (plan F3 Task 4 / Task 5): one render pass into the colour target with a D32 depth buffer, in
// glTF-Sample-Renderer v1.1.0 drawScene order (renderer.js):
//   1. clear (r.Background=Color: the background colour; Environment: black, the background covers it);
//   2. environment background (r.Background=Environment): Skybox.h, shaders/ibl/background.hlsl, depth test off;
//   3. opaque + mask front-to-back (MASK discards below alphaCutoff in pbr.hlsl);
//   4. blend back-to-front (standard alpha blending, depth test, no depth write).
// Plan F8 Task 4: with enableMotion() the motion vectors of the frame follow (Velocity.h: "motion.camera", "motion.draws").
// The tonemap runs in the fragment shaders (shaders/post/tonemap.hlsl), or after this in the HDR path (PostChain.h).
// Plan F6 Task 7 (KHR_materials_transmission, Transmission.h): a draw whose key keeps the TRANS group and whose
// material has the transmission bit (kExtTransmission, with r.Transmission.Enable = 1) is transmissive: it leaves the
// opaque / blend lists. With at least one, before the render pass the transmission pass renders the environment, the
// opaque draws and (r.Transmission.Quality 3) the blend draws with LINEAR_OUTPUT into its target and generates the mips;
// the main pass order becomes background, opaque front-to-back, transmissive back-to-front (Sample-Renderer
// sortPrimitivesByDepth; its pipeline as its alphaMode says), blend back-to-front. A scene without a transmissive draw
// records exactly the F5 commands and allocates no target.
// Plan F6b Task 3 (KHR_gaussian_splatting, Splats.h): splat runs are drawn between the blend draws; the main pass is split
// around each run. A frame without a run records exactly the F6 commands.
// Punctual lights and shadows (plan F3 Task 7, Lights.h / Shadows.h): before the render pass, a depth-only pass renders
// the casters (OPAQUE + MASK triangles; BLEND casts none) of every shadow tile into the D32 shadow atlas
// (shaders/shadow/shadow.hlsl, cull none, frustum-culled per tile); the lit pass binds space1 = the object's light list
// (cbuffer Lights, one per distinct per-object selection), the tiles (cbuffer Shadows) and the atlas.
// IBL (Ibl.h): the environment of EnvironmentDesc: an .hdr filtered as Sample-Renderer's iblSampler (GPU passes on
// T1 / T2, the CPU twin at T0), or "builtin", the deterministic CPU gradient of builtin:pbr-spheres (builtin/Ibl.h:
// 32 x 32 sky / ground cube, GGX prefilter, Lambertian irradiance, GGX BRDF LUT).
//
// Pipelines (shaders/pbr/pbr.hlsl): permutation <TIER>_SKIN<s>_MORPH<m>_UNLIT<u> (Vulkan T2, D3D11 T1 / T0 by the
// device's tier; plan F6 Task 3: UNLIT1 for KHR_materials_unlit), keyed by the key's feature groups, cull
// (doubleSided=false: back), front face (glTF counter-clockwise; a negative determinant flips it to clockwise, glTF 2.0
// §3.7.4), blend and topology. Bind groups: space0 frame (per frame),
// space2 material (per material and permutation), space3 draw (per node-primitive and permutation: world, normal
// matrix, joint matrices, morph weights / deltas).
#include "Deform.h"
#include "DrawList.h"
#include "Clusters.h"
#include "FrameGraph.h"
#include "GpuModel.h"
#include "Ibl.h"
#include "IblSh.h"
#include "InstanceBatches.h"
#include "Lights.h"
#include "Permutation.h"
#include "RenderSettings.h"
#include "Shadows.h"
#include "Skybox.h"
#include "Splats.h"
#include "Ssao.h"
#include "Transmission.h"
#include "Velocity.h"
#include "interactivity/ObjectModel.h"
#include "scene/Animation.h"
#include "scene/Scene.h"

#include <engine/Scene.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <variant>

namespace eng::renderer {

struct FrameParams {
    scene::Mat4 view;
    scene::Mat4 proj;
    scene::Vec3 cameraPosition{0, 0, 0};
    float yfov = 0.785398163f;
    float aspect = 1.0f;
    bool gammaEncode = true;     // UNORM target: the shader's gamma 2.2 output encode (as Sample-Viewer)
    bool environmentBackground = true;
    float clear[4] = {0, 0, 0, 1}; // target-space clear value (linear for sRGB targets)
    float exposure = 1.0f;         // r.Exposure
    float intensity = 1.0f;        // r.IBL.Intensity
    bool shDiffuse = false;        // r.IBL.DiffuseMode = SH (IblSh.h)
    // Plan F8 Task 10, r.AO.Mode = SSAO (Ssao.h): no effect on T0 and in a scene without an opaque triangle.
    bool ssao = false;
    float aoRadius = 0.5f;    // r.AO.Radius, world units
    float aoIntensity = 1.0f; // r.AO.Intensity
    float rotationDeg = 0.0f;      // r.IBL.Rotation (about +Y, gl-matrix rotateY)
    float backgroundBlur = 0.0f;   // r.Background.Blur (u_EnvBlurNormalized)
    uint32_t tonemap = 0;          // TonemapOp
    float znear = 0.01f, zfar = 100.0f; // the camera's planes (cascade splits)
    LightingSettings lighting;     // effectiveLighting() of this frame (punctual lights / shadows)
    // Plan F8 Task 3, the HDR path (PostChain.h): `color` is RGBA16_FLOAT and gets linear colour, before exposure, tonemap
    // and output encoding. The other values stay those of the output, and display-referred colours (`clear`, splats) go
    // through the inverse of its transform, so they come out as in the direct path.
    bool linearOutput = false;
    // Plan F8 Task 4: moves the rasterised image by this many pixels of the render size (x right, y down; Jitter.h). `proj`
    // is without it, and so are the shadows and the motion vectors.
    std::array<float, 2> jitterPixels{};
    float deltaSeconds = 0.0f; // from the frame before, by the animation time (UpscalerInputs)
    // Plan F9 Task 8, for UpscalerInputs too: the camera has no far plane (`zfar` is a stand-in), the time of the frame.
    bool infiniteFar = false;
    float frameMs = 0.0f;
    // Set = keep the colour before the first BLEND, transmissive or splat draw (ModelRenderer::opaqueColor()). Adds a pass
    // that copies its argument, the colour target, and returns the copy; called when such a draw exists.
    std::function<Result<FgTexture>(FgTexture)> copyColor;
};

// The IBL environment of a scene: "builtin" or an .hdr file, filtered with `params`, or the light of the asset (plan F8
// Task 9, EXT_lights_image_based; AssetIbl.h), which takes the place of `source`.
struct EnvironmentDesc {
    std::string source = "builtin";
    ibl::Params params;
    int assetLight = -1; // ModelData::imageBasedLights
    bool operator==(const EnvironmentDesc&) const = default;
};

class ModelRenderer {
public:
    // Plan F16 Task 6: `writes` = what the asset's behaviour graph can write (null: no valid graph). Its nodes, weights
    // and materials get dynamic buffers as the animated ones do, and no animation plays by itself: the active set starts
    // empty (the pose is the rest pose, which `scene` must have).
    static Result<std::unique_ptr<ModelRenderer>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir,
                                                         rhi::Format colorFormat, const asset::ModelData& model,
                                                         scene::SceneInstance& scene,
                                                         const EnvironmentDesc& environment,
                                                         std::vector<asset::Diagnostic>& diags, int variant = -1,
                                                         const interactivity::WriteSet* writes = nullptr);
    ~ModelRenderer();
    ModelRenderer(const ModelRenderer&) = delete;
    ModelRenderer& operator=(const ModelRenderer&) = delete;

    void resize(uint32_t width, uint32_t height); // of the colour target; costs nothing, called every frame
    rhi::IDevice& device() const { return dev_; }
    const InstantiateStats& createStats() const { return createStats_; } // plan F8 Task 12: of create(); otherMs is 0
    // Rebuilds the IBL when `environment` differs from the current one (outside a frame).
    Result<void> setEnvironment(const EnvironmentDesc& environment);
    const EnvironmentDesc& environment() const { return environment_; }
    // Inside a frame: adds the scene's passes into `color` (size = the last resize). The graph is executed in the same
    // frame, before the next update(), addPasses() or the end of this object. After an error the graph is not executed.
    Result<void> addPasses(FrameGraph& graph, FgTexture color, const FrameParams& frame);
    // Plan F8 Task 3: the depth of the passes that the last addPasses() added (readable with FrameParams::linearOutput).
    FgTexture sceneDepth() const { return sceneDepth_; }
    // Plan F8 Task 4: motion vectors (Velocity.h) of every following frame; call it before update(). Off and without cost at
    // the start; always off on T0. A change resets the history.
    Result<void> enableMotion(bool on);
    // The frame before the next one does not belong to it (camera cut, time jump, resize, scene switch): no motion, and
    // whoever keeps earlier frames drops them. A new renderer starts so.
    void resetHistory();
    uint64_t historyFrame() const { return historyFrame_; } // frames added since the last reset; selects the jitter
    // Of the last addPasses(): the motion texture (null with motion off), whether its frame was the first after a reset, the
    // draws that moved, and the copy that FrameParams::copyColor made (null without a transparent draw).
    FgTexture motion() const { return motionTexture_; }
    bool motionReset() const { return motionReset_; }
    // Plan F8 Task 8, of the last addPasses(): the light grid (empty with forward lighting) and the shadow atlases, null
    // without a tile (`opaque`: the one without the casters that transmit light). They stay valid until the next frame.
    const ClusterGrid& clusterGrid() const { return clusters_; }
    rhi::TextureHandle shadowAtlas(bool opaque) const { return opaque ? opaqueAtlas_.texture : atlas_.texture; }
    rhi::ResourceState& shadowAtlasState(bool opaque) { return opaque ? opaqueAtlas_.state : atlas_.state; }
    uint32_t lastMovedDraws() const { return motion_ ? velocity_->lastMovedDraws() : 0u; }
    FgTexture opaqueColor() const { return opaqueColor_; }
    // Plan F8 Task 10, of the last addPasses(): R8_UNORM of the render size, 1 = open; null without FrameParams::ssao.
    FgTexture ambientOcclusion() const { return ambientOcclusion_; }
    // The scene's punctual lights (Lights.h): the asset's, then added ones; the facade toggles / appends them.
    std::vector<SceneLight>& lights() { return lights_; }
    // Shadow tiles of the last frame's plan (0 without shadows; twice when a caster transmits light: atlas_ and
    // opaqueAtlas_); plan F5 Task 5: the tiles it re-rendered (the rest came from the r.Shadow.Cache cache) and the caster
    // draws over those tiles (FrameStats). Valid after the graph's execute(), as the next values.
    uint32_t lastShadowTiles() const { return lastShadowTiles_; }
    uint32_t lastShadowTilesDrawn() const { return lastShadowTilesDrawn_; }
    uint32_t lastShadowDraws() const { return lastShadowDraws_; }
    // Plan F6 Task 7: CPU milliseconds of the last frame from the draw-list split to the end of the transmission pass
    // (shadow recording and the main pass's pipelines / groups included, see FrameStats::transmissionMs; 0 when the pass
    // did not run: no transmissive draw, or the frame's graph was not executed or failed before the pass), and whether the
    // target exists.
    double lastTransmissionMs() const {
        const bool ran = transmissionPass_ && transmission_.recorded() >= transmissionStart_;
        return ran ? std::chrono::duration<double, std::milli>(transmission_.recorded() - transmissionStart_).count() : 0.0;
    }
    bool transmissionTargetAllocated() const { return transmission_.allocated(); }
    const TransmissionSettings& transmissionTargetSettings() const { return transmission_.settings(); }
    // Plan F6b Task 3: the splats drawn by the last frame and its splat preparation's CPU milliseconds (0 without a
    // splat primitive or with r.Splat.Enable = 0).
    uint32_t lastSplatsDrawn() const { return splats_ ? splats_->lastDrawn() : 0u; }
    double lastSplatMs() const { return splats_ ? splats_->lastCpuMs() : 0.0; }

    // --- animation (plan F4 Task 3) ---
    // The played animations (indices into ModelData::animations, applied in this order; the caller checks them).
    // Starts as the default set (scene::defaultAnimationSet; empty with a WriteSet, see create); a change re-poses the
    // scene on the next update().
    void setActiveAnimations(std::vector<uint32_t> active);
    const std::vector<uint32_t>& activeAnimations() const { return active_; }
    // Inside a frame, before addPasses(): when the active set is non-empty and the time / loop mode changed, or the set
    // (or the layers, plan F4 Task 7; in layered mode the time / loop mode are not used) changed, poses the scene
    // (restPose + applyAnimations or applyLayers + updatePose) and writes the dynamic buffers (Object CB,
    // joints, morph weights) with updateBuffer, then refreshes the bounds (shadow culling, light selection) and the
    // asset lights' positions. Otherwise nothing is written (static scenes keep their F3 buffers).
    // Plan F4 Task 5: also the animated materials' cbuffers and the asset lights' colour / intensity / range / cones.
    Result<void> update(double time, bool loop);
    // Plan F4 Task 5: the pose of the active set at `time` (restPose + applyAnimations), computed on demand (the scene's
    // own pose changes only in update(), inside a frame): the facade's sceneCamera before the first frame at that time.
    scene::Pose poseAt(double time, bool loop) const;
    // Plan F4 Task 7: animation layers (masks resolved by the caller). While non-empty they replace the active set and
    // the time / loop evaluation (each layer has its own time and loop mode): poseAt / update use scene::applyLayers.
    // Any call re-poses the scene on the next update(); an empty list returns to the active set.
    void setLayers(std::vector<scene::ResolvedLayer> layers);
    const std::vector<scene::ResolvedLayer>& layers() const { return layers_; }
    // Plan F16 Task 6: the pose of a running behaviour graph, used instead of the layers and the active set; null = these
    // again. `pose` must stay valid until the next call; its values are read by poseAt() and by the update() after a call
    // with another `pose` or `version`.
    void setExternalPose(const scene::Pose* pose, uint64_t version);
    // Changes when update() re-posed the scene; a rebuilt renderer continues the count (adoptState).
    uint64_t poseVersion() const { return poseVersion_; }
    // CPU milliseconds of the last update() (pose, deformation, bounds, updateBuffer); 0 when it re-posed nothing.
    double lastUpdateMs() const { return lastUpdateMs_; }

    // Plan F4 Task 4 / F5 Task 3: the deformation plan of every skinned / morphed draw (draw, then primitive order),
    // fixed at creation (r.Skin.T0MaxJoints, r.Morph.T0MaxTargets, r.Deform.ForceCpu are read then; a change of one
    // rebuilds the ModelRenderer, Renderer.cpp). The capability resolver (Capabilities.h) turns them into the
    // "skinning" / "morph targets" rows.
    std::vector<DeformPlan> deformPlans() const;
    // Plan F6 Task 2 review: the anisotropy the scene's samplers were built with (the "texture anisotropy" row).
    uint32_t samplerAnisotropy() const;
    // Plan F9 Task 8: the mip bias of the material textures in the main pass and in the motion vectors, not in the shadow
    // maps. Before the passes of a frame are added; a new value makes new samplers and bind groups. 0 at first.
    Result<void> setMipBias(float bias);
    // Plan F5 Task 3: the pipeline rebuild keeps the scene's state: the active set, the layers and the lights (asset
    // and added, with their enabled flags) of `old`; the next update() re-poses.
    // Plan F6 Task 8: the KHR_materials_variants selection is an input of create() (the draw keys, material groups,
    // shadow casters and the sheen IBL decision follow it at init); the rebuild passes the scene's current selection,
    // so a rebuild for any other reason keeps it, and adoptState does not copy it (a variant change is such a rebuild).
    void adoptState(const ModelRenderer& old);
    int variant() const { return variant_; } // -1 = the glTF default materials
    // Plan F5 Task 4: the distinct pbr permutation keys of the scene's draws, sorted (SceneInfo::permutations).
    std::vector<std::string> permutationNames() const;
    // pbr + shadow pipelines created so far, plus the shadow tile clear once made (FrameStats::pipelineCount).
    uint32_t pipelineCount() const {
        return static_cast<uint32_t>(pipelines_.size() + shadowPipelines_.size() + (tileClear_.handle ? 1 : 0));
    }
    // Every animation channel's target (scene::channelTargets), resolved once at creation.
    const scene::ChannelTargets& channelTargets() const { return targets_; }

private:
    using Resource = std::variant<rhi::BufferBinding, rhi::TextureHandle, rhi::SamplerHandle>;
    struct Frame; // what the callbacks of one frame's passes share
    struct Pipeline {
        rhi::PipelineHandle handle;
        std::vector<rhi::BindGroupLayout> layouts;
        const rhi::BindGroupLayout* layout(uint32_t space) const;
    };
    struct Permutation { // shader pair of one TIER / SKIN / MORPH combination
        rhi::ShaderHandle vs, ps;
        std::vector<rhi::BindGroupLayout> layouts;
    };
    // Plan F6 Task 3: the pbr FeatureGroup bits (SKIN / MORPH / UNLIT, later LAYER / TRANS) instead of skin / morph.
    // Plan F6 Task 7: + the colour format (the transmission target is RGBA8_UNORM, a swapchain may be BGRA8_SRGB).
    using PipelineKey = std::tuple<uint8_t, rhi::CullMode, rhi::FrontFace, bool, rhi::PrimitiveTopology, rhi::Format>;

    ModelRenderer(rhi::IDevice& d, const asset::ModelData& m, scene::SceneInstance& s)
        : dev_(d), model_(m), scene_(s) {}
    Result<void> init(const std::filesystem::path& shaderDir, std::vector<asset::Diagnostic>& diags,
                      const interactivity::WriteSet* writes);
    Result<void> makeIbl(const EnvironmentDesc& environment);
    void releaseIbl();
    // Plan F6 Task 5: some draw of the scene uses a LAYER key (the sheen IBL is built only then).
    bool hasKey(uint8_t groups) const; // a draw has one of these FeatureGroup bits
    Result<void> makeDrawResources(const interactivity::WriteSet* writes);
    // Per-draw buffer contents (makeDrawResources and update share them).
    ObjectCB objectData(uint32_t draw, const GpuPrimitive& g) const;
    std::vector<float> jointData(uint32_t draw) const;
    std::vector<float> weightData(uint32_t draw, const GpuPrimitive& g) const;
    MaterialCB materialData(int material) const; // GpuModel constants + the pose's factors (plan F4 Task 5)
    // Plan F6 Task 5: GpuModel's MaterialExtCB + the pose's extension values (clamped to their schema ranges, warned
    // once per material and property) and extension texture transforms.
    MaterialExtCB materialExtData(int material) const;
    void reportPointers(std::vector<asset::Diagnostic>& diags); // KHR_animation_pointer warnings / info
    void refreshBounds(); // drawSpheres_ / sceneBounds_ from the current draw worlds and animated bounds
    void planDeformation(); // deform plans of every draw
    std::vector<PbrVertex> cpuVertexData(uint32_t draw, uint32_t primitive) const; // CpuDeform.h
    Result<void> writeCpuVertices(uint32_t draw, uint32_t primitive, bool create);
    PreviousPose currentPose(uint32_t draw, uint32_t primitive); // plan F8 Task 4: before update() changes it
    Result<void> addMotion(FrameGraph& graph, const std::shared_ptr<Frame>& frame, FgTexture depth);
    VelocityDraw velocityDraw(const DrawItem& item) const;
    // Plan F5 Task 4: the draw's permutation key (its flags come from DrawResources::key = permutationFor in addPasses()).
    // Plan F6 Task 3: every group bit (UNLIT too); shadowKeyOf keeps SKIN / MORPH only (the shadow shader's axes).
    PermutationKey keyOf(const DrawItem& item) const;
    PermutationKey shadowKeyOf(const DrawItem& item) const;
    Result<const Permutation*> permutation(const PermutationKey& key);
    static PipelineKey pipelineKey(const DrawItem& item, rhi::Format color);
    Result<const Pipeline*> pipeline(const DrawItem& item, rhi::Format color);
    // Plan F6 Task 7: the draw is transmissive (TRANS group kept and the material's kExtTransmission bit).
    static bool transmissive(const DrawItem& item);
    Result<rhi::BindGroupHandle> group(const Pipeline& p, uint32_t space, const std::map<std::string, Resource>& res);
    using MaterialGroups = std::map<std::tuple<int, uint8_t>, rhi::BindGroupHandle>; // material, key groups
    using DrawGroups = std::map<std::tuple<uint32_t, uint32_t, bool, bool>, rhi::BindGroupHandle>;
    Result<rhi::BindGroupHandle> materialGroup(const Pipeline& p, const DrawItem& item, MaterialGroups& cache);
    Result<rhi::BindGroupHandle> drawGroup(const Pipeline& p, const DrawItem& item, DrawGroups& cache);
    std::map<std::string, Resource> drawResources(const DrawItem& item) const; // of space 3
    // Plan F8 Task 7: space 3 of an instanced draw; made for this frame, because `buffers` are.
    Result<rhi::BindGroupHandle> instancedGroup(const Pipeline& p, const DrawItem& item, const InstanceBuffers& buffers,
                                                Frame& frame);
    // A value for draws that differ in nothing but their matrices: `item` and what else the pass takes from the first draw
    // of a batch. Not `batchable`: a value of its own.
    struct BatchIds {
        using Key = std::tuple<const GpuPrimitive*, uint32_t, bool, uint8_t, size_t, uint32_t>;
        std::map<Key, uint64_t> ids;
        uint64_t next = 0;
    };
    uint64_t batchKey(BatchIds& ids, const DrawItem& item, bool batchable, bool front, uint8_t groups, size_t lights) const;
    rhi::VertexLayout vertexLayout(const DrawItem& item) const;
    Result<const Permutation*> shadowPermutation(const PermutationKey& key);
    // `asDrawn`: culls what pipeline() culls (the depth prepass, plan F8 Task 10); else nothing.
    Result<const Pipeline*> shadowPipeline(const DrawItem& item, bool asDrawn = false);
    // Plan F8 Task 10: the depth of the opaque and MASK draws with `frameCb`, and the occlusion made from it. Null without
    // such a draw.
    Result<FgTexture> addAmbientOcclusion(FrameGraph& graph, const std::shared_ptr<Frame>& frame, const rhi::BufferBinding& frameCb);
    struct PreparedDraw { // a draw of the main pass or the transmission copy
        const Pipeline* pipeline;
        rhi::BindGroupHandle frame, lights, material, draw;
        const DrawItem* item;
    };
    struct AtlasPass; // of a Frame, one per shadow atlas
    // The draw lets punctual light through: the TRANS group kept and KHR_materials_transmission or _diffuse_transmission on
    // with a factor above 0 (the posed one when it is animated). A factor texture is not looked at.
    bool transmitsLight(const DrawItem& item) const;
    // Makes the atlas and imports it; adds the depth-only pass of `frame.plan` into it unless every tile is still there.
    // Plan F5 Task 5: `cache` = r.Shadow.Cache (only tiles whose TileKey changed are cleared and redrawn).
    // `opaqueOnly`: opaqueAtlas_ instead of atlas_, without the casters that transmit light (transmitsLight).
    Result<FgTexture> addShadowPass(FrameGraph& graph, const std::shared_ptr<Frame>& frame, bool cache, bool opaqueOnly);
    // `batchOf`: a value per caster, equal for neighbours that can share a draw.
    Result<void> shadowTileDraws(Frame& frame, AtlasPass& pass, std::span<const uint64_t> batchOf, InstanceBuffers& buffers);
    // Plan F8 Task 8: merges the casters of `items` on the first call; makes the pipeline of the merged draws.
    Result<void> makeMergedCasters(const std::vector<DrawItem>& items);
    // The place of a caster in merged_; empty: it is not in there, has moved or is no rigid OPAQUE one now.
    std::optional<uint32_t> mergedPlace(const DrawItem& item) const;
    void drawShadowTile(rhi::ICommandList& cmd, const ShadowTile& tile, const AtlasPass& pass, size_t t);
    Result<void> drawBackground(rhi::ICommandList& cmd, const Frame& frame, BackgroundPass& pass);
    void drawPrepared(rhi::ICommandList& cmd, std::span<const PreparedDraw> items) const;
    void drawGeometry(rhi::ICommandList& cmd, const DrawItem& item) const;
    Result<const Pipeline*> tileClearPipeline(); // plan F5 Task 5: shaders/shadow/tile_clear.hlsl
    template <class H>
    H keep(H h) {
        owned_.push_back(h);
        return h;
    }

    rhi::IDevice& dev_;
    const asset::ModelData& model_;
    scene::SceneInstance& scene_;
    std::filesystem::path shaderDir_;
    rhi::Format colorFormat_ = rhi::Format::RGBA8_UNORM;
    int variant_ = -1; // plan F6 Task 8: the KHR_materials_variants selection of this instance
    std::string tier_;
    int tierIndex_ = 0; // plan F5 Task 4: 0 / 1 / 2 (Vulkan 2; D3D11 by DeviceCaps::tier), the PermutationKey tier
    bool vertexStorage_ = false;  // plan F10 Task 13 (DeviceLimits.h): GPU deformation, instancing, merged casters
    bool clusterStorage_ = false; // clustered lighting
    std::unique_ptr<GpuModel> gpu_;
    std::vector<rhi::Handle> owned_;
    InstanceBuffers mainInstances_, shadowInstances_, opaqueShadowInstances_; // plan F8 Task 7
    std::map<uint8_t, Permutation> permutations_; // by FeatureGroup bits (plan F6 Task 3)
    std::map<PipelineKey, Pipeline> pipelines_;
    // Plan F10 Task 16: for the progress of a frame that makes pipelines. The function is set while a frame prepares its draws.
    std::function<size_t()> missingPipelines_;
    size_t programsDone_ = 0, programsTotal_ = 0;
    BackgroundPass background_;
    BackgroundPass hdrBackground_; // plan F8 Task 3: into RGBA16_FLOAT, made on the first frame with linearOutput
    bool hdrBackgroundReady_ = false;
    // Plan F6 Task 7: the transmission pass and its RGBA8_UNORM background pipeline (made on the first transmissive frame).
    TransmissionPass transmission_;
    BackgroundPass transmissionBackground_;
    bool transmissionBackgroundReady_ = false;
    FgTexture sceneDepth_;
    // Plan F8 Task 4.
    std::unique_ptr<VelocityPass> velocity_; // made by the first enableMotion(true)
    bool motion_ = false;
    bool historyReset_ = true; // the next frame has no previous one
    uint64_t historyFrame_ = 0;
    scene::Mat4 prevViewProj_; // of the last frame, unjittered
    FgTexture motionTexture_, opaqueColor_, ambientOcclusion_;
    std::unique_ptr<SsaoPass> ssao_; // made by the first frame with it
    bool motionReset_ = true;
    bool transmissionPass_ = false; // of the last frame
    std::chrono::steady_clock::time_point transmissionStart_;
    std::unique_ptr<SplatRenderer> splats_; // plan F6b Task 3: null without a splat primitive (or r.Splat.Enable = 0)
    EnvironmentDesc environment_;
    std::vector<rhi::Handle> iblOwned_;              // IBL textures / samplers (released on setEnvironment)
    std::map<std::string, Resource> frameResources_; // IBL textures / samplers
    InstantiateStats createStats_;
    uint32_t specularMips_ = 0;                      // u_MipCount
    // Plan F8 Task 9: of environment_. The asset's light has them from the start, else the first frame that wants them does it.
    std::optional<ShIrradiance> shIrradiance_;
    // Per node-primitive resources: Object cbuffer, joints (storage or T0 cbuffer), morph weights (storage).
    struct DrawResources {
        rhi::BufferHandle object, joints, morphWeights;
        // Plan F4 Task 3: `dynamic` buffers, rewritten by update(): an animation of the model can change their contents.
        bool objectDynamic = false, jointsDynamic = false, weightsDynamic = false;
        // Plan F4 Task 4: the deformation path; Cpu = a per-draw stream-0 vertex buffer written by CpuDeform.h
        // (dynamic when an animation moves its joints / weights), drawn with the SKIN0 MORPH0 pipeline.
        DeformPlan plan;
        PermutationKey key; // plan F5 Task 4: permutationFor(tier, plan, skinned, morphed, material bits), the draw's
                            // pbr key (the shadow key: its SKIN / MORPH bits)
        rhi::BufferHandle cpuVertices;
        bool cpuDynamic = false;
        std::vector<PbrVertex> cpuData; // plan F8 Task 4: what cpuVertices holds; empty = not kept (motion off)
        bool animatedBounds = false; // skinned / morphed: `bounds` give the current box (Deform.h)
        PrimitiveBounds bounds;
        uint64_t poseVersion = 0; // plan F5 Task 5: poseVersion_ of the last update() that rewrote a dynamic buffer
    };
    bool forceCpu_ = false;
    std::vector<uint32_t> active_;     // played animations
    std::vector<scene::ResolvedLayer> layers_; // plan F4 Task 7: non-empty = layered mode
    const scene::Pose* externalPose_ = nullptr; // plan F16 Task 6: setExternalPose
    uint64_t externalVersion_ = 0;
    double lastUpdateMs_ = 0.0;                 // plan F4 Task 7: FrameStats::animationCpuMs
    scene::ChannelTargets targets_;    // every channel's target, resolved once in init() (Task 5 review)
    scene::Pose pose_;                 // the current pose (plan F4 Task 5: material / light values of the frame)
    // Plan F4 Task 5: per-scene-instance `dynamic` Material cbuffers of the materials an animation targets (the shared
    // GpuModel stays immutable); bound instead of GpuMaterial::cbuffer by materialGroup.
    std::map<int, rhi::BufferHandle> materialBuffers_;
    std::map<int, rhi::BufferHandle> materialExtBuffers_; // plan F6 Task 5: animated MaterialExt copies
    bool poseDirty_ = false;           // the active set changed since the last pose
    double posedTime_ = 0.0;           // time / loop mode of the current pose (instantiate: t = 0, loop)
    bool posedLoop_ = true;
    std::map<std::pair<uint32_t, uint32_t>, DrawResources> drawRes_;
    MaterialGroups materialGroups_;
    DrawGroups drawGroups_;
    // Punctual lights and shadows (plan F3 Task 7).
    std::vector<SceneLight> lights_;
    uint32_t tierMaxLights_ = kMaxLightsT12;
    std::map<std::pair<uint32_t, uint32_t>, std::pair<scene::Vec3, float>> drawSpheres_; // world bounding spheres
    ShadowSceneBounds sceneBounds_;
    std::map<uint8_t, Permutation> shadowPermutations_; // by FeatureGroup bits
    using ShadowPipelineKey = std::tuple<uint8_t, rhi::PrimitiveTopology, rhi::CullMode, rhi::FrontFace>;
    std::map<ShadowPipelineKey, Pipeline> shadowPipelines_;
    MaterialGroups shadowMaterialGroups_;
    DrawGroups shadowDrawGroups_;
    // Plan F8 Task 8 (r.Shadow.MergeCasters)
    MergedCasters merged_;
    bool mergedMade_ = false;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> mergedPlaces_; // draw, primitive
    Pipeline mergedPipeline_;
    rhi::BindGroupHandle mergedGroup_; // space 3
    // Plan F8 Task 8 (r.Lighting.Clustered)
    ClusterGrid clusters_;
    GrowingBuffer clusterLights_, clusterCells_, clusterIndices_;
    bool clusterLimitWarned_ = false;
    rhi::TextureHandle noShadowTexture_; // 1 x 1 white, bound when no tile is drawn and without ambient occlusion
    rhi::SamplerHandle shadowSampler_;   // nearest, clamp
    // Plan F5 Task 5 (r.Shadow.Cache): the key of every tile drawn into the atlas by the last shadow pass (index =
    // tile index). Two keys are equal when the tile would render the same depth: its light view-projection, its rect
    // and its casters (draw, primitive, world matrix, pose version of the draw's dynamic buffers and of its animated
    // material), compared exactly.
    struct TileKey {
        struct CasterKey {
            uint32_t draw = 0, primitive = 0;
            std::array<float, 16> world{};
            uint64_t version = 0, materialVersion = 0;
            bool operator==(const CasterKey&) const = default;
        };
        std::array<float, 16> viewProj{};
        std::array<float, 4> rect{};
        std::vector<CasterKey> casters;
        bool operator==(const TileKey&) const = default;
    };
    struct ShadowAtlas {
        rhi::TextureHandle texture;
        uint32_t size = 0;
        rhi::ResourceState state = rhi::ResourceState::Undefined; // of the graph's import
        std::vector<TileKey> keys;
    };
    ShadowAtlas atlas_; // every caster
    // The same tiles without the casters that transmit light: the visibility of the light that passes through a
    // KHR_materials_transmission / diffuse_transmission object, which its own front faces would shadow in atlas_. Made and
    // drawn only in frames that have such a caster; otherwise the shader reads atlas_ for both.
    ShadowAtlas opaqueAtlas_;
    uint64_t poseVersion_ = 0;                  // incremented by every update() that re-poses
    std::map<int, uint64_t> materialVersions_;  // material index -> poseVersion_ of its last animated rewrite
    Pipeline tileClear_;                        // created on the first partial shadow pass
    bool pointBudgetLogged_ = false;            // the r.Shadow.MaxPointLights line, once per renderer
    // Plan F6 Task 3 review: per material, the kClamped* bits already warned (materialData(), once per property).
    mutable std::vector<uint32_t> extClampWarned_;
    mutable std::vector<uint32_t> extValueClampWarned_; // plan F6 Task 5: per material, extPointerProperties bits
    uint32_t lastShadowTiles_ = 0;
    uint32_t lastShadowTilesDrawn_ = 0;
    uint32_t lastShadowDraws_ = 0;
    bool truncatedWarned_ = false;
    bool maxLightsWarned_ = false;
    uint32_t width_ = 0, height_ = 0;
    bool pointsWarned_ = false;
};

} // namespace eng::renderer
