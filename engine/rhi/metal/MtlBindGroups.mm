// Bind groups (plan F13 Task 6): a group keeps handles; setBindGroup resolves them to Metal objects, a draw or dispatch puts
// them into the argument slots of the bound pipeline's stages.
#include "MtlCommon.h"

#include "core/Assert.h"

#include <algorithm>
#include <format>

namespace eng::rhi::metal {

namespace {

// Constant address space, the rule of the RHI. The Apple families need 4 bytes ("Minimum constant buffer offset alignment" in
// https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf), the simulator 256 (Apple's page "Developing Metal apps that run
// in Simulator"). That 256 is enough for Mac2 is assumed.
constexpr uint64_t kConstantsAlign = 256;
constexpr uint64_t kStorageAlign = 16;    // device address space: the largest alignment of an MSL type

// The indices may differ: they come from the bound pipeline (applyBindGroups).
bool sameLayout(const BindGroupLayout& a, const BindGroupLayout& b) {
    return std::equal(a.entries.begin(), a.entries.end(), b.entries.begin(), b.entries.end(),
                      [](const BindGroupLayoutEntry& x, const BindGroupLayoutEntry& y) {
                          return x.name == y.name && x.kind == y.kind && x.index == y.index && x.sizeBytes <= y.sizeBytes;
                      });
}

} // namespace

Result<void> Pipeline::setLayouts(std::vector<BindGroupLayout> derived) {
    for (BindGroupLayout& l : derived) {
        if (l.space >= kSpaces) {
            return std::unexpected(Error{kExitUsage, std::format("metal: resource {} is in space {}, the binding convention has "
                                                                 "{} spaces",
                                                                 l.entries.front().name, l.space, kSpaces)});
        }
        layouts.push_back(std::make_shared<const BindGroupLayout>(std::move(l)));
    }
    return {};
}

Result<BindGroupHandle> MetalDevice::createBindGroup(const BindGroupDesc& desc) {
    const std::shared_ptr<const Pipeline>* p = pipelines_.tryGet(desc.pipeline.id);
    if (!p) {
        return std::unexpected(Error{kExitUsage, "metal: createBindGroup with an invalid pipeline handle"});
    }
    const auto lit = std::find_if((*p)->layouts.begin(), (*p)->layouts.end(),
                                  [&](const auto& l) { return l->space == desc.space; });
    if (lit == (*p)->layouts.end()) {
        return std::unexpected(
            Error{kExitUsage, std::format("bind group space {}: the pipeline has no resources in this space", desc.space)});
    }
    const BindGroupLayout& layout = **lit;
    auto match = matchBindGroupEntries(layout, desc);
    if (!match) {
        return std::unexpected(match.error());
    }
    BindGroup g;
    g.layout = *lit;
    for (size_t i = 0; i < layout.entries.size(); ++i) {
        const BindGroupLayoutEntry& e = layout.entries[i];
        const auto& res = desc.entries[(*match)[i]].resource;
        const auto fail = [&](const std::string& what) {
            return std::unexpected(Error{kExitUsage, std::format("bind group space {} entry {}: {}", desc.space, e.name, what)});
        };
        if (e.arraySize != 1) {
            return fail("an array (not supported by the F2 RHI)");
        }
        if (const auto* bb = std::get_if<BufferBinding>(&res)) {
            const Buffer* b = buffers_.tryGet(bb->buffer.id);
            const bool uniform = e.kind == BindingKind::UniformBuffer;
            if (!b || !any(b->usage, uniform ? BufferUsage::Uniform : BufferUsage::Storage)) {
                return fail(std::format("invalid buffer or buffer without {} usage", bindingKindName(e.kind)));
            }
            const uint64_t align = uniform ? kConstantsAlign : kStorageAlign;
            if (bb->offset % align != 0 || bb->offset >= b->size) {
                return fail(std::format("offset {} not aligned to {} or past the buffer", bb->offset, align));
            }
            // The validation layer compares with the size of the MSL struct, a multiple of at most 16.
            const uint64_t left = b->copies[0].length - bb->offset;
            if (uniform && (e.sizeBytes + 15u) / 16u * 16u > left) {
                return fail(std::format("the shader reads {} bytes at offset {} of a {}-byte buffer", e.sizeBytes, bb->offset,
                                        b->size));
            }
            if (e.kind == BindingKind::StorageBufferRW && (b->dynamic || b->hostVisible)) {
                return fail("a dynamic or host-visible buffer is not compute-writable");
            }
        } else if (const auto* th = std::get_if<TextureHandle>(&res)) {
            const Texture* t = textures_.tryGet(th->id);
            if (!t || !any(t->desc.usage, TextureUsage::Sampled)) {
                return fail("invalid texture or texture without Sampled usage");
            }
        } else if (!samplers_.tryGet(std::get<SamplerHandle>(res).id)) {
            return fail("invalid sampler");
        }
        g.resources.push_back(res);
    }
    return BindGroupHandle{bindGroups_.add(std::move(g))};
}

void MetalCommandList::setBindGroup(uint32_t space, BindGroupHandle handle) {
    const BindGroup* g = dev_.bindGroups().get(handle.id);
    ENG_ASSERT_MSG(pipeline_ != nullptr, "setBindGroup before setPipeline");
    if (!g || !pipeline_) {
        return;
    }
    ENG_ASSERT_MSG(g->layout->space == space, "setBindGroup: the group was created for another space");
    BoundGroup& b = (pipeline_->compute ? computeGroups_ : groups_)[g->layout->space];
    b.layout = nullptr; // stays "not set" when a resource is gone
    b.changed = true;
    b.resources.clear();
    for (size_t i = 0; i < g->resources.size(); ++i) {
        const auto& res = g->resources[i];
        BoundResource r;
        if (const auto* bb = std::get_if<BufferBinding>(&res)) {
            if (Buffer* buffer = dev_.buffers().tryGet(bb->buffer.id)) {
                r = {dev_.resolve(*buffer), bb->offset};
            }
        } else if (const auto* th = std::get_if<TextureHandle>(&res)) {
            if (const Texture* t = dev_.textures().tryGet(th->id)) {
                r = {t->texture, 0};
            }
        } else if (const Sampler* s = dev_.samplers().tryGet(std::get<SamplerHandle>(res).id)) {
            r = {s->state, 0};
        }
        if (!r.object) {
            report(std::format("setBindGroup space {}: {} was destroyed", space, g->layout->entries[i].name));
            return;
        }
        b.resources.push_back(std::move(r));
    }
    b.layout = g->layout;
}

bool MetalCommandList::checkBindGroups(const std::array<BoundGroup, kSpaces>& groups, const char* what) {
    for (const auto& l : pipeline_->layouts) {
        const BoundGroup& b = groups[l->space];
        if (!b.layout) {
            report(std::format("{}: bind group space {} is not set; {} skipped", what, l->space, what));
            return false;
        }
        if (b.layout != l && (b.changed || pipelineChanged_) && !sameLayout(*l, *b.layout)) {
            report(std::format("{}: the layout of bind group space {} differs from the pipeline's; {} skipped", what, l->space,
                               what));
            return false;
        }
    }
    return true;
}

void MetalCommandList::applyBindGroups(std::array<BoundGroup, kSpaces>& groups) {
    for (const auto& l : pipeline_->layouts) {
        BoundGroup& b = groups[l->space];
        if (!b.changed && !pipelineChanged_) {
            continue;
        }
        for (size_t i = 0; i < l->entries.size(); ++i) {
            for (uint32_t stage = 0; stage < kShaderStages; ++stage) {
                if (const StageBinding& s = l->entries[i].stages[stage]; s.used) { // each stage has indices of its own
                    setArgument(stage, l->entries[i].kind, s.mslIndex, b.resources[i]);
                }
            }
        }
        b.changed = false;
    }
}

void MetalCommandList::setArgument(uint32_t stage, BindingKind kind, uint32_t index, const BoundResource& r) {
    if (kind == BindingKind::Texture || kind == BindingKind::Sampler) {
        const bool texture = kind == BindingKind::Texture;
        Slots& s = slots_[stage];
        const void*& slot = texture ? s.textures[index] : s.samplers[index];
        const void* object = (__bridge const void*)r.object;
        if (slot == object) {
            return;
        }
        slot = object;
        if (texture) {
            id<MTLTexture> t = r.object;
            switch (stage) {
            case kStageVertex: [render_ setVertexTexture:t atIndex:index]; break;
            case kStageFragment: [render_ setFragmentTexture:t atIndex:index]; break;
            default: [compute_ setTexture:t atIndex:index]; break;
            }
        } else {
            id<MTLSamplerState> state = r.object;
            switch (stage) {
            case kStageVertex: [render_ setVertexSamplerState:state atIndex:index]; break;
            case kStageFragment: [render_ setFragmentSamplerState:state atIndex:index]; break;
            default: [compute_ setSamplerState:state atIndex:index]; break;
            }
        }
        return;
    }
    Slots::Buffer& slot = slots_[stage].buffers[index];
    id<MTLBuffer> buffer = r.object;
    const bool sameBuffer = slot.object == (__bridge const void*)buffer;
    if (sameBuffer && slot.offset == r.offset) {
        return;
    }
    slot = {(__bridge const void*)buffer, r.offset};
    if (sameBuffer) { // the usual case of allocTransient: only the offset moves
        switch (stage) {
        case kStageVertex: [render_ setVertexBufferOffset:r.offset atIndex:index]; break;
        case kStageFragment: [render_ setFragmentBufferOffset:r.offset atIndex:index]; break;
        default: [compute_ setBufferOffset:r.offset atIndex:index]; break;
        }
        return;
    }
    switch (stage) {
    case kStageVertex: [render_ setVertexBuffer:buffer offset:r.offset atIndex:index]; break;
    case kStageFragment: [render_ setFragmentBuffer:buffer offset:r.offset atIndex:index]; break;
    default: [compute_ setBuffer:buffer offset:r.offset atIndex:index]; break;
    }
}

} // namespace eng::rhi::metal
