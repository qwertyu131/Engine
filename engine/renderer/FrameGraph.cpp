// Frame graph (plan F8 Task 2). See FrameGraph.h.
#include "FrameGraph.h"

#include "core/Assert.h"

#include <algorithm>
#include <format>
#include <utility>

namespace eng::renderer {

using namespace rhi;

namespace {

constexpr uint32_t kIdleFrames = 8;

ResourceState stateOf(FgAccess a) {
    switch (a) {
    case FgAccess::Color: return ResourceState::RenderTarget;
    case FgAccess::Depth: return ResourceState::DepthWrite;
    case FgAccess::Sampled: return ResourceState::ShaderRead;
    case FgAccess::CopySrc: return ResourceState::CopySrc;
    case FgAccess::CopyDst: return ResourceState::CopyDst;
    case FgAccess::ComputeRead: return ResourceState::ComputeRead;
    case FgAccess::ComputeWrite: return ResourceState::ComputeWrite;
    }
    return ResourceState::Undefined;
}

LoadOp loadOp(FgLoad l) {
    return l == FgLoad::Clear ? LoadOp::Clear : l == FgLoad::Load ? LoadOp::Load : LoadOp::DontCare;
}

bool sameTexture(const TextureDesc& a, const TextureDesc& b) { // all but the name
    return a.width == b.width && a.height == b.height && a.mipLevels == b.mipLevels && a.arrayLayers == b.arrayLayers &&
           a.cube == b.cube && a.format == b.format && a.usage == b.usage;
}

} // namespace

// --- pool -----------------------------------------------------------------------------------------

Result<TransientPool::Entry*> TransientPool::take(const TextureDesc& desc) {
    for (const auto& e : textures_) {
        if (!e->used && sameTexture(e->desc, desc)) {
            e->used = true;
            return e.get();
        }
    }
    auto t = device_.createTexture(desc);
    if (!t) {
        return std::unexpected(t.error());
    }
    textures_.push_back(std::make_unique<Entry>(Entry{desc, *t, ResourceState::Undefined, 0, true}));
    return textures_.back().get();
}

Result<TextureHandle> TransientPool::acquire(const TextureDesc& desc) {
    auto e = take(desc);
    if (!e) {
        return std::unexpected(e.error());
    }
    return (*e)->texture;
}

void TransientPool::endFrame() {
    std::erase_if(textures_, [&](const std::unique_ptr<Entry>& e) {
        e->idleFrames = e->used ? 0 : e->idleFrames + 1;
        e->used = false;
        if (e->idleFrames < kIdleFrames) {
            return false;
        }
        device_.destroy(e->texture);
        return true;
    });
}

void TransientPool::clear() {
    for (const auto& e : textures_) {
        device_.destroy(e->texture);
    }
    textures_.clear();
}

// --- declaration ----------------------------------------------------------------------------------

FgPassBuilder& FgPassBuilder::color(FgTexture t, FgLoad load, std::array<float, 4> clear) {
    graph_.use({t, FgAccess::Color, load, clear, {}});
    return *this;
}

FgPassBuilder& FgPassBuilder::depth(FgTexture t, FgLoad load, float clear) {
    graph_.use({t, FgAccess::Depth, load, {clear}, {}});
    return *this;
}

FgPassBuilder& FgPassBuilder::read(FgTexture t) {
    return use(t, FgAccess::Sampled);
}

FgPassBuilder& FgPassBuilder::use(FgTexture t, FgAccess access) {
    graph_.use({t, access, FgLoad::Load, {}, {}});
    return *this;
}

FgPassBuilder& FgPassBuilder::leaves(FgTexture t, ResourceState after) {
    FrameGraph::Pass& p = graph_.passes_.back();
    const auto it = std::find_if(p.uses.begin(), p.uses.end(),
                                 [&](const FrameGraph::Use& u) { return u.texture.index == t.index; });
    if (it != p.uses.end()) {
        it->leaves = after;
    } else { // check() reports it
        p.uses.push_back({t, FgAccess::Sampled, FgLoad::Load, {}, ResourceState::Undefined});
    }
    return *this;
}

FgPassBuilder& FgPassBuilder::sideEffect() {
    graph_.passes_.back().sideEffect = true;
    return *this;
}

TextureHandle FgContext::texture(FgTexture t) const {
    ENG_ASSERT_MSG(t.index < graph_.textures_.size() && graph_.textures_[t.index].handle, "frame graph: texture not in use");
    return graph_.textures_[t.index].handle;
}

FgSize FgContext::size(FgTexture t) const {
    ENG_ASSERT_MSG(t.index < graph_.textures_.size(), "frame graph: null texture");
    return graph_.textures_[t.index].size;
}

FgTexture FrameGraph::import(std::string_view name, TextureHandle texture, ResourceState* state,
                             std::optional<ResourceState> finalState, FgSize size) {
    ENG_ASSERT_MSG(texture && state, "frame graph: import of a null texture");
    Texture t;
    t.name = name;
    t.handle = texture;
    t.size = size;
    t.imported = true;
    t.state = state;
    t.finalState = finalState;
    textures_.push_back(std::move(t));
    return {static_cast<uint32_t>(textures_.size() - 1)};
}

FgTexture FrameGraph::create(std::string_view name, const TextureDesc& desc) {
    Texture t;
    t.name = name;
    t.desc = desc;
    t.desc.debugName = name;
    t.size = {desc.width, desc.height};
    textures_.push_back(std::move(t));
    return {static_cast<uint32_t>(textures_.size() - 1)};
}

FgPassBuilder FrameGraph::raster(std::string_view name, FgExecute execute) {
    return add(name, std::move(execute), true);
}

FgPassBuilder FrameGraph::raw(std::string_view name, FgExecute execute) {
    return add(name, std::move(execute), false);
}

FgPassBuilder FrameGraph::add(std::string_view name, FgExecute execute, bool raster) {
    Pass p;
    p.name = name;
    p.execute = std::move(execute);
    p.raster = raster;
    passes_.push_back(std::move(p));
    return FgPassBuilder(*this);
}

void FrameGraph::use(const Use& u) {
    std::vector<Use>& uses = passes_.back().uses;
    for (const Use& o : uses) {
        if (o.texture.index == u.texture.index && o.access == u.access) {
            return;
        }
    }
    uses.push_back(u);
}

// --- execute --------------------------------------------------------------------------------------

bool FrameGraph::discards(const Pass& p, const Use& u) {
    return p.raster && (u.access == FgAccess::Color || u.access == FgAccess::Depth) && u.load != FgLoad::Load;
}

Result<void> FrameGraph::check() const {
    const auto error = [](std::string text) { return std::unexpected(Error{kExitValidation, "frame graph: " + std::move(text)}); };
    std::vector<bool> written(textures_.size(), false);
    for (const Pass& p : passes_) {
        bool attachment = false;
        for (const Use& u : p.uses) {
            if (u.texture.index >= textures_.size()) {
                return error(std::format("pass '{}' uses a null texture", p.name));
            }
        }
        for (const Use& u : p.uses) {
            const Texture& t = textures_[u.texture.index];
            if (u.leaves == ResourceState::Undefined) {
                return error(std::format("pass '{}': leaves() of texture '{}' without use()", p.name, t.name));
            }
            for (const Use& o : p.uses) {
                if (o.texture.index == u.texture.index && o.access != u.access) {
                    return error(std::format("pass '{}' uses texture '{}' as attachment and input", p.name, t.name));
                }
            }
            // A raw pass may clear what it writes: only its reads need a writer.
            const bool reads = !writes(u) || (p.raster && !discards(p, u));
            if (reads && !t.imported && !written[u.texture.index]) {
                return error(std::format("pass '{}' reads texture '{}' that no pass wrote", p.name, t.name));
            }
            attachment = attachment || u.access == FgAccess::Color || u.access == FgAccess::Depth;
        }
        if (p.raster && !attachment) {
            return error(std::format("raster pass '{}' has no attachment", p.name));
        }
        for (const Use& u : p.uses) {
            written[u.texture.index] = written[u.texture.index] || writes(u);
        }
    }
    return {};
}

void FrameGraph::cull() {
    std::vector<bool> needed(textures_.size(), false); // by a later recorded pass
    for (size_t i = passes_.size(); i-- > 0;) {
        Pass& p = passes_[i];
        p.culled = !p.sideEffect && std::none_of(p.uses.begin(), p.uses.end(), [&](const Use& u) {
            return writes(u) && (textures_[u.texture.index].imported || needed[u.texture.index]);
        });
        if (p.culled) {
            ++stats_.culled;
            continue;
        }
        for (const Use& u : p.uses) {
            Texture& t = textures_[u.texture.index];
            needed[u.texture.index] = !discards(p, u);
            t.lastPass = std::max(t.lastPass, i);
            t.seen = true;
        }
    }
}

Result<void> FrameGraph::acquire() {
    for (Texture& t : textures_) {
        if (!t.imported && t.seen) {
            auto e = pool_.take(t.desc);
            if (!e) {
                return std::unexpected(e.error());
            }
            t.handle = (*e)->texture;
            t.state = &(*e)->state;
            ++stats_.transients;
        }
        t.seen = false; // from here on: used by a pass that is recorded
    }
    return {};
}

Result<void> FrameGraph::recordPass(ICommandList& cmd, size_t index) {
    Pass& p = passes_[index];
    std::vector<TextureBarrier> barriers;
    for (const Use& u : p.uses) {
        Texture& t = textures_[u.texture.index];
        const ResourceState want = stateOf(u.access);
        if (*t.state != want || (!t.seen && writes(u))) {
            barriers.push_back({t.handle, *t.state, want});
        }
        t.seen = true;
        *t.state = want;
    }
    if (!barriers.empty()) {
        cmd.barrier(barriers);
        stats_.barriers += static_cast<uint32_t>(barriers.size());
    }
    if (p.raster) {
        RenderPassDesc rp;
        for (const Use& u : p.uses) {
            const Texture& t = textures_[u.texture.index];
            const StoreOp store = t.imported || t.lastPass > index ? StoreOp::Store : StoreOp::DontCare;
            if (u.access == FgAccess::Color) {
                ColorAttachment c;
                c.texture = t.handle;
                c.load = loadOp(u.load);
                c.store = store;
                std::copy(u.clear.begin(), u.clear.end(), c.clear);
                rp.colors.push_back(c);
            } else if (u.access == FgAccess::Depth) {
                rp.depth.texture = t.handle;
                rp.depth.load = loadOp(u.load);
                rp.depth.store = store;
                rp.depth.clearDepth = u.clear[0];
            }
        }
        cmd.beginRenderPass(rp);
    }
    FgContext context(cmd, *this);
    Result<void> r = p.execute(context);
    if (p.raster) {
        cmd.endRenderPass();
    }
    for (const Use& u : p.uses) {
        if (r && u.leaves) { // a pass that failed did not get there
            *textures_[u.texture.index].state = *u.leaves;
        }
    }
    ++stats_.passes;
    return r;
}

Result<void> FrameGraph::record(ICommandList& cmd) {
    if (auto r = check(); !r) {
        return r;
    }
    cull();
    if (auto r = acquire(); !r) {
        return r;
    }
    for (size_t i = 0; i < passes_.size(); ++i) {
        if (!passes_[i].culled) {
            if (auto r = recordPass(cmd, i); !r) {
                return r;
            }
        }
    }
    std::vector<TextureBarrier> barriers;
    for (Texture& t : textures_) {
        if (t.finalState && *t.state != *t.finalState) {
            barriers.push_back({t.handle, *t.state, *t.finalState});
            *t.state = *t.finalState;
        }
    }
    if (!barriers.empty()) {
        cmd.barrier(barriers);
        stats_.barriers += static_cast<uint32_t>(barriers.size());
    }
    return {};
}

std::vector<std::string> FrameGraph::passNames() const {
    std::vector<std::string> names;
    for (const Pass& p : passes_) {
        names.push_back(p.name);
    }
    return names;
}

Result<void> FrameGraph::execute(ICommandList& cmd) {
    stats_ = {};
    Result<void> r = record(cmd);
    passes_.clear();
    textures_.clear();
    return r;
}

} // namespace eng::renderer
