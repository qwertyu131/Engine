// ICommandList::generateMips on WebGPU (plan F10 Task 10): a full-screen triangle per mip and layer with a linear clamp sampler
// (mip.wgsl.h), in the texture's own format, so sRGB texels are averaged in linear light. As the D3D12 backend does.
#include "WgpuCommon.h"
#include "mip.wgsl.h"

#include "core/Assert.h"

namespace eng::rhi::webgpu {

// The objects are made inside a frame, so an error of the API belongs to its submit.
BindGroupRef WebGpuDevice::levelSource(WGPUTextureView source) {
    if (!levelLayout_) {
        WGPUBindGroupLayoutEntry entries[2] = {WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT, WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT};
        entries[0].binding = 0;
        entries[0].visibility = WGPUShaderStage_Fragment;
        entries[0].texture.sampleType = WGPUTextureSampleType_Float;
        entries[0].texture.viewDimension = WGPUTextureViewDimension_2D;
        entries[1].binding = 1;
        entries[1].visibility = WGPUShaderStage_Fragment;
        entries[1].sampler.type = WGPUSamplerBindingType_Filtering;
        WGPUBindGroupLayoutDescriptor ld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
        ld.entryCount = 2;
        ld.entries = entries;
        levelLayout_ = BindGroupLayoutRef(wgpuDeviceCreateBindGroupLayout(device_.get(), &ld));
        WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
        sd.addressModeU = sd.addressModeV = sd.addressModeW = WGPUAddressMode_ClampToEdge;
        sd.minFilter = sd.magFilter = WGPUFilterMode_Linear;
        levelSampler_ = SamplerRef(wgpuDeviceCreateSampler(device_.get(), &sd));
    }
    WGPUBindGroupEntry entries[2] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
    entries[0].binding = 0;
    entries[0].textureView = source;
    entries[1].binding = 1;
    entries[1].sampler = levelSampler_.get();
    WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    gd.layout = levelLayout_.get();
    gd.entryCount = 2;
    gd.entries = entries;
    return BindGroupRef(wgpuDeviceCreateBindGroup(device_.get(), &gd));
}

void WebGpuDevice::drawLevel(WGPUCommandEncoder encoder, const BindGroupRef& source, WGPUTextureView target,
                             WGPUTextureFormat format) {
    RenderPipelineRef& pipeline = levelPipelines_[format];
    if (!pipeline) {
        if (!levelShader_) {
            WGPUShaderSourceWGSL text = WGPU_SHADER_SOURCE_WGSL_INIT;
            text.code = view(kMipWgsl);
            WGPUShaderModuleDescriptor md = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
            md.nextInChain = &text.chain;
            md.label = view("mip.wgsl");
            levelShader_ = ShaderModuleRef(wgpuDeviceCreateShaderModule(device_.get(), &md));
        }
        const WGPUBindGroupLayout group = levelLayout_.get();
        WGPUPipelineLayoutDescriptor ld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
        ld.bindGroupLayoutCount = 1;
        ld.bindGroupLayouts = &group;
        const PipelineLayoutRef layout(wgpuDeviceCreatePipelineLayout(device_.get(), &ld));
        WGPUColorTargetState color = WGPU_COLOR_TARGET_STATE_INIT;
        color.format = format;
        WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
        fragment.module = levelShader_.get();
        fragment.entryPoint = view("PSMain");
        fragment.targetCount = 1;
        fragment.targets = &color;
        WGPURenderPipelineDescriptor pd = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        pd.label = view("mip level");
        pd.layout = layout.get();
        pd.vertex.module = levelShader_.get();
        pd.vertex.entryPoint = view("VSMain");
        pd.primitive.topology = WGPUPrimitiveTopology_TriangleList;
        pd.fragment = &fragment;
        pipeline = RenderPipelineRef(wgpuDeviceCreateRenderPipeline(device_.get(), &pd));
    }
    WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    color.view = target;
    color.loadOp = WGPULoadOp_Clear; // every texel is drawn
    color.storeOp = WGPUStoreOp_Store;
    WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rd.colorAttachmentCount = 1;
    rd.colorAttachments = &color;
    const RenderPassRef pass(wgpuCommandEncoderBeginRenderPass(encoder, &rd));
    wgpuRenderPassEncoderSetPipeline(pass.get(), pipeline.get());
    wgpuRenderPassEncoderSetBindGroup(pass.get(), 0, source.get(), 0, nullptr);
    wgpuRenderPassEncoderDraw(pass.get(), 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(pass.get());
}

void WgpuCommandList::generateMips(TextureHandle texture) {
    ENG_ASSERT_MSG(!inRenderPass_, "generateMips inside a render pass");
    Texture* t = dev_.textures().get(texture.id);
    if (!encoder_ || !t) {
        return;
    }
    ENG_ASSERT_MSG(any(t->desc.usage, TextureUsage::GenerateMips), "generateMips needs TextureUsage::GenerateMips");
    t->mipSources.resize(t->levels.size());
    for (uint32_t layer = 0; layer < t->desc.arrayLayers; ++layer) {
        for (uint32_t mip = 1; mip < t->desc.mipLevels; ++mip) {
            BindGroupRef& source = t->mipSources[size_t(layer) * t->desc.mipLevels + mip - 1];
            if (!source) {
                source = dev_.levelSource(dev_.levelView(*t, mip - 1, layer));
            }
            dev_.drawLevel(encoder_, source, dev_.levelView(*t, mip, layer), t->format);
        }
    }
}

} // namespace eng::rhi::webgpu
