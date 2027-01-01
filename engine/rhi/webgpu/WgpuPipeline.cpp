// WebGPU pipeline layouts and graphics pipelines (plan F10 Task 9). Compute: WgpuCompute.cpp.
#include "WgpuCommon.h"

#include <algorithm>
#include <format>

namespace eng::rhi::webgpu {

namespace {

constexpr uint32_t kMaxDynamicUniformBuffers = 8; // maxDynamicUniformBuffersPerPipelineLayout, the default limit

WGPUCompareFunction toWgpu(CompareOp c) {
    switch (c) {
    case CompareOp::Never: return WGPUCompareFunction_Never;
    case CompareOp::Less: return WGPUCompareFunction_Less;
    case CompareOp::LessEqual: return WGPUCompareFunction_LessEqual;
    case CompareOp::Equal: return WGPUCompareFunction_Equal;
    case CompareOp::Greater: return WGPUCompareFunction_Greater;
    case CompareOp::GreaterEqual: return WGPUCompareFunction_GreaterEqual;
    case CompareOp::Always: return WGPUCompareFunction_Always;
    }
    return WGPUCompareFunction_Always;
}

// An indexed draw of a strip needs the index type in the pipeline, which GraphicsPipelineDesc does not have: the API reports
// such a draw. The renderer draws lists only.
WGPUPrimitiveTopology toWgpu(PrimitiveTopology t) {
    switch (t) {
    case PrimitiveTopology::TriangleList: return WGPUPrimitiveTopology_TriangleList;
    case PrimitiveTopology::TriangleStrip: return WGPUPrimitiveTopology_TriangleStrip;
    case PrimitiveTopology::LineList: return WGPUPrimitiveTopology_LineList;
    case PrimitiveTopology::PointList: return WGPUPrimitiveTopology_PointList;
    }
    return WGPUPrimitiveTopology_TriangleList;
}

bool isMorphStorage(const ReflectedResource& r) {
    return (r.kind == "storage_ro" || r.kind == "storage_rw") && r.name.starts_with("morph");
}

} // namespace

Result<void> WebGpuDevice::setLayouts(Pipeline& p, std::vector<BindGroupLayout>&& derived,
                                      std::span<const ShaderReflection* const> stages, const std::string& name) {
    auto layouts = layoutsFor(std::move(derived), stages);
    if (!layouts) {
        return std::unexpected(layouts.error());
    }
    p.layouts = std::move(*layouts);
    uint32_t dynamic = 0;
    for (const auto& l : p.layouts) {
        dynamic += l ? l->dynamicBuffers : 0;
    }
    if (dynamic > kMaxDynamicUniformBuffers) {
        return std::unexpected(Error{
            kExitUsage, std::format("webgpu: pipeline {} has {} dynamic uniform buffers (spaces 0, 1 and 3), WebGPU allows {}",
                                    name, dynamic, kMaxDynamicUniformBuffers)});
    }
    return {};
}

PipelineLayoutRef WebGpuDevice::pipelineLayout(const Pipeline& p) {
    std::vector<WGPUBindGroupLayout> groups;
    for (const auto& l : p.layouts) {
        groups.push_back(l ? l->layout.get() : emptyLayout_.get());
    }
    WGPUPipelineLayoutDescriptor ld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    ld.bindGroupLayoutCount = groups.size();
    ld.bindGroupLayouts = groups.data();
    return PipelineLayoutRef(wgpuDeviceCreatePipelineLayout(device_.get(), &ld));
}

Result<PipelineHandle> WebGpuDevice::createGraphicsPipeline(const GraphicsPipelineDesc& desc) {
    if (lost()) {
        return std::unexpected(lostError());
    }
    const auto fail = [](const std::string& what) { return std::unexpected(Error{kExitUsage, "webgpu: " + what}); };
    const Shader* vs = shaders_.tryGet(desc.vs.id);
    const Shader* ps = shaders_.tryGet(desc.ps.id);
    if (!vs || !ps || vs->stage != ShaderStage::Vertex || ps->stage != ShaderStage::Fragment) {
        return fail("createGraphicsPipeline needs a vertex and a pixel shader");
    }
    if (desc.colorFormats.size() > caps_.maxColorAttachments) {
        return fail(std::format("createGraphicsPipeline: more than {} colour targets", caps_.maxColorAttachments));
    }
    if (auto r = checkPipelineSamples(
            desc, [this](Format f) { return formatSampleCounts(caps_.msaaSampleCounts, f); }, "webgpu");
        !r) {
        return std::unexpected(r.error());
    }
    auto derived = deriveBindGroupLayouts(vs->reflection, ps->reflection);
    if (!derived) {
        return fail(derived.error().message);
    }
    const ShaderReflection* const stages[] = {&vs->reflection, &ps->reflection};
    Pipeline p;
    if (auto r = setLayouts(p, std::move(*derived), stages, desc.debugName); !r) {
        return std::unexpected(r.error());
    }

    // Vertex buffers: the attributes that the VS reads (by semantic). A slot without any is a hole.
    const VertexLayout& vl = desc.vertexLayout;
    if (vl.buffers.size() > kMaxVertexBuffers) {
        return fail("createGraphicsPipeline: too many vertex buffers");
    }
    std::vector<std::vector<WGPUVertexAttribute>> attributes(vl.buffers.size());
    for (const ReflectedVertexInput& in : vs->reflection.vertexInputs) {
        const auto it = std::find_if(vl.attributes.begin(), vl.attributes.end(),
                                     [&](const VertexAttribute& a) { return a.semantic == in.semantic; });
        if (it == vl.attributes.end()) {
            return fail("vertex layout has no attribute for VS input " + in.semantic);
        }
        if (it->buffer >= vl.buffers.size()) {
            return fail(std::format("attribute {} uses vertex buffer {}, layout has {}", it->semantic, it->buffer,
                                    vl.buffers.size()));
        }
        WGPUVertexAttribute a = WGPU_VERTEX_ATTRIBUTE_INIT;
        a.format = toWgpuVertex(it->format);
        a.offset = it->offset;
        a.shaderLocation = in.location;
        if (a.format == WGPUVertexFormat(0)) {
            return fail(std::format("attribute {}: {} is no vertex format", it->semantic, toString(it->format)));
        }
        attributes[it->buffer].push_back(a);
    }
    std::vector<WGPUVertexBufferLayout> buffers;
    for (size_t i = 0; i < vl.buffers.size(); ++i) {
        WGPUVertexBufferLayout b = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
        if (!attributes[i].empty()) {
            b.stepMode = vl.buffers[i].perInstance ? WGPUVertexStepMode_Instance : WGPUVertexStepMode_Vertex;
            b.arrayStride = vl.buffers[i].stride;
            b.attributeCount = attributes[i].size();
            b.attributes = attributes[i].data();
        }
        buffers.push_back(b);
    }

    const WGPUBlendComponent over{WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha};
    const WGPUBlendState premultiplied{over, over};
    const WGPUBlendState straight{{WGPUBlendOperation_Add, WGPUBlendFactor_SrcAlpha, WGPUBlendFactor_OneMinusSrcAlpha}, over};
    std::vector<WGPUColorTargetState> targets;
    for (size_t i = 0; i < desc.colorFormats.size(); ++i) {
        WGPUColorTargetState t = WGPU_COLOR_TARGET_STATE_INIT;
        t.format = toWgpuTexture(desc.colorFormats[i]);
        if (i < desc.blend.size() && desc.blend[i].enable) {
            t.blend = desc.blend[i].premultiplied ? &premultiplied : &straight;
        }
        // A target that the pixel shader does not write must have no write mask.
        t.writeMask = i < ps->reflection.renderTargets ? WGPUColorWriteMask_All : WGPUColorWriteMask_None;
        targets.push_back(t);
    }
    WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
    depth.format = toWgpuTexture(desc.depthFormat);
    depth.depthWriteEnabled = desc.depth.test && desc.depth.write ? WGPUOptionalBool_True : WGPUOptionalBool_False;
    depth.depthCompare = desc.depth.test ? toWgpu(desc.depth.compare) : WGPUCompareFunction_Always;

    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = ps->module.get();
    fragment.entryPoint = view(ps->entry);
    fragment.targetCount = targets.size();
    fragment.targets = targets.data();
    WGPURenderPipelineDescriptor pd = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    pd.label = view(desc.debugName);
    pd.vertex.module = vs->module.get();
    pd.vertex.entryPoint = view(vs->entry);
    pd.vertex.bufferCount = buffers.size();
    pd.vertex.buffers = buffers.data();
    pd.primitive.topology = toWgpu(desc.topology);
    pd.primitive.frontFace = desc.raster.frontFace == FrontFace::CounterClockwise ? WGPUFrontFace_CCW : WGPUFrontFace_CW;
    pd.primitive.cullMode = desc.raster.cull == CullMode::None    ? WGPUCullMode_None
                            : desc.raster.cull == CullMode::Front ? WGPUCullMode_Front
                                                                  : WGPUCullMode_Back;
    pd.depthStencil = desc.depthFormat != Format::Unknown ? &depth : nullptr;
    pd.multisample.count = desc.sampleCount;
    pd.fragment = &fragment;
    const auto ok = scoped("createGraphicsPipeline " + desc.debugName, [&] {
        const PipelineLayoutRef layout = pipelineLayout(p);
        pd.layout = layout.get();
        p.render = RenderPipelineRef(wgpuDeviceCreateRenderPipeline(device_.get(), &pd));
    });
    if (!ok) {
        return std::unexpected(ok.error());
    }
    p.vsHasMorphStorage = std::any_of(vs->reflection.resources.begin(), vs->reflection.resources.end(), isMorphStorage);
    p.samples = desc.sampleCount;
    p.name = desc.debugName;
    return PipelineHandle{pipelines_.add(std::move(p))};
}

} // namespace eng::rhi::webgpu
