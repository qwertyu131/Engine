#pragma once
// Frame graph (plan F8 Task 2): the passes of one frame with the textures they use. execute() leaves out passes that feed
// nothing, creates the transient textures, derives the barriers and store ops, and records the passes in declaration order.
// It knows only the RHI.
//
//   FrameGraph graph(device, pool);
//   const FgTexture target = graph.import("target", handle, &state, ResourceState::CopySrc);
//   const FgTexture depth = graph.create("depth", desc);
//   graph.raster("main", [=](FgContext& c) -> Result<void> { ...c.cmd().draw(...); return {}; })
//       .color(target, FgLoad::Clear).depth(depth, FgLoad::Clear);
//   Result<void> r = graph.execute(cmd);
//   pool.endFrame();
//
// A callback runs inside execute(), after the function that declared the pass has returned: whatever it captures by
// reference must live until then. A pass is declared completely before the next one starts.
//
// Rules:
//   - no reordering;
//   - a pass is left out when it writes no imported texture, has no sideEffect(), and nothing later reads what it writes
//     (a Clear or DontCare load does not read);
//   - one barrier batch per pass, before it. No barrier when the state stays, except at a texture's first use in the graph
//     when that is a write: the last frame may still write it (two frames are in flight);
//   - an attachment is stored when a later pass uses it or it is imported;
//   - errors of the declarations are Error{4}, found before anything is recorded: a transient texture is read (or loaded)
//     that no pass wrote, one texture is attachment and input of a pass, a null texture, a raster pass without attachment;
//   - buffers are not tracked: a raw pass that writes buffers records their barriers itself. The same holds for two render
//     passes of one raw pass that write the same attachment.
#include "rhi/Rhi.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace eng::renderer {

struct FgTexture { // of the graph that returned it, until its execute()
    uint32_t index = UINT32_MAX;
    explicit operator bool() const { return index != UINT32_MAX; }
};

// Compute*: the textures of an upscaler SDK (rhi/Foreign.h). ComputeWrite is a write.
enum class FgAccess : uint8_t { Color, Depth, Sampled, CopySrc, CopyDst, ComputeRead, ComputeWrite };
enum class FgLoad : uint8_t { Load, Clear, DontCare };
struct FgSize {
    uint32_t width = 0, height = 0;
    bool operator==(const FgSize&) const = default;
};

class FrameGraph;

class FgPassBuilder { // valid until the next pass is declared
public:
    FgPassBuilder& color(FgTexture t, FgLoad load, std::array<float, 4> clear = {});
    FgPassBuilder& depth(FgTexture t, FgLoad load, float clear = 1.0f);
    FgPassBuilder& read(FgTexture t);                 // Sampled
    FgPassBuilder& use(FgTexture t, FgAccess access); // raw passes: the state the pass finds the texture in
    // Raw passes that change the state of a texture they use() (generateMips): the state the next pass finds. Not applied
    // when the callback fails.
    FgPassBuilder& leaves(FgTexture t, rhi::ResourceState after);
    FgPassBuilder& sideEffect(); // never left out

private:
    friend class FrameGraph;
    explicit FgPassBuilder(FrameGraph& graph) : graph_(graph) {}
    FrameGraph& graph_;
};

class FgContext { // for the duration of a callback
public:
    rhi::ICommandList& cmd() const { return cmd_; }
    rhi::TextureHandle texture(FgTexture t) const; // one that the pass declared
    FgSize size(FgTexture t) const;                // an imported texture: the size given to import()

private:
    friend class FrameGraph;
    FgContext(rhi::ICommandList& cmd, const FrameGraph& graph) : cmd_(cmd), graph_(graph) {}
    rhi::ICommandList& cmd_;
    const FrameGraph& graph_;
};
using FgExecute = std::function<Result<void>(FgContext&)>;

// Transient textures by description (without the name). A texture unused for 8 frames is destroyed (deferred by the device).
class TransientPool {
public:
    explicit TransientPool(rhi::IDevice& device) : device_(device) {}
    ~TransientPool() { clear(); }
    TransientPool(const TransientPool&) = delete;
    TransientPool& operator=(const TransientPool&) = delete;

    Result<rhi::TextureHandle> acquire(const rhi::TextureDesc& desc); // the caller's until endFrame()
    void endFrame();
    void clear();
    uint32_t textureCount() const { return static_cast<uint32_t>(textures_.size()); }

private:
    friend class FrameGraph;
    struct Entry {
        rhi::TextureDesc desc;
        rhi::TextureHandle texture;
        rhi::ResourceState state = rhi::ResourceState::Undefined; // kept by the graph
        uint32_t idleFrames = 0;
        bool used = false;
    };
    Result<Entry*> take(const rhi::TextureDesc& desc); // valid until endFrame()

    rhi::IDevice& device_;
    std::vector<std::unique_ptr<Entry>> textures_;
};

class FrameGraph {
public:
    FrameGraph(rhi::IDevice& /*device*/, TransientPool& pool) : pool_(pool) {}
    FrameGraph(const FrameGraph&) = delete;
    FrameGraph& operator=(const FrameGraph&) = delete;

    // `state` is the tracked state of the owner: read by execute(), written as the passes are recorded. After an error it
    // is the state the recorded commands leave, without finalState.
    FgTexture import(std::string_view name, rhi::TextureHandle texture, rhi::ResourceState* state,
                     std::optional<rhi::ResourceState> finalState = std::nullopt, FgSize size = {});
    FgTexture create(std::string_view name, const rhi::TextureDesc& desc);
    // Raster: the graph begins and ends one render pass with the declared attachments (the callback sets the viewport).
    FgPassBuilder raster(std::string_view name, FgExecute execute);
    // Raw: the callback records its own render passes, dispatches and copies.
    FgPassBuilder raw(std::string_view name, FgExecute execute);
    std::vector<std::string> passNames() const; // the passes added so far, in order; for tests
    // Outside a render pass. The graph is empty afterwards, also after an error: its callbacks are destroyed.
    Result<void> execute(rhi::ICommandList& cmd);
    struct Stats {
        uint32_t passes = 0, culled = 0, barriers = 0, transients = 0; // recorded, left out, texture barriers, pool textures
    };
    const Stats& stats() const { return stats_; } // of the last execute()

private:
    friend class FgPassBuilder;
    friend class FgContext;
    struct Texture {
        std::string name;
        rhi::TextureHandle handle;
        rhi::TextureDesc desc; // transient
        FgSize size;
        bool imported = false;
        rhi::ResourceState* state = nullptr; // the owner's or the pool's
        std::optional<rhi::ResourceState> finalState;
        bool seen = false;      // used by a recorded pass
        size_t lastPass = 0;    // the last recorded pass that uses it
    };
    struct Use {
        FgTexture texture;
        FgAccess access;
        FgLoad load = FgLoad::Load; // of an attachment of a raster pass
        std::array<float, 4> clear = {}; // depth: [0]
        std::optional<rhi::ResourceState> leaves;
    };
    struct Pass {
        std::string name;
        FgExecute execute;
        bool raster = false;
        bool sideEffect = false;
        bool culled = false;
        std::vector<Use> uses;
    };

    FgPassBuilder add(std::string_view name, FgExecute execute, bool raster);
    void use(const Use& u);
    static bool writes(const Use& u) {
        return u.access == FgAccess::Color || u.access == FgAccess::Depth || u.access == FgAccess::CopyDst ||
               u.access == FgAccess::ComputeWrite;
    }
    static bool discards(const Pass& p, const Use& u); // the earlier contents do not matter to `p`
    Result<void> check() const;
    void cull();
    Result<void> acquire();
    Result<void> record(rhi::ICommandList& cmd);
    Result<void> recordPass(rhi::ICommandList& cmd, size_t index);

    TransientPool& pool_;
    std::vector<Texture> textures_;
    std::vector<Pass> passes_;
    Stats stats_;
};

} // namespace eng::renderer
