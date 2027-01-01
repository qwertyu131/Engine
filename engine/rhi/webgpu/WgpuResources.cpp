// WebGPU resources (plan F10 Task 9): formats, buffers and the transient ring, textures and their views, samplers, shaders,
// destruction.
#include "WgpuCommon.h"

#include "core/Assert.h"
#include "core/Log.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace eng::rhi::webgpu {

bool isDepthFormat(Format f) {
    return f == Format::D32_FLOAT || f == Format::D24_UNORM_S8_UINT;
}

WGPUTextureFormat toWgpuTexture(Format f) {
    switch (f) {
    case Format::RGBA8_UNORM: return WGPUTextureFormat_RGBA8Unorm;
    case Format::RGBA8_SRGB: return WGPUTextureFormat_RGBA8UnormSrgb;
    case Format::BGRA8_UNORM: return WGPUTextureFormat_BGRA8Unorm;
    case Format::BGRA8_SRGB: return WGPUTextureFormat_BGRA8UnormSrgb;
    case Format::RGBA16_FLOAT: return WGPUTextureFormat_RGBA16Float;
    case Format::RGBA32_FLOAT: return WGPUTextureFormat_RGBA32Float;
    case Format::D32_FLOAT: return WGPUTextureFormat_Depth32Float;
    case Format::D24_UNORM_S8_UINT: return WGPUTextureFormat_Depth24PlusStencil8;
    case Format::R32_FLOAT: return WGPUTextureFormat_R32Float;
    case Format::RG32_FLOAT: return WGPUTextureFormat_RG32Float;
    case Format::R32_UINT: return WGPUTextureFormat_R32Uint;
    case Format::RG32_UINT: return WGPUTextureFormat_RG32Uint;
    case Format::RGBA32_UINT: return WGPUTextureFormat_RGBA32Uint;
    case Format::R32_SINT: return WGPUTextureFormat_R32Sint;
    case Format::RGBA32_SINT: return WGPUTextureFormat_RGBA32Sint;
    case Format::RGBA16_UINT: return WGPUTextureFormat_RGBA16Uint;
    case Format::RGBA8_UINT: return WGPUTextureFormat_RGBA8Uint;
    case Format::BC1_UNORM: return WGPUTextureFormat_BC1RGBAUnorm;
    case Format::BC1_SRGB: return WGPUTextureFormat_BC1RGBAUnormSrgb;
    case Format::BC2_UNORM: return WGPUTextureFormat_BC2RGBAUnorm;
    case Format::BC2_SRGB: return WGPUTextureFormat_BC2RGBAUnormSrgb;
    case Format::BC3_UNORM: return WGPUTextureFormat_BC3RGBAUnorm;
    case Format::BC3_SRGB: return WGPUTextureFormat_BC3RGBAUnormSrgb;
    case Format::BC4_UNORM: return WGPUTextureFormat_BC4RUnorm;
    case Format::BC5_UNORM: return WGPUTextureFormat_BC5RGUnorm;
    case Format::BC6H_UFLOAT: return WGPUTextureFormat_BC6HRGBUfloat;
    case Format::BC7_UNORM: return WGPUTextureFormat_BC7RGBAUnorm;
    case Format::BC7_SRGB: return WGPUTextureFormat_BC7RGBAUnormSrgb;
    case Format::ETC2_RGBA8_UNORM: return WGPUTextureFormat_ETC2RGBA8Unorm;
    case Format::ETC2_RGBA8_SRGB: return WGPUTextureFormat_ETC2RGBA8UnormSrgb;
    case Format::ASTC_4x4_UNORM: return WGPUTextureFormat_ASTC4x4Unorm;
    case Format::ASTC_4x4_SRGB: return WGPUTextureFormat_ASTC4x4UnormSrgb;
    case Format::R8_UNORM: return WGPUTextureFormat_R8Unorm;
    case Format::RG16_FLOAT: return WGPUTextureFormat_RG16Float;
    default: return WGPUTextureFormat_Undefined; // the three-component formats
    }
}

WGPUVertexFormat toWgpuVertex(Format f) {
    switch (f) {
    case Format::RGBA8_UNORM: return WGPUVertexFormat_Unorm8x4;
    case Format::BGRA8_UNORM: return WGPUVertexFormat_Unorm8x4BGRA;
    case Format::RGBA16_FLOAT: return WGPUVertexFormat_Float16x4;
    case Format::RGBA32_FLOAT: return WGPUVertexFormat_Float32x4;
    case Format::R32_FLOAT: return WGPUVertexFormat_Float32;
    case Format::RG32_FLOAT: return WGPUVertexFormat_Float32x2;
    case Format::RGB32_FLOAT: return WGPUVertexFormat_Float32x3;
    case Format::R32_UINT: return WGPUVertexFormat_Uint32;
    case Format::RG32_UINT: return WGPUVertexFormat_Uint32x2;
    case Format::RGB32_UINT: return WGPUVertexFormat_Uint32x3;
    case Format::RGBA32_UINT: return WGPUVertexFormat_Uint32x4;
    case Format::R32_SINT: return WGPUVertexFormat_Sint32;
    case Format::RGBA32_SINT: return WGPUVertexFormat_Sint32x4;
    case Format::RGBA16_UINT: return WGPUVertexFormat_Uint16x4;
    case Format::RGBA8_UINT: return WGPUVertexFormat_Uint8x4;
    case Format::R8_UNORM: return WGPUVertexFormat_Unorm8;
    case Format::RG16_FLOAT: return WGPUVertexFormat_Float16x2;
    default: return WGPUVertexFormat(0);
    }
}

namespace {

WGPUAddressMode toWgpu(AddressMode m) {
    switch (m) {
    case AddressMode::Repeat: return WGPUAddressMode_Repeat;
    case AddressMode::ClampToEdge: return WGPUAddressMode_ClampToEdge;
    case AddressMode::MirroredRepeat: return WGPUAddressMode_MirrorRepeat;
    }
    return WGPUAddressMode_Repeat;
}

} // namespace

// --- buffers ----------------------------------------------------------------------------------------

Result<BufferHandle> WebGpuDevice::createBuffer(const BufferDesc& desc, std::span<const std::byte> init) {
    if (lost()) {
        return std::unexpected(lostError());
    }
    if (desc.size == 0 || desc.size > maxBufferSize_) {
        return std::unexpected(Error{kExitUsage, std::format("webgpu: createBuffer size must be in [1, {}]", maxBufferSize_)});
    }
    if (init.size() > desc.size) {
        return std::unexpected(Error{kExitUsage, "webgpu: createBuffer: initial data larger than the buffer"});
    }
    if (desc.dynamic &&
        (any(desc.usage, BufferUsage::Index | BufferUsage::CopySrc | BufferUsage::CopyDst) ||
         !any(desc.usage, BufferUsage::Uniform | BufferUsage::Storage | BufferUsage::Vertex))) {
        return std::unexpected(Error{kExitUsage, "webgpu: a dynamic buffer must be Uniform, Storage and / or Vertex"});
    }
    Buffer b;
    b.id = nextId_++;
    b.size = desc.size;
    // Queue writes and storage bindings count 32-bit words; a uniform binding covers whole 16-byte rows (Layout).
    b.allocBytes = alignUp(desc.size, any(desc.usage, BufferUsage::Uniform) ? kOffsetAlignment : 4);
    b.usage = desc.usage;
    b.dynamic = desc.dynamic;
    b.hostVisible = desc.hostVisible;
    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.label = view(desc.debugName);
    bd.size = b.allocBytes;
    bd.usage = WGPUBufferUsage_CopyDst;
    constexpr std::pair<BufferUsage, WGPUBufferUsage> kUsages[] = {
        {BufferUsage::Vertex, WGPUBufferUsage_Vertex},   {BufferUsage::Index, WGPUBufferUsage_Index},
        {BufferUsage::Uniform, WGPUBufferUsage_Uniform}, {BufferUsage::Storage, WGPUBufferUsage_Storage},
        {BufferUsage::CopySrc, WGPUBufferUsage_CopySrc},
    };
    for (const auto& [rhi, api] : kUsages) {
        bd.usage |= any(desc.usage, rhi) ? api : WGPUBufferUsage_None;
    }
    b.buffer = BufferRef(wgpuDeviceCreateBuffer(device_.get(), &bd)); // zeroed by the API
    if (!b.buffer) {
        return std::unexpected(Error{kExitDeviceLost, "webgpu: createBuffer " + desc.debugName + " failed"});
    }
    if (!init.empty()) {
        const size_t whole = init.size() / 4 * 4;
        wgpuQueueWriteBuffer(queue_.get(), b.buffer.get(), 0, init.data(), whole);
        if (whole < init.size()) {
            std::byte tail[4] = {};
            std::copy(init.begin() + static_cast<std::ptrdiff_t>(whole), init.end(), tail);
            wgpuQueueWriteBuffer(queue_.get(), b.buffer.get(), whole, tail, sizeof tail);
        }
    }
    if (desc.dynamic) {
        b.shadow.resize(static_cast<size_t>(b.allocBytes));
    }
    return BufferHandle{buffers_.add(std::move(b))};
}

// The queue writes the bytes before the commands of the open frame and after those of the frames before it, so one buffer
// is enough: a frame in flight keeps its contents.
Result<void> WebGpuDevice::updateBuffer(BufferHandle handle, std::span<const std::byte> data) {
    if (lost()) {
        return std::unexpected(lostError());
    }
    Buffer* b = buffers_.tryGet(handle.id);
    if (!b) {
        return std::unexpected(Error{kExitUsage, "webgpu: updateBuffer of an unknown buffer"});
    }
    if (!b->dynamic) {
        return std::unexpected(Error{kExitUsage, "webgpu: updateBuffer of a buffer without BufferDesc::dynamic"});
    }
    if (!recording_) {
        return std::unexpected(Error{kExitUsage, "webgpu: updateBuffer outside a frame (call it after beginFrame)"});
    }
    if (b->updatedEpoch == frameEpoch_) {
        return std::unexpected(Error{kExitUsage, "webgpu: updateBuffer called twice for one buffer in one frame"});
    }
    if (data.size() > b->size) {
        return std::unexpected(Error{kExitUsage, std::format("webgpu: updateBuffer of {} bytes into a {}-byte buffer",
                                                             data.size(), b->size)});
    }
    std::copy(data.begin(), data.end(), b->shadow.begin());
    std::fill(b->shadow.begin() + static_cast<std::ptrdiff_t>(data.size()), b->shadow.end(), std::byte{0});
    b->updatedEpoch = frameEpoch_;
    wgpuQueueWriteBuffer(queue_.get(), b->buffer.get(), 0, b->shadow.data(), b->shadow.size());
    return {};
}

BufferBinding WebGpuDevice::allocTransient(uint64_t size, uint64_t align) {
    if (!recording_) {
        ENG_LOG_ERROR("webgpu: allocTransient outside beginFrame / submit");
        return {};
    }
    if (!ring_) {
        BufferDesc bd;
        bd.size = kTransientRingBytes;
        bd.usage = BufferUsage::Uniform;
        bd.debugName = "transient ring";
        auto ring = createBuffer(bd, {});
        if (!ring) {
            ENG_LOG_ERROR("webgpu: allocTransient: {}", ring.error().message);
            return {};
        }
        ring_ = *ring;
        ringMemory_.resize(kTransientRingBytes);
    }
    const uint64_t offset = alignUp(ringUsed_, std::max<uint64_t>(align, kOffsetAlignment));
    if (size == 0 || offset + size > kTransientRingBytes) {
        ENG_LOG_ERROR("webgpu: allocTransient({}) does not fit the {}-byte frame ring", size, kTransientRingBytes);
        return {};
    }
    ringUsed_ = offset + size;
    return BufferBinding{ring_, offset, size, ringMemory_.data() + offset};
}

// --- textures ---------------------------------------------------------------------------------------

Result<TextureHandle> WebGpuDevice::createTexture(const TextureDesc& desc, std::span<const SubresourceData> init) {
    if (lost()) {
        return std::unexpected(lostError());
    }
    const auto fail = [](const std::string& what) {
        return std::unexpected(Error{kExitUsage, "webgpu: createTexture" + what});
    };
    if (desc.width == 0 || desc.height == 0 || desc.mipLevels == 0 || desc.arrayLayers == 0) {
        return fail(" with a zero dimension");
    }
    if (auto r = checkTextureSamples(desc, !init.empty(), formatSampleCounts(caps_.msaaSampleCounts, desc.format), "webgpu"); !r) {
        return std::unexpected(r.error());
    }
    Texture t;
    t.id = nextId_++;
    t.desc = desc;
    t.format = toWgpuTexture(desc.format);
    if (t.format == WGPUTextureFormat_Undefined) {
        return fail(std::format(": format {} is no WebGPU texture format", toString(desc.format)));
    }
    if (any(desc.usage, TextureUsage::GenerateMips)) {
        if (!any(desc.usage, TextureUsage::RenderTarget) || !any(desc.usage, TextureUsage::Sampled)) {
            return fail(": GenerateMips needs RenderTarget | Sampled");
        }
        if (!caps_.format(desc.format).mipGen) {
            return fail(std::format(": {} has no mip generation on this device (FormatCaps::mipGen)", toString(desc.format)));
        }
    }
    if (isCompressed(desc.format)) {
        if (!caps_.format(desc.format).sample) {
            return fail(std::format(": {} is not supported by this device", toString(desc.format)));
        }
        if (any(desc.usage, TextureUsage::RenderTarget | TextureUsage::DepthStencil | TextureUsage::Storage)) {
            return fail(std::format(": {} can only be sampled", toString(desc.format)));
        }
        if (desc.width % 4 != 0 || desc.height % 4 != 0) {
            return fail(std::format(": {} needs a base level whose size is a multiple of 4 ({}x{})", toString(desc.format),
                                    desc.width, desc.height));
        }
    }
    const bool depth = isDepthFormat(desc.format);
    const bool sampled = any(desc.usage, TextureUsage::Sampled);
    if (depth && sampled && (desc.arrayLayers > 1 || desc.mipLevels > 1)) {
        return fail(": a sampled depth texture must be 2D with one layer and one mip");
    }
    if (depth && !init.empty()) {
        return fail(std::format(": {} takes no initial data", toString(desc.format)));
    }
    if (!init.empty()) {
        if (init.size() != size_t(desc.mipLevels) * desc.arrayLayers) {
            return fail(std::format(": {} initial subresources, the texture has {} (mips x layers)", init.size(),
                                    desc.mipLevels * desc.arrayLayers));
        }
        for (size_t i = 0; i < init.size(); ++i) {
            const uint32_t mip = static_cast<uint32_t>(i % desc.mipLevels);
            const uint32_t w = std::max(1u, desc.width >> mip), h = std::max(1u, desc.height >> mip);
            const uint32_t rowBytes = subresourceRowBytes(desc.format, w), rows = subresourceRows(desc.format, h);
            const uint32_t pitch = init[i].rowPitch ? init[i].rowPitch : rowBytes;
            if (pitch < rowBytes || init[i].data.size() < size_t(pitch) * (rows - 1) + rowBytes) {
                return fail(std::format(": initial data of subresource {} is too small ({} bytes for {}x{})", i,
                                        init[i].data.size(), w, h));
            }
        }
    }

    WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
    td.label = view(desc.debugName);
    td.dimension = WGPUTextureDimension_2D;
    td.size = {desc.width, desc.height, desc.arrayLayers};
    td.format = t.format;
    td.mipLevelCount = desc.mipLevels;
    td.sampleCount = desc.sampleCount;
    constexpr std::pair<TextureUsage, WGPUTextureUsage> kUsages[] = {
        {TextureUsage::Sampled, WGPUTextureUsage_TextureBinding},
        {TextureUsage::RenderTarget | TextureUsage::DepthStencil, WGPUTextureUsage_RenderAttachment},
        {TextureUsage::Storage, WGPUTextureUsage_StorageBinding},
        {TextureUsage::CopySrc, WGPUTextureUsage_CopySrc},
        {TextureUsage::CopyDst, WGPUTextureUsage_CopyDst},
    };
    td.usage = init.empty() ? WGPUTextureUsage_None : WGPUTextureUsage_CopyDst;
    for (const auto& [rhi, api] : kUsages) {
        td.usage |= any(desc.usage, rhi) ? api : WGPUTextureUsage_None;
    }
    t.texture = TextureRef(wgpuDeviceCreateTexture(device_.get(), &td));
    if (!t.texture) {
        return std::unexpected(Error{kExitDeviceLost, "webgpu: createTexture " + desc.debugName + " failed"});
    }
    if (sampled) {
        WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
        vd.dimension = desc.cube              ? WGPUTextureViewDimension_Cube
                       : desc.arrayLayers > 1 ? WGPUTextureViewDimension_2DArray
                                              : WGPUTextureViewDimension_2D;
        vd.aspect = depth ? WGPUTextureAspect_DepthOnly : WGPUTextureAspect_All;
        t.sampled = TextureViewRef(wgpuTextureCreateView(t.texture.get(), &vd));
    }
    t.levels.resize(size_t(desc.mipLevels) * desc.arrayLayers);
    for (size_t i = 0; i < init.size(); ++i) {
        const uint32_t mip = static_cast<uint32_t>(i % desc.mipLevels);
        const uint32_t w = std::max(1u, desc.width >> mip), h = std::max(1u, desc.height >> mip);
        const FormatBlock block = formatBlock(desc.format);
        const uint32_t rowBytes = subresourceRowBytes(desc.format, w), rows = subresourceRows(desc.format, h);
        WGPUTexelCopyTextureInfo to = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        to.texture = t.texture.get();
        to.mipLevel = mip;
        to.origin.z = static_cast<uint32_t>(i / desc.mipLevels);
        WGPUTexelCopyBufferLayout from = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
        from.bytesPerRow = init[i].rowPitch ? init[i].rowPitch : rowBytes;
        from.rowsPerImage = rows;
        // The physical size of the level: whole blocks, also when the level is smaller than one.
        const WGPUExtent3D size{static_cast<uint32_t>(alignUp(w, block.width)),
                                static_cast<uint32_t>(alignUp(h, block.height)), 1};
        wgpuQueueWriteTexture(queue_.get(), &to, init[i].data.data(), init[i].data.size(), &from, &size);
    }
    t.written = !init.empty();
    return TextureHandle{textures_.add(std::move(t))};
}

WGPUTextureView WebGpuDevice::levelView(Texture& t, uint32_t mip, uint32_t layer) {
    TextureViewRef& v = t.levels[size_t(layer) * t.desc.mipLevels + mip];
    if (!v) {
        WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
        vd.format = t.format;
        vd.dimension = WGPUTextureViewDimension_2D;
        vd.baseMipLevel = mip;
        vd.mipLevelCount = 1;
        vd.baseArrayLayer = layer;
        vd.arrayLayerCount = 1;
        v = TextureViewRef(wgpuTextureCreateView(t.texture.get(), &vd));
    }
    return v.get();
}

// --- samplers, shaders ------------------------------------------------------------------------------

Result<SamplerHandle> WebGpuDevice::createSampler(const SamplerDesc& desc) {
    if (lost()) {
        return std::unexpected(lostError());
    }
    const uint32_t aniso = std::clamp<uint32_t>(desc.maxAnisotropy, 1u, caps_.maxSamplerAnisotropy);
    const bool linear = aniso > 1; // an anisotropic sampler is linear in all three (SamplerDesc)
    WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
    sd.addressModeU = toWgpu(desc.addressU);
    sd.addressModeV = toWgpu(desc.addressV);
    sd.addressModeW = toWgpu(desc.addressW);
    sd.minFilter = linear || desc.minFilter == Filter::Linear ? WGPUFilterMode_Linear : WGPUFilterMode_Nearest;
    sd.magFilter = linear || desc.magFilter == Filter::Linear ? WGPUFilterMode_Linear : WGPUFilterMode_Nearest;
    sd.mipmapFilter = linear || desc.mipFilter == Filter::Linear ? WGPUMipmapFilterMode_Linear : WGPUMipmapFilterMode_Nearest;
    sd.lodMinClamp = 0.0f;
    sd.lodMaxClamp = desc.maxLod; // kNoLodClamp is above every level
    sd.maxAnisotropy = static_cast<uint16_t>(aniso);
    Sampler s{SamplerRef(wgpuDeviceCreateSampler(device_.get(), &sd)), nextId_++};
    if (!s.sampler) {
        return std::unexpected(Error{kExitDeviceLost, "webgpu: createSampler failed"});
    }
    return SamplerHandle{samplers_.add(std::move(s))};
}

// Firefox only says "parsing error" in the validation error, the compiler's own messages have to be asked for. The error of the
// native Dawn has them already.
std::string WebGpuDevice::compilerErrors(WGPUShaderModule module) {
    const auto text = std::make_shared<std::string>();
    WGPUCompilationInfoCallbackInfo cb = WGPU_COMPILATION_INFO_CALLBACK_INFO_INIT;
    cb.mode = WGPUCallbackMode_WaitAnyOnly;
    cb.userdata1 = share(text);
    cb.callback = [](WGPUCompilationInfoRequestStatus, WGPUCompilationInfo const* info, void* user, void*) {
        const auto out = takeShared<std::string>(user);
        for (size_t i = 0; info && i < info->messageCount; ++i) {
            const WGPUCompilationMessage& m = info->messages[i];
            if (m.type == WGPUCompilationMessageType_Error) {
                *out += std::format("\n{}:{}: {}", m.lineNum, m.linePos, str(m.message));
            }
        }
    };
    if (!await(instance_.get(), wgpuShaderModuleGetCompilationInfo(module, cb), "compilation info")) {
        return {};
    }
    return *text;
}

Result<ShaderHandle> WebGpuDevice::createShader(const ShaderBlob& blob) {
    if (lost()) {
        return std::unexpected(lostError());
    }
    if (blob.backend != Backend::WebGPU) {
        return std::unexpected(Error{kExitUsage, "webgpu: createShader with a " + std::string(toString(blob.backend)) +
                                                     " blob (" + blob.entry + ")"});
    }
    Shader s;
    s.stage = blob.stage;
    s.entry = blob.entry;
    s.reflection = blob.reflection;
    const auto ok = scoped("createShader " + blob.entry, [&] {
        WGPUShaderSourceWGSL source = WGPU_SHADER_SOURCE_WGSL_INIT;
        source.code = {reinterpret_cast<const char*>(blob.code.data()), blob.code.size()};
        WGPUShaderModuleDescriptor md = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
        md.nextInChain = &source.chain;
        md.label = view(blob.entry);
        s.module = ShaderModuleRef(wgpuDeviceCreateShaderModule(device_.get(), &md));
    });
    if (!ok) {
        Error e = ok.error();
        if (kBrowser && s.module && !lost()) {
            e.message += compilerErrors(s.module.get());
        }
        return std::unexpected(std::move(e));
    }
    return ShaderHandle{shaders_.add(std::move(s))};
}

// --- destruction ------------------------------------------------------------------------------------

// The API keeps what submitted work uses. A submit refuses destroyed objects, so those of an open frame wait for it.
void WebGpuDevice::destroy(Handle h) {
    switch (h.type) {
    case HandleType::Buffer:
        if (auto b = buffers_.remove(h.id)) {
            forgetGroups(b->id);
            if (recording_) {
                dyingBuffers_.push_back(std::move(*b));
            } else {
                wgpuBufferDestroy(b->buffer.get());
            }
        }
        break;
    case HandleType::Texture:
        if (auto t = textures_.remove(h.id)) {
            forgetGroups(t->id);
            if (recording_) {
                dyingTextures_.push_back(std::move(*t));
            } else {
                wgpuTextureDestroy(t->texture.get());
            }
        }
        break;
    case HandleType::Sampler:
        if (auto s = samplers_.remove(h.id)) {
            forgetGroups(s->id);
        }
        break;
    case HandleType::Shader: shaders_.remove(h.id); break;
    case HandleType::Pipeline: pipelines_.remove(h.id); break;
    case HandleType::BindGroup: bindGroups_.remove(h.id); break;
    case HandleType::Swapchain:
        ENG_ASSERT_MSG(!recording_, "destroy of a swapchain inside a frame");
        if (auto sc = swapchains_.remove(h.id)) {
            waitIdle(); // rare (the window goes away): simplest correct teardown
            destroySwapchain(*sc);
            // Dawn frees the DXGI swapchain with the first submission after that. Until then the window takes no other one.
            if (!lost()) {
                const WGPUCommandEncoderDescriptor ed = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
                const CommandEncoderRef encoder(wgpuDeviceCreateCommandEncoder(device_.get(), &ed));
                const WGPUCommandBufferDescriptor cd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
                const CommandBufferRef commands(wgpuCommandEncoderFinish(encoder.get(), &cd));
                const WGPUCommandBuffer list = commands.get();
                wgpuQueueSubmit(queue_.get(), 1, &list);
                waitIdle();
            }
        }
        break;
    default: ENG_ASSERT_MSG(false, "destroy: handle type not supported by the WebGPU backend"); break;
    }
}

} // namespace eng::rhi::webgpu
