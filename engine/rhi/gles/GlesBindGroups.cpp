// OpenGL ES bind groups (plan F10 Tasks 7 and 8). GL has no such object: a draw or a dispatch binds the buffer ranges, textures
// and samplers that differ from what is bound.
#include "GlesCommon.h"

#include "core/Assert.h"

#include <algorithm>
#include <format>

namespace eng::rhi::gles {

namespace {

const char* stagesText(const BindGroupLayoutEntry& e) {
    return e.stages[kStageCompute].used     ? "compute"
           : !e.stages[kStageFragment].used ? "vertex"
           : !e.stages[kStageVertex].used   ? "pixel"
                                            : "vertex and pixel";
}

bool sameStages(const BindGroupLayoutEntry& a, const BindGroupLayoutEntry& b) {
    return std::equal(std::begin(a.stages), std::end(a.stages), std::begin(b.stages),
                      [](const StageBinding& x, const StageBinding& y) { return x.used == y.used; });
}

// Empty if `group` can be bound where the pipeline expects `pipe`; otherwise the first difference (the texts of the other
// backends).
std::string layoutDifference(const BindGroupLayout& pipe, const BindGroupLayout& group) {
    const auto& a = pipe.entries;
    const auto& b = group.entries;
    if (a.size() != b.size()) {
        return std::format("{} resources in the group, {} in the pipeline", b.size(), a.size());
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].name != b[i].name || a[i].kind != b[i].kind || a[i].index != b[i].index) {
            return std::format("group has {} ({}), pipeline has {} ({})", b[i].name, bindingKindName(b[i].kind), a[i].name,
                               bindingKindName(a[i].kind));
        }
        if (!sameStages(a[i], b[i])) {
            return std::format("{} stages: group {}, pipeline {}", a[i].name, stagesText(b[i]), stagesText(a[i]));
        }
        if (b[i].sizeBytes < a[i].sizeBytes) { // createBindGroup checked the buffer for the group's size only
            return std::format("{} is {} bytes in the group, {} in the pipeline", a[i].name, b[i].sizeBytes, a[i].sizeBytes);
        }
    }
    return {};
}

} // namespace

std::shared_ptr<const BindGroupLayout> GlesDevice::internLayout(BindGroupLayout&& layout) {
    const auto it = std::ranges::find_if(layouts_, [&](const auto& l) {
        return l->space == layout.space &&
               std::ranges::equal(l->entries, layout.entries, [](const BindGroupLayoutEntry& a, const BindGroupLayoutEntry& b) {
                   return a.name == b.name && a.kind == b.kind && a.index == b.index && a.sizeBytes == b.sizeBytes &&
                          sameStages(a, b);
               });
    });
    return it != layouts_.end() ? *it : layouts_.emplace_back(std::make_shared<const BindGroupLayout>(std::move(layout)));
}

Result<BindGroupHandle> GlesDevice::createBindGroup(const BindGroupDesc& desc) {
    const auto* p = pipelines_.tryGet(desc.pipeline.id);
    if (!p) {
        return std::unexpected(Error{kExitUsage, "gles: createBindGroup with an invalid pipeline handle"});
    }
    const auto layout = desc.space < kMaxSpaces ? (*p)->layouts[desc.space] : nullptr;
    auto match = matchBindGroupEntries(layout ? *layout : BindGroupLayout{desc.space, {}}, desc);
    if (!match) {
        return std::unexpected(match.error());
    }
    if (!layout) {
        return std::unexpected(
            Error{kExitUsage, std::format("bind group space {}: the pipeline has no resources in this space", desc.space)});
    }
    BindGroup g{layout, {}};
    for (size_t i = 0; i < layout->entries.size(); ++i) {
        const BindGroupLayoutEntry& e = layout->entries[i];
        const auto fail = [&](const std::string& what) {
            return std::unexpected(Error{kExitUsage, std::format("bind group space {} entry {}: {}", desc.space, e.name, what)});
        };
        const auto& res = desc.entries[(*match)[i]].resource;
        if (const auto* bb = std::get_if<BufferBinding>(&res)) {
            const auto* b = buffers_.tryGet(bb->buffer.id);
            const bool uniform = e.kind == BindingKind::UniformBuffer;
            if (!b || !any((*b)->usage, uniform ? BufferUsage::Uniform : BufferUsage::Storage)) {
                return fail(std::format("invalid buffer or buffer without {} usage", bindingKindName(e.kind)));
            }
            if (e.kind == BindingKind::StorageBufferRW && ((*b)->dynamic || (*b)->hostVisible)) {
                return fail("a dynamic or host-visible buffer is not compute-writable");
            }
            if (bb->offset >= (*b)->size || bb->offset % kOffsetAlignment != 0) {
                return fail(std::format("offset {} not aligned to {} or past the buffer", bb->offset, kOffsetAlignment));
            }
            if (uniform && bb->offset + e.sizeBytes > (*b)->allocBytes) {
                return fail(std::format("the shader reads {} bytes at offset {} of a {}-byte buffer", e.sizeBytes, bb->offset,
                                        (*b)->size));
            }
        } else if (const auto* th = std::get_if<TextureHandle>(&res)) {
            const auto* t = textures_.tryGet(th->id);
            if (!t || !any((*t)->desc.usage, TextureUsage::Sampled)) {
                return fail("invalid texture or texture without Sampled usage");
            }
        } else if (!samplers_.tryGet(std::get<SamplerHandle>(res).id)) {
            return fail("invalid sampler");
        }
        g.resources.push_back(res);
    }
    return BindGroupHandle{bindGroups_.add(std::move(g))};
}

void GlesCommandList::setBindGroup(uint32_t space, BindGroupHandle handle) {
    const BindGroup* g = dev_.bindGroups().get(handle.id);
    if (!g) {
        return;
    }
    ENG_ASSERT_MSG(g->layout->space == space, "setBindGroup: the group was created for another space");
    if (!pipeline_) {
        dev_.reportValidation(std::format("bind group space {} bound without a pipeline (setPipeline first); bind skipped", space));
        return;
    }
    const auto& expected = pipeline_->layouts[space];
    const std::string diff = !expected               ? std::string("the pipeline has no resources in this space")
                             : expected == g->layout ? std::string()
                                                     : layoutDifference(*expected, *g->layout);
    if (!diff.empty()) {
        dev_.reportValidation(std::format("bind group space {} layout does not match pipeline ({}); bind skipped", space, diff));
        return;
    }
    BoundGroup& bound = (pipeline_->compute ? computeGroups_ : groups_)[space];
    bound.layout = g->layout;
    bound.resources.clear();
    for (size_t i = 0; i < g->resources.size(); ++i) {
        const auto& r = g->resources[i];
        bool alive = false;
        if (const auto* bb = std::get_if<BufferBinding>(&r)) {
            if (const auto* b = dev_.buffers().tryGet(bb->buffer.id)) {
                bound.resources.emplace_back(BoundBuffer{*b, bb->offset, bb->size});
                alive = true;
            }
        } else if (const auto* th = std::get_if<TextureHandle>(&r)) {
            if (const auto* t = dev_.textures().tryGet(th->id)) {
                bound.resources.emplace_back(*t);
                alive = true;
            }
        } else if (const auto* s = dev_.samplers().tryGet(std::get<SamplerHandle>(r).id)) {
            bound.resources.emplace_back(*s);
            alive = true;
        }
        if (!alive) {
            const BindGroupLayoutEntry& e = g->layout->entries[i];
            dev_.reportValidation(std::format("bind group space {}: the {} {} was destroyed; bind skipped", space,
                                              bindingKindName(e.kind), e.name));
            bound = {};
            break;
        }
    }
    groupsStale_ = true;
}

bool GlesCommandList::applyBindGroups(const Pipeline& p) {
    for (uint32_t space = 0; space < kMaxSpaces; ++space) {
        const auto& expected = p.layouts[space];
        const BoundGroup& g = groups_[space];
        if (!expected || g.layout == expected) {
            continue;
        }
        // A group stays bound for the next pipeline when that has the same layout.
        const std::string diff = g.layout ? layoutDifference(*expected, *g.layout) : "none";
        if (!diff.empty()) {
            dev_.reportValidation(
                std::format("draw: bind group space {} is not set for this pipeline ({}); draw skipped", space, diff));
            return false;
        }
    }
    return bindResources(p, groups_, "draw");
}

bool GlesCommandList::bindResources(const Pipeline& p, const BoundGroups& groups, const char* call) {
    const auto resource = [&](const Pipeline::Entry& e) -> const auto& { return groups[e.space].resources[e.index]; };
    for (const Pipeline::Unit& u : p.units) {
        const Texture& t = *std::get<std::shared_ptr<const Texture>>(resource(u.texture));
        const std::string& name = p.layouts[u.texture.space]->entries[u.texture.index].name;
        if (std::ranges::any_of(attachments_, [&](const auto& a) { return a.get() == &t; })) {
            dev_.reportValidation(
                std::format("{}: the texture {} is an attachment of the open pass; {} skipped", call, name, call));
            return false;
        }
        GLuint sampler = 0; // the texture's own state: nearest
        if (u.sampler) {
            const Sampler& s = *std::get<std::shared_ptr<const Sampler>>(resource(*u.sampler));
            // One level needs no filter between levels, and then the format may be one that cannot be filtered.
            sampler = s.oneLevel && t.desc.mipLevels == 1 ? s.oneLevel : s.name;
            if (!t.filterable && (s.linear || (s.linearMips && t.desc.mipLevels > 1))) {
                dev_.reportValidation(std::format("{}: the texture {} ({}) cannot be filtered on this device, its sampler is "
                                                  "linear; {} skipped",
                                                  call, name, toString(t.desc.format), call));
                return false;
            }
        }
        dev_.state().texture(u.unit, t.target, t.name);
        dev_.state().sampler(u.unit, sampler);
    }
    for (const Pipeline::Block& b : p.blocks) {
        const BoundBuffer& r = std::get<BoundBuffer>(resource(b.buffer));
        const uint32_t reads = p.layouts[b.buffer.space]->entries[b.buffer.index].sizeBytes;
        const uint64_t size =
            std::min(alignUp(std::max<uint64_t>(r.size, reads), kOffsetAlignment), r.buffer->allocBytes - r.offset);
        dev_.state().uniformBuffer(b.binding, r.buffer->name(), r.offset, size);
    }
    for (const Pipeline::Block& b : p.storage) {
        const BoundBuffer& r = std::get<BoundBuffer>(resource(b.buffer));
        const uint64_t rest = r.buffer->allocBytes - r.offset;
        dev_.state().storageBuffer(b.binding, r.buffer->name(), r.offset, r.size ? std::min(alignUp(r.size, 4), rest) : rest);
    }
    return true;
}

} // namespace eng::rhi::gles
