// D3D12 graphics pipelines (plan F7 Task 3): the state mapping of d3d11/D3D11Resources.cpp createGraphicsPipeline.
#include "D3D12Common.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>

namespace eng::rhi::d3d12 {

namespace {

// HLSL semantic with index ("TEXCOORD0") -> name + index, as input elements want them.
std::pair<std::string, UINT> splitSemantic(const std::string& s) {
    size_t i = s.size();
    while (i > 0 && std::isdigit(static_cast<unsigned char>(s[i - 1]))) {
        --i;
    }
    return {s.substr(0, i), i < s.size() ? static_cast<UINT>(std::stoul(s.substr(i))) : 0u};
}

D3D12_COMPARISON_FUNC toD3D(CompareOp c) {
    switch (c) {
    case CompareOp::Never: return D3D12_COMPARISON_FUNC_NEVER;
    case CompareOp::Less: return D3D12_COMPARISON_FUNC_LESS;
    case CompareOp::LessEqual: return D3D12_COMPARISON_FUNC_LESS_EQUAL;
    case CompareOp::Equal: return D3D12_COMPARISON_FUNC_EQUAL;
    case CompareOp::Greater: return D3D12_COMPARISON_FUNC_GREATER;
    case CompareOp::GreaterEqual: return D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    case CompareOp::Always: return D3D12_COMPARISON_FUNC_ALWAYS;
    }
    return D3D12_COMPARISON_FUNC_ALWAYS;
}

struct Topology {
    D3D12_PRIMITIVE_TOPOLOGY primitive;
    D3D12_PRIMITIVE_TOPOLOGY_TYPE type;
};
Topology toD3D(PrimitiveTopology t) {
    switch (t) {
    case PrimitiveTopology::TriangleList: return {D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE};
    case PrimitiveTopology::TriangleStrip:
        return {D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE};
    case PrimitiveTopology::LineList: return {D3D_PRIMITIVE_TOPOLOGY_LINELIST, D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE};
    case PrimitiveTopology::PointList: return {D3D_PRIMITIVE_TOPOLOGY_POINTLIST, D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT};
    }
    return {D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE};
}

bool isMorphStorage(const ReflectedResource& r) {
    return (r.kind == "storage_ro" || r.kind == "storage_rw") && r.name.rfind("morph", 0) == 0;
}

} // namespace

// Container: "DXBC", 16-byte hash, u16 x 2 version, u32 size, u32 part count, u32 offsets; a part: four-character name, u32
// size, data. ISG1: u32 count, u32 offset of the elements; an element (32 bytes): u32 stream, name offset, index, system
// value (0 = none), component type (1 uint, 2 int, 3 float), register, u8 masks, u32 minimum precision. Offsets count from
// the start of the part's data.
std::optional<std::vector<SignatureInput>> readInputSignature(std::span<const uint8_t> c) {
    const auto u32 = [&](size_t at) -> std::optional<uint32_t> {
        if (at > c.size() || c.size() - at < 4) {
            return std::nullopt;
        }
        uint32_t v = 0;
        std::memcpy(&v, c.data() + at, 4);
        return v;
    };
    const auto parts = u32(28);
    if (!parts || *parts > 64) {
        return std::nullopt;
    }
    std::vector<SignatureInput> out;
    for (uint32_t i = 0; i < *parts; ++i) {
        const auto at = u32(32 + 4 * size_t(i));
        const auto size = at ? u32(size_t(*at) + 4) : std::nullopt;
        if (!size || c.size() - *at - 8 < *size) {
            return std::nullopt;
        }
        if (std::memcmp(c.data() + *at, "ISG1", 4) != 0) {
            continue;
        }
        const size_t data = size_t(*at) + 8;
        const auto count = u32(data), first = u32(data + 4);
        if (!count || !first || *count > D3D12_VS_INPUT_REGISTER_COUNT) {
            return std::nullopt;
        }
        for (uint32_t e = 0; e < *count; ++e) {
            const size_t el = data + *first + 32 * size_t(e);
            const auto name = u32(el + 4), index = u32(el + 8), system = u32(el + 12), type = u32(el + 16);
            if (!name || !index || !system || !type || *name >= *size) {
                return std::nullopt;
            }
            if (*system != 0) {
                continue; // SV_VertexID, SV_InstanceID
            }
            const char* text = reinterpret_cast<const char*>(c.data() + data + *name);
            SignatureInput in;
            in.semantic.assign(text, strnlen(text, *size - *name));
            std::transform(in.semantic.begin(), in.semantic.end(), in.semantic.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
            in.index = *index;
            in.format = *type == 1 ? DXGI_FORMAT_R32_UINT : *type == 2 ? DXGI_FORMAT_R32_SINT : DXGI_FORMAT_R32_FLOAT;
            out.push_back(std::move(in));
        }
    }
    return out;
}

Result<PipelineHandle> D3D12Device::createGraphicsPipeline(const GraphicsPipelineDesc& desc) {
    if (removed()) {
        return std::unexpected(removedError());
    }
    const Shader* vs = shaders_.tryGet(desc.vs.id);
    const Shader* ps = shaders_.tryGet(desc.ps.id);
    if (!vs || !ps || vs->stage != ShaderStage::Vertex || ps->stage != ShaderStage::Fragment) {
        return std::unexpected(Error{kExitUsage, "d3d12: createGraphicsPipeline needs a vertex and a pixel shader"});
    }
    if (desc.colorFormats.size() > D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT) {
        return std::unexpected(Error{kExitUsage, "d3d12: createGraphicsPipeline: more than 8 colour targets"});
    }
    if (auto r = checkPipelineSamples(desc, [this](Format f) { return sampleCounts(f); }, "d3d12"); !r) {
        return std::unexpected(r.error());
    }
    auto layouts = deriveBindGroupLayouts(vs->reflection, ps->reflection);
    if (!layouts) {
        return std::unexpected(Error{layouts.error().exitCode, "d3d12: " + layouts.error().message});
    }
    Pipeline p;
    for (BindGroupLayout& l : *layouts) {
        if (l.space >= kMaxSpaces) {
            return std::unexpected(Error{kExitUsage, "d3d12: register space " + std::to_string(l.space) + " not supported"});
        }
        p.layouts.push_back(internLayout(std::move(l)));
    }
    auto root = rootLayoutFor(p.layouts);
    if (!root) {
        return std::unexpected(root.error());
    }
    p.root = *root;
    const Topology topology = toD3D(desc.topology);
    p.topology = topology.primitive;
    for (const VertexBufferLayout& b : desc.vertexLayout.buffers) {
        p.strides.push_back(b.stride);
    }
    if (p.strides.size() > kMaxVertexBuffers) {
        return std::unexpected(Error{kExitUsage, "d3d12: createGraphicsPipeline: too many vertex buffers"});
    }

    // Input layout: one element per VS input (reflection order), fed by the attribute with that semantic.
    std::vector<std::pair<std::string, UINT>> names;
    std::vector<D3D12_INPUT_ELEMENT_DESC> elements;
    for (const ReflectedVertexInput& in : vs->reflection.vertexInputs) {
        const auto it = std::find_if(desc.vertexLayout.attributes.begin(), desc.vertexLayout.attributes.end(),
                                     [&](const VertexAttribute& a) { return a.semantic == in.semantic; });
        if (it == desc.vertexLayout.attributes.end()) {
            return std::unexpected(Error{kExitUsage, "d3d12: vertex layout has no attribute for VS input " + in.semantic});
        }
        if (it->buffer >= p.strides.size()) {
            return std::unexpected(Error{kExitUsage, "d3d12: attribute " + it->semantic + " uses vertex buffer " +
                                                         std::to_string(it->buffer) + ", layout has " +
                                                         std::to_string(p.strides.size())});
        }
        names.push_back(splitSemantic(in.semantic));
        const bool instanced = desc.vertexLayout.buffers[it->buffer].perInstance;
        elements.push_back({nullptr, names.back().second, toDxgiFormat(it->format), it->buffer, it->offset,
                            instanced ? D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA
                                      : D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
                            instanced ? 1u : 0u});
    }
    // The signature's inputs the entry point does not read: the attribute with that semantic, or else the first component of
    // buffer 0 (the value is never used, but the element must exist).
    for (const SignatureInput& in : vs->inputs) {
        if (std::find(names.begin(), names.end(), std::pair{in.semantic, in.index}) != names.end()) {
            continue;
        }
        D3D12_INPUT_ELEMENT_DESC e{nullptr, in.index, in.format, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
        UINT slot = 0;
        for (const VertexAttribute& a : desc.vertexLayout.attributes) {
            if (splitSemantic(a.semantic) == std::pair{in.semantic, in.index} && a.buffer < p.strides.size()) {
                e.Format = toDxgiFormat(a.format);
                e.AlignedByteOffset = a.offset;
                slot = a.buffer;
            }
        }
        e.InputSlot = slot;
        if (slot < desc.vertexLayout.buffers.size() && desc.vertexLayout.buffers[slot].perInstance) {
            e.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
            e.InstanceDataStepRate = 1;
        }
        names.emplace_back(in.semantic, in.index);
        elements.push_back(e);
    }
    for (size_t i = 0; i < elements.size(); ++i) {
        elements[i].SemanticName = names[i].first.c_str();
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = p.root->signature.Get();
    d.VS = {vs->code.data(), vs->code.size()};
    d.PS = {ps->code.data(), ps->code.size()};
    for (UINT i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i) {
        D3D12_RENDER_TARGET_BLEND_DESC& t = d.BlendState.RenderTarget[i];
        t.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        t.SrcBlend = t.SrcBlendAlpha = D3D12_BLEND_ONE;
        t.DestBlend = t.DestBlendAlpha = D3D12_BLEND_ZERO;
        t.BlendOp = t.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        t.LogicOp = D3D12_LOGIC_OP_NOOP;
        if (i < desc.blend.size() && desc.blend[i].enable) {
            t.BlendEnable = TRUE;
            t.SrcBlend = desc.blend[i].premultiplied ? D3D12_BLEND_ONE : D3D12_BLEND_SRC_ALPHA; // plan F6b Task 2
            t.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
            t.SrcBlendAlpha = D3D12_BLEND_ONE;
            t.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        }
    }
    d.BlendState.IndependentBlendEnable = TRUE;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = desc.raster.cull == CullMode::None    ? D3D12_CULL_MODE_NONE
                                 : desc.raster.cull == CullMode::Front ? D3D12_CULL_MODE_FRONT
                                                                       : D3D12_CULL_MODE_BACK;
    d.RasterizerState.FrontCounterClockwise = desc.raster.frontFace == FrontFace::CounterClockwise;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.DepthStencilState.DepthEnable = desc.depth.test && desc.depthFormat != Format::Unknown;
    d.DepthStencilState.DepthWriteMask = desc.depth.write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    d.DepthStencilState.DepthFunc = toD3D(desc.depth.compare);
    const D3D12_DEPTH_STENCILOP_DESC keep{D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
                                          D3D12_COMPARISON_FUNC_ALWAYS};
    d.DepthStencilState.FrontFace = d.DepthStencilState.BackFace = keep;
    d.InputLayout = {elements.data(), static_cast<UINT>(elements.size())};
    d.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
    d.PrimitiveTopologyType = topology.type;
    d.NumRenderTargets = static_cast<UINT>(desc.colorFormats.size());
    for (size_t i = 0; i < desc.colorFormats.size(); ++i) {
        d.RTVFormats[i] = toDxgiFormat(desc.colorFormats[i]);
    }
    d.DSVFormat = toDxgiFormat(desc.depthFormat);
    d.SampleDesc.Count = desc.sampleCount;
    d.RasterizerState.MultisampleEnable = desc.sampleCount > 1;
    if (const HRESULT hr = device_->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&p.state)); FAILED(hr)) {
        return std::unexpected(hrError("CreateGraphicsPipelineState", hr));
    }
    if (!desc.debugName.empty()) {
        p.state->SetPrivateData(WKPDID_D3DDebugObjectName, static_cast<UINT>(desc.debugName.size()), desc.debugName.data());
    }
    p.vsHasMorphStorage = std::any_of(vs->reflection.resources.begin(), vs->reflection.resources.end(), isMorphStorage);
    p.samples = desc.sampleCount;
    p.name = desc.debugName;
    drainMessages();
    return PipelineHandle{pipelines_.add(std::move(p))};
}

} // namespace eng::rhi::d3d12
