// WebGPU bind groups (plan F10 Task 9). The RHI group holds handles; the API group is made for one layout object and cached by
// its contents. Uniform buffers of the spaces 0, 1 and 3 have dynamic offsets, so the transient constants of every draw share
// one API group. Space 2 has none: the default limit is 8 dynamic uniform buffers in a pipeline, and material constants are
// written once.
#include "WgpuCommon.h"

#include "core/Assert.h"

#include <algorithm>
#include <format>

namespace eng::rhi::webgpu {

namespace {

const char* stagesText(const BindGroupLayoutEntry& e) {
    return e.stages[kStageCompute].used    ? "compute"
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
std::string layoutDifference(const Layout& pipe, const Layout& group) {
    const auto& a = pipe.desc.entries;
    const auto& b = group.desc.entries;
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

uint64_t uniformBindingSize(const BindGroupLayoutEntry& e) {
    return alignUp(std::max(1u, e.sizeBytes), 16); // the size of a WGSL uniform struct is a multiple of 16
}

} // namespace

// --- layouts ----------------------------------------------------------------------------------------

std::shared_ptr<const Layout> WebGpuDevice::internLayout(BindGroupLayout&& desc, std::vector<Layout::How>&& how) {
    const auto it = std::find_if(layouts_.begin(), layouts_.end(), [&](const auto& l) {
        return l->desc.space == desc.space && l->how == how &&
               std::equal(l->desc.entries.begin(), l->desc.entries.end(), desc.entries.begin(), desc.entries.end(),
                          [](const BindGroupLayoutEntry& a, const BindGroupLayoutEntry& b) {
                              return a.name == b.name && a.kind == b.kind && a.index == b.index &&
                                     a.sizeBytes == b.sizeBytes && sameStages(a, b);
                          });
    });
    if (it != layouts_.end()) {
        return *it;
    }
    const auto l = std::make_shared<Layout>();
    l->desc = std::move(desc);
    l->how = std::move(how);
    l->id = nextId_++;
    std::vector<WGPUBindGroupLayoutEntry> entries;
    for (size_t i = 0; i < l->desc.entries.size(); ++i) {
        const BindGroupLayoutEntry& e = l->desc.entries[i];
        WGPUBindGroupLayoutEntry n = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
        n.binding = e.index; // shaderc keeps the binding convention: @group(space) @binding(index)
        n.visibility = (e.stages[kStageVertex].used ? WGPUShaderStage_Vertex : WGPUShaderStage_None) |
                       (e.stages[kStageFragment].used ? WGPUShaderStage_Fragment : WGPUShaderStage_None) |
                       (e.stages[kStageCompute].used ? WGPUShaderStage_Compute : WGPUShaderStage_None);
        switch (e.kind) {
        case BindingKind::UniformBuffer:
            n.buffer.type = WGPUBufferBindingType_Uniform;
            n.buffer.hasDynamicOffset = l->dynamic(i);
            n.buffer.minBindingSize = uniformBindingSize(e);
            l->dynamicBuffers += l->dynamic(i) ? 1 : 0;
            break;
        case BindingKind::StorageBuffer: n.buffer.type = WGPUBufferBindingType_ReadOnlyStorage; break;
        case BindingKind::StorageBufferRW: n.buffer.type = WGPUBufferBindingType_Storage; break;
        case BindingKind::Texture:
            n.texture.sampleType = l->how[i].sample == TextureSample::Float ? WGPUTextureSampleType_Float
                                   : l->how[i].sample == TextureSample::Uint ? WGPUTextureSampleType_Uint
                                                                             : WGPUTextureSampleType_UnfilterableFloat;
            n.texture.viewDimension =
                l->how[i].dim == TextureDim::Cube ? WGPUTextureViewDimension_Cube : WGPUTextureViewDimension_2D;
            break;
        case BindingKind::Sampler:
            n.sampler.type = l->how[i].nonFiltering ? WGPUSamplerBindingType_NonFiltering : WGPUSamplerBindingType_Filtering;
            break;
        }
        entries.push_back(n);
    }
    WGPUBindGroupLayoutDescriptor ld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    ld.entryCount = entries.size();
    ld.entries = entries.data();
    l->layout = BindGroupLayoutRef(wgpuDeviceCreateBindGroupLayout(device_.get(), &ld));
    layouts_.push_back(l);
    return l;
}

Result<std::vector<std::shared_ptr<const Layout>>>
WebGpuDevice::layoutsFor(std::vector<BindGroupLayout>&& derived, std::span<const ShaderReflection* const> stages) {
    const auto fail = [](const std::string& what) { return std::unexpected(Error{kExitUsage, "webgpu: " + what}); };
    std::vector<std::shared_ptr<const Layout>> out;
    for (BindGroupLayout& l : derived) {
        if (l.space >= kMaxSpaces) {
            return fail(std::format("register space {} not supported", l.space));
        }
        std::vector<Layout::How> how;
        for (const BindGroupLayoutEntry& e : l.entries) {
            if (e.arraySize != 1) {
                return fail(std::format("resource {} (space {}): arrays are not supported", e.name, l.space));
            }
            // What the stages say about the resource: one that filters decides for both.
            Layout::How h;
            h.nonFiltering = true;
            for (const ShaderReflection* stage : stages) {
                for (const ReflectedResource& r : stage->resources) {
                    if (r.space != l.space || r.name != e.name) {
                        continue;
                    }
                    if (h.dim != TextureDim::Unknown && h.dim != r.dim) {
                        return fail(std::format("texture {} (space {}) has another dimension in each stage", e.name, l.space));
                    }
                    h.dim = r.dim;
                    if (h.sample == TextureSample::Unknown || r.sample == TextureSample::Float) {
                        h.sample = r.sample;
                    }
                    h.nonFiltering = h.nonFiltering && r.nonFiltering;
                }
            }
            if (e.kind == BindingKind::Texture && (h.dim == TextureDim::Unknown || h.sample == TextureSample::Unknown)) {
                return fail(std::format("the reflection of texture {} (space {}) has no \"dim\" or no \"sample\"", e.name,
                                        l.space));
            }
            how.push_back(e.kind == BindingKind::Texture   ? Layout::How{h.dim, h.sample, false}
                          : e.kind == BindingKind::Sampler ? Layout::How{{}, {}, h.nonFiltering}
                                                           : Layout::How{});
        }
        const uint32_t space = l.space;
        out.resize(space + 1); // `derived` is sorted by space
        out[space] = internLayout(std::move(l), std::move(how));
    }
    return out;
}

// --- groups -----------------------------------------------------------------------------------------

Result<BindGroupHandle> WebGpuDevice::createBindGroup(const BindGroupDesc& desc) {
    if (lost()) {
        return std::unexpected(lostError());
    }
    const Pipeline* p = pipelines_.tryGet(desc.pipeline.id);
    if (!p) {
        return std::unexpected(Error{kExitUsage, "webgpu: createBindGroup with an invalid pipeline handle"});
    }
    const auto shared = desc.space < p->layouts.size() ? p->layouts[desc.space] : nullptr;
    const BindGroupLayout empty{desc.space, {}};
    const BindGroupLayout& layout = shared ? shared->desc : empty;
    auto match = matchBindGroupEntries(layout, desc);
    if (!match) {
        return std::unexpected(match.error());
    }
    if (!shared) {
        return std::unexpected(
            Error{kExitUsage, std::format("bind group space {}: the pipeline has no resources in this space", desc.space)});
    }
    const auto fail = [&](const BindGroupLayoutEntry& e, const std::string& what) {
        return std::unexpected(Error{kExitUsage, std::format("bind group space {} entry {}: {}", desc.space, e.name, what)});
    };
    BindGroup g;
    g.layout = shared;
    for (size_t i = 0; i < layout.entries.size(); ++i) {
        const BindGroupLayoutEntry& e = layout.entries[i];
        const auto& res = desc.entries[(*match)[i]].resource;
        if (const auto* bb = std::get_if<BufferBinding>(&res)) {
            const Buffer* b = buffers_.tryGet(bb->buffer.id);
            const bool uniform = e.kind == BindingKind::UniformBuffer;
            if (!b || !any(b->usage, uniform ? BufferUsage::Uniform : BufferUsage::Storage)) {
                return fail(e, std::format("invalid buffer or buffer without {} usage", bindingKindName(e.kind)));
            }
            if (bb->offset >= b->size || bb->offset % kOffsetAlignment != 0) {
                return fail(e, std::format("offset {} not aligned to {} or past the buffer", bb->offset, kOffsetAlignment));
            }
            if (uniform && bb->offset + e.sizeBytes > b->allocBytes) {
                return fail(e, std::format("the shader reads {} bytes at offset {} of a {}-byte buffer", e.sizeBytes,
                                           bb->offset, b->size));
            }
            if (e.kind == BindingKind::StorageBufferRW && (b->dynamic || b->hostVisible)) {
                return fail(e, "a dynamic or host-visible buffer is not compute-writable");
            }
        } else if (const auto* th = std::get_if<TextureHandle>(&res)) {
            const Texture* t = textures_.tryGet(th->id);
            if (!t || !t->sampled) {
                return fail(e, "invalid texture or texture without Sampled usage");
            }
        } else if (!samplers_.tryGet(std::get<SamplerHandle>(res).id)) {
            return fail(e, "invalid sampler");
        }
        g.resources.push_back(res);
    }
    if (auto r = apiGroup(*shared, g); !r) { // now, so that an error of the API comes with this call
        return std::unexpected(r.error());
    }
    return BindGroupHandle{bindGroups_.add(std::make_shared<const BindGroup>(std::move(g)))};
}

Result<SharedBindGroup> WebGpuDevice::apiGroup(const Layout& layout, const BindGroup& group) {
    const auto& entries = layout.desc.entries;
    std::vector<uint64_t> key{layout.id};
    std::vector<WGPUBindGroupEntry> native;
    for (size_t i = 0; i < entries.size(); ++i) {
        WGPUBindGroupEntry n = WGPU_BIND_GROUP_ENTRY_INIT;
        n.binding = entries[i].index;
        uint64_t id = 0;
        if (const auto* bb = std::get_if<BufferBinding>(&group.resources[i])) {
            if (const Buffer* b = buffers_.tryGet(bb->buffer.id)) {
                id = b->id;
                n.buffer = b->buffer.get();
                n.offset = layout.dynamic(i) ? 0 : bb->offset;
                n.size = entries[i].kind == BindingKind::UniformBuffer ? uniformBindingSize(entries[i])
                         : bb->size                                    ? std::min(alignUp(bb->size, 4), b->allocBytes - bb->offset)
                                                                       : b->allocBytes - bb->offset;
            }
            key.insert(key.end(), {id, n.offset, n.size});
        } else if (const auto* th = std::get_if<TextureHandle>(&group.resources[i])) {
            if (const Texture* t = textures_.tryGet(th->id)) {
                id = t->id;
                n.textureView = t->sampled.get();
            }
            key.push_back(id);
        } else if (const Sampler* s = samplers_.tryGet(std::get<SamplerHandle>(group.resources[i]).id)) {
            id = s->id;
            n.sampler = s->sampler.get();
            key.push_back(id);
        }
        if (id == 0) {
            return std::unexpected(Error{kExitUsage, std::format("bind group space {}: the {} {} was destroyed",
                                                                 layout.desc.space, bindingKindName(entries[i].kind),
                                                                 entries[i].name)});
        }
        native.push_back(n);
    }
    SharedBindGroup& cached = groups_[std::move(key)];
    if (!cached) {
        WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        gd.layout = layout.layout.get();
        gd.entryCount = native.size();
        gd.entries = native.data();
        cached = std::make_shared<const BindGroupRef>(wgpuDeviceCreateBindGroup(device_.get(), &gd));
    }
    return cached;
}

void WebGpuDevice::forgetGroups(uint64_t resource) {
    // Also drops a group whose offset or size happens to equal `resource`: it is made again when it is used.
    std::erase_if(groups_, [&](const auto& g) { return std::ranges::contains(g.first, resource); });
}

// --- command list -----------------------------------------------------------------------------------

void WgpuCommandList::setBindGroup(uint32_t space, BindGroupHandle handle) {
    const auto* held = dev_.bindGroups().get(handle.id);
    if (!held) {
        return;
    }
    const BindGroup& g = **held;
    ENG_ASSERT_MSG(g.layout->desc.space == space, "setBindGroup: the group was created for another space");
    const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr;
    if (!p) {
        dev_.reportValidation(
            std::format("bind group space {} bound without a pipeline (setPipeline first); bind skipped", space));
        return;
    }
    const Layout* expected = space < p->layouts.size() ? p->layouts[space].get() : nullptr;
    const std::string diff = !expected                  ? std::string("the pipeline has no resources in this space")
                             : expected == g.layout.get() ? std::string()
                                                          : layoutDifference(*expected, *g.layout);
    if (!diff.empty()) {
        dev_.reportValidation(
            std::format("bind group space {} layout does not match pipeline ({}); bind skipped", space, diff));
        return;
    }
    if (p->compute) {
        computeBound_[space] = *held;
        return;
    }
    if (bound_[space] != *held) {
        bound_[space] = *held;
        staleSpaces_ |= 1u << space;
    }
}

SharedBindGroup WgpuCommandList::resolveGroup(const Layout& layout, const BindGroup& g, const char* skipped) {
    auto group = dev_.apiGroup(layout, g);
    if (!group) {
        dev_.reportValidation(group.error().message + "; " + skipped);
        return nullptr;
    }
    offsets_.clear(); // in the order of the binding numbers
    for (size_t i = 0; i < g.resources.size(); ++i) {
        if (layout.dynamic(i)) {
            offsets_.push_back(static_cast<uint32_t>(std::get<BufferBinding>(g.resources[i]).offset));
        }
    }
    return std::move(*group);
}

bool WgpuCommandList::applyBindGroups(const Pipeline& p) {
    for (uint32_t space = 0; space < p.layouts.size(); ++space) {
        if ((staleSpaces_ & (1u << space)) == 0) {
            continue;
        }
        const Layout* layout = p.layouts[space].get();
        SetGroup& set = set_[space];
        if (!layout) {
            set = {};
            wgpuRenderPassEncoderSetBindGroup(pass_.get(), space, dev_.emptyGroup(), 0, nullptr);
            continue;
        }
        const BindGroup* g = bound_[space].get();
        if (!g || (g->layout.get() != layout && !layoutDifference(*layout, *g->layout).empty())) {
            dev_.reportValidation(
                std::format("bind group space {}: no group that matches the pipeline is bound; draw skipped", space));
            return false;
        }
        SharedBindGroup group = resolveGroup(*layout, *g, "draw skipped");
        if (!group) {
            return false;
        }
        if (set.group != group || set.offsets != offsets_) {
            wgpuRenderPassEncoderSetBindGroup(pass_.get(), space, group->get(), offsets_.size(), offsets_.data());
            set.group = std::move(group);
            set.offsets = offsets_;
        }
    }
    staleSpaces_ = 0;
    return true;
}

} // namespace eng::rhi::webgpu
