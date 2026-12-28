// Root signatures 1.1 from bind group layouts (plan F7 Task 3, D4), cached by content.
#include "D3D12Common.h"

#include <format>

namespace eng::rhi::d3d12 {

Visibility visibilityOf(const BindGroupLayoutEntry& e) {
    if (e.stages[kStageCompute].used) {
        return kVisibleAll; // the compute stage has no visibility of its own
    }
    const bool vs = e.stages[kStageVertex].used, ps = e.stages[kStageFragment].used;
    return vs && ps ? kVisibleAll : vs ? kVisibleVertex : kVisiblePixel;
}

namespace {

constexpr D3D12_SHADER_VISIBILITY kNativeVisibility[kVisibilities] = {
    D3D12_SHADER_VISIBILITY_VERTEX, D3D12_SHADER_VISIBILITY_PIXEL, D3D12_SHADER_VISIBILITY_ALL};

} // namespace

Result<std::shared_ptr<const RootLayout>> D3D12Device::rootLayoutFor(
    std::span<const std::shared_ptr<const BindGroupLayout>> layouts) {
    std::vector<D3D12_ROOT_PARAMETER1> params;
    std::vector<std::vector<D3D12_DESCRIPTOR_RANGE1>> tables; // by table parameter, in order; pointers are set at the end
    RootLayout root;
    uint32_t dwords = 0;
    for (const auto& layout : layouts) {
        RootLayout::Space space;
        space.space = layout->space;
        for (const BindGroupLayoutEntry& e : layout->entries) {
            if (e.kind == BindingKind::Texture || e.kind == BindingKind::Sampler) {
                space.buffers.push_back(kNoParameter);
                continue;
            }
            D3D12_ROOT_PARAMETER1 p{};
            p.ParameterType = e.kind == BindingKind::UniformBuffer   ? D3D12_ROOT_PARAMETER_TYPE_CBV
                              : e.kind == BindingKind::StorageBuffer ? D3D12_ROOT_PARAMETER_TYPE_SRV
                                                                     : D3D12_ROOT_PARAMETER_TYPE_UAV;
            p.Descriptor.ShaderRegister = e.index;
            p.Descriptor.RegisterSpace = layout->space;
            // Without the flag the data is static while the argument is set and used (root signature 1.1): dispatch() makes
            // the next draw set the graphics arguments again. The compute arguments stay set from one dispatch to the next.
            if (e.kind == BindingKind::StorageBuffer && e.stages[kStageCompute].used) {
                p.Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE;
            }
            p.ShaderVisibility = kNativeVisibility[visibilityOf(e)];
            space.buffers.push_back(static_cast<uint32_t>(params.size()));
            params.push_back(p);
            dwords += 2;
        }
        for (const BindingKind kind : {BindingKind::Texture, BindingKind::Sampler}) {
            const bool texture = kind == BindingKind::Texture;
            for (uint32_t v = 0; v < kVisibilities; ++v) {
                std::vector<D3D12_DESCRIPTOR_RANGE1> ranges;
                for (const BindGroupLayoutEntry& e : layout->entries) {
                    if (e.kind != kind || visibilityOf(e) != v) {
                        continue;
                    }
                    D3D12_DESCRIPTOR_RANGE1 r{};
                    r.RangeType = texture ? D3D12_DESCRIPTOR_RANGE_TYPE_SRV : D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
                    r.NumDescriptors = e.arraySize;
                    r.BaseShaderRegister = e.index;
                    r.RegisterSpace = layout->space;
                    // The shadow atlas and the transmission target are rendered again while a group stays bound.
                    r.Flags = texture ? D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE : D3D12_DESCRIPTOR_RANGE_FLAG_NONE;
                    r.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
                    ranges.push_back(r);
                }
                if (ranges.empty()) {
                    continue;
                }
                (texture ? space.textures : space.samplers)[v] = static_cast<uint32_t>(params.size());
                D3D12_ROOT_PARAMETER1 p{};
                p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                p.ShaderVisibility = kNativeVisibility[v];
                params.push_back(p);
                tables.push_back(std::move(ranges));
                dwords += 1;
            }
        }
        root.spaces.push_back(std::move(space));
    }
    if (dwords > D3D12_MAX_ROOT_COST) {
        return std::unexpected(Error{kExitUsage, std::format("d3d12: the root signature needs {} of {} DWORDs", dwords,
                                                             D3D12_MAX_ROOT_COST)});
    }
    size_t table = 0;
    for (D3D12_ROOT_PARAMETER1& p : params) {
        if (p.ParameterType == D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE) {
            p.DescriptorTable = {static_cast<UINT>(tables[table].size()), tables[table].data()};
            ++table;
        }
    }

    D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
    desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    desc.Desc_1_1.NumParameters = static_cast<UINT>(params.size());
    desc.Desc_1_1.pParameters = params.data();
    desc.Desc_1_1.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
                          D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
                          D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
                          D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
    ComPtr<ID3DBlob> blob, text;
    if (const HRESULT hr = D3D12SerializeVersionedRootSignature(&desc, &blob, &text); FAILED(hr)) {
        return std::unexpected(Error{
            kExitUsage, std::format("d3d12: D3D12SerializeVersionedRootSignature failed ({}): {}", hrString(hr),
                                    text ? static_cast<const char*>(text->GetBufferPointer()) : "")});
    }
    // Equal bytes = equal parameters in the same order, so the parameter indices of `root` are equal too.
    std::string key(static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize());
    if (const auto it = rootLayouts_.find(key); it != rootLayouts_.end()) {
        return it->second;
    }
    if (const HRESULT hr = device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                                        IID_PPV_ARGS(&root.signature));
        FAILED(hr)) {
        return std::unexpected(hrError("CreateRootSignature", hr));
    }
    return rootLayouts_.emplace(std::move(key), std::make_shared<const RootLayout>(std::move(root))).first->second;
}

} // namespace eng::rhi::d3d12
