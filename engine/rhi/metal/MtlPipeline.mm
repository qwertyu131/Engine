// Graphics pipelines (plan F13 Task 6). Everything the validation layer would stop the process for is Error{2} here.
#include "MtlCommon.h"

#include <algorithm>
#include <format>

namespace eng::rhi::metal {

namespace {

std::unexpected<Error> usage(std::string message) {
    return std::unexpected(Error{kExitUsage, "metal: " + std::move(message)});
}

MTLVertexFormat vertexFormat(Format f) {
    switch (f) {
    case Format::R8_UNORM: return MTLVertexFormatUCharNormalized;
    case Format::RGBA8_UNORM: return MTLVertexFormatUChar4Normalized;
    case Format::BGRA8_UNORM: return MTLVertexFormatUChar4Normalized_BGRA;
    case Format::RGBA8_UINT: return MTLVertexFormatUChar4;
    case Format::RG16_FLOAT: return MTLVertexFormatHalf2;
    case Format::RGBA16_FLOAT: return MTLVertexFormatHalf4;
    case Format::RGBA16_UINT: return MTLVertexFormatUShort4;
    case Format::R32_FLOAT: return MTLVertexFormatFloat;
    case Format::RG32_FLOAT: return MTLVertexFormatFloat2;
    case Format::RGB32_FLOAT: return MTLVertexFormatFloat3;
    case Format::RGBA32_FLOAT: return MTLVertexFormatFloat4;
    case Format::R32_UINT: return MTLVertexFormatUInt;
    case Format::RG32_UINT: return MTLVertexFormatUInt2;
    case Format::RGB32_UINT: return MTLVertexFormatUInt3;
    case Format::RGBA32_UINT: return MTLVertexFormatUInt4;
    case Format::R32_SINT: return MTLVertexFormatInt;
    case Format::RGBA32_SINT: return MTLVertexFormatInt4;
    default: return MTLVertexFormatInvalid;
    }
}

MTLCompareFunction compareFunction(CompareOp c) {
    switch (c) {
    case CompareOp::Never: return MTLCompareFunctionNever;
    case CompareOp::Less: return MTLCompareFunctionLess;
    case CompareOp::LessEqual: return MTLCompareFunctionLessEqual;
    case CompareOp::Equal: return MTLCompareFunctionEqual;
    case CompareOp::Greater: return MTLCompareFunctionGreater;
    case CompareOp::GreaterEqual: return MTLCompareFunctionGreaterEqual;
    case CompareOp::Always: return MTLCompareFunctionAlways;
    }
    return MTLCompareFunctionAlways;
}

MTLPrimitiveType primitiveType(PrimitiveTopology t) {
    switch (t) {
    case PrimitiveTopology::TriangleList: return MTLPrimitiveTypeTriangle;
    case PrimitiveTopology::TriangleStrip: return MTLPrimitiveTypeTriangleStrip;
    case PrimitiveTopology::LineList: return MTLPrimitiveTypeLine;
    case PrimitiveTopology::PointList: return MTLPrimitiveTypePoint;
    }
    return MTLPrimitiveTypeTriangle;
}

// Vertex buffers and attributes of the pipeline; fills p.vertexBuffers.
Result<MTLVertexDescriptor*> vertexDescriptor(const VertexLayout& layout, const ShaderReflection& vs, Pipeline& p) {
    MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
    std::vector<uint32_t> end(layout.buffers.size(), 0); // of the attributes that the shader reads
    for (const ReflectedVertexInput& in : vs.vertexInputs) {
        const auto it = std::find_if(layout.attributes.begin(), layout.attributes.end(),
                                     [&](const VertexAttribute& a) { return a.semantic == in.semantic; });
        if (it == layout.attributes.end()) {
            return usage("vertex layout has no attribute for VS input " + in.semantic);
        }
        if (it->buffer >= layout.buffers.size()) {
            return usage(std::format("attribute {} uses vertex buffer {}, layout has {}", it->semantic, it->buffer,
                                     layout.buffers.size()));
        }
        const MTLVertexFormat format = vertexFormat(it->format);
        if (format == MTLVertexFormatInvalid) {
            return usage(std::format("attribute {}: {} is not a vertex format", it->semantic, toString(it->format)));
        }
        if (in.location >= 31 || it->offset % 4 != 0) {
            return usage(std::format("attribute {}: location {} (at most 30), offset {} (a multiple of 4)", it->semantic,
                                     in.location, it->offset));
        }
        MTLVertexAttributeDescriptor* a = vd.attributes[in.location];
        a.format = format;
        a.offset = it->offset;
        a.bufferIndex = vertexBufferSlot(it->buffer);
        end[it->buffer] = std::max(end[it->buffer], it->offset + formatBytes(it->format));
        p.vertexBuffers |= 1u << it->buffer;
    }
    for (uint32_t i = 0; i < layout.buffers.size(); ++i) {
        if (!(p.vertexBuffers & 1u << i)) {
            continue; // the shader reads nothing of it
        }
        const VertexBufferLayout& b = layout.buffers[i];
        if (b.stride % 4 != 0 || (b.stride != 0 && b.stride < end[i])) {
            return usage(std::format("vertex buffer {}: stride {} is not a multiple of 4 or smaller than its attributes ({} "
                                     "bytes)",
                                     i, b.stride, end[i]));
        }
        MTLVertexBufferLayoutDescriptor* l = vd.layouts[vertexBufferSlot(i)];
        if (b.stride == 0) { // one value for every vertex
            l.stride = (end[i] + 3u) / 4u * 4u;
            l.stepFunction = MTLVertexStepFunctionConstant;
            l.stepRate = 0;
        } else {
            l.stride = b.stride;
            l.stepFunction = b.perInstance ? MTLVertexStepFunctionPerInstance : MTLVertexStepFunctionPerVertex;
        }
    }
    return vd;
}

} // namespace

// Metal has 31 buffer, 128 texture and 16 sampler arguments per stage. The vertex stage's vertex buffers share the buffer
// arguments: they go down from 30, the shader's resources go up from 0.
Result<void> checkArguments(const ShaderReflection& r, const char* stage, uint32_t vertexBuffers) {
    for (const ReflectedResource& x : r.resources) {
        const bool texture = x.kind == "texture", sampler = x.kind == "sampler";
        const uint32_t last = x.mslIndex + std::max(x.arraySize, 1u) - 1u;
        const uint32_t limit = texture ? kTextureSlots : sampler ? kSamplerSlots : kBufferSlots;
        if (last >= limit) {
            return usage(std::format("the {} shader's {} has {} index {}, a stage has {}", stage, x.name,
                                     texture ? "texture" : sampler ? "sampler" : "buffer", last, limit));
        }
        if (!texture && !sampler && last >= kBufferSlots - vertexBuffers) {
            return usage(std::format("the {} shader's {} has buffer index {}; {} vertex buffer(s) use the slots from {} on", stage,
                                     x.name, last, vertexBuffers, kBufferSlots - vertexBuffers));
        }
    }
    return {};
}

Result<PipelineHandle> MetalDevice::createGraphicsPipeline(const GraphicsPipelineDesc& desc) {
    @autoreleasepool {
        const Shader* vs = shaders_.tryGet(desc.vs.id);
        const Shader* ps = shaders_.tryGet(desc.ps.id);
        if (!vs || !ps || vs->stage != ShaderStage::Vertex || ps->stage != ShaderStage::Fragment) {
            return usage("createGraphicsPipeline needs a vertex and a fragment shader");
        }
        if (auto r = checkPipelineSamples(
                desc, [this](Format f) { return formatSampleCounts(caps_.msaaSampleCounts, f); }, "metal");
            !r) {
            return std::unexpected(r.error());
        }
        const auto vertexBuffers = static_cast<uint32_t>(desc.vertexLayout.buffers.size());
        if (vertexBuffers > kBufferSlots) {
            return usage(std::format("{} vertex buffers, at most {}", vertexBuffers, kBufferSlots));
        }
        if (auto r = checkArguments(vs->reflection, "vertex", vertexBuffers); !r) {
            return std::unexpected(r.error());
        }
        if (auto r = checkArguments(ps->reflection, "pixel", 0); !r) {
            return std::unexpected(r.error());
        }
        auto layouts = deriveBindGroupLayouts(vs->reflection, ps->reflection);
        if (!layouts) {
            return usage(layouts.error().message);
        }
        auto p = std::make_shared<Pipeline>();
        if (auto r = p->setLayouts(std::move(*layouts)); !r) {
            return std::unexpected(r.error());
        }
        auto vd = vertexDescriptor(desc.vertexLayout, vs->reflection, *p);
        if (!vd) {
            return std::unexpected(vd.error());
        }

        MTLRenderPipelineDescriptor* rd = [[MTLRenderPipelineDescriptor alloc] init];
        rd.label = label(desc.debugName);
        rd.vertexFunction = vs->function;
        rd.fragmentFunction = ps->function;
        rd.vertexDescriptor = *vd;
        rd.rasterSampleCount = desc.sampleCount;
        if (desc.colorFormats.size() > caps_.maxColorAttachments ||
            (desc.colorFormats.empty() && desc.depthFormat == Format::Unknown)) {
            return usage(std::format("createGraphicsPipeline: {} colour attachments (at most {}) and {} depth attachment",
                                     desc.colorFormats.size(), caps_.maxColorAttachments,
                                     desc.depthFormat == Format::Unknown ? "no" : "a"));
        }
        for (size_t i = 0; i < desc.colorFormats.size(); ++i) {
            const Format f = desc.colorFormats[i];
            const FormatCaps& c = caps_.format(f);
            const bool blend = i < desc.blend.size() && desc.blend[i].enable;
            if (!c.render || (blend && !c.blend)) {
                return usage(std::format("createGraphicsPipeline: {} cannot be {}", toString(f),
                                         c.render ? "blended" : "a colour attachment"));
            }
            MTLRenderPipelineColorAttachmentDescriptor* a = rd.colorAttachments[i];
            a.pixelFormat = pixelFormat(f);
            p->colorFormats.push_back(f);
            if (blend) {
                a.blendingEnabled = YES;
                a.sourceRGBBlendFactor = desc.blend[i].premultiplied ? MTLBlendFactorOne : MTLBlendFactorSourceAlpha;
                a.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                a.sourceAlphaBlendFactor = MTLBlendFactorOne;
                a.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            }
        }
        if (desc.depthFormat != Format::Unknown) {
            if (!caps_.format(desc.depthFormat).depth) {
                return usage(std::format("createGraphicsPipeline: {} is not a depth format of this device",
                                         toString(desc.depthFormat)));
            }
            rd.depthAttachmentPixelFormat = pixelFormat(desc.depthFormat);
            p->depthFormat = desc.depthFormat;
        }
        NSError* error = nil;
        p->render = [device_ newRenderPipelineStateWithDescriptor:rd error:&error];
        if (!p->render) {
            return std::unexpected(creationFailed("newRenderPipelineStateWithDescriptor", error));
        }

        MTLDepthStencilDescriptor* dd = [[MTLDepthStencilDescriptor alloc] init];
        if (desc.depth.test && desc.depthFormat != Format::Unknown) { // without a test nothing is written, as in Vulkan and D3D
            dd.depthCompareFunction = compareFunction(desc.depth.compare);
            dd.depthWriteEnabled = desc.depth.write;
        }
        p->depth = [device_ newDepthStencilStateWithDescriptor:dd];
        if (!p->depth) {
            return std::unexpected(creationFailed("newDepthStencilStateWithDescriptor", nil));
        }
        p->primitive = primitiveType(desc.topology);
        p->cull = desc.raster.cull == CullMode::None    ? MTLCullModeNone
                  : desc.raster.cull == CullMode::Front ? MTLCullModeFront
                                                        : MTLCullModeBack;
        // As in Rhi.h: seen in the framebuffer, whose origin is top-left.
        p->winding = desc.raster.frontFace == FrontFace::Clockwise ? MTLWindingClockwise : MTLWindingCounterClockwise;
        p->vsHasMorphStorage =
            std::any_of(vs->reflection.resources.begin(), vs->reflection.resources.end(), [](const ReflectedResource& r) {
                return (r.kind == "storage_ro" || r.kind == "storage_rw") && r.name.starts_with("morph");
            });
        p.samples = desc.sampleCount;
        p.name = desc.debugName;
        return PipelineHandle{pipelines_.add(std::move(p))};
    }
}

} // namespace eng::rhi::metal
