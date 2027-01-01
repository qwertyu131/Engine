// Buffers, textures, samplers, shaders (plan F13 Task 5). Wrong arguments are Error{2} here: passed on, they would abort the
// process while the validation layer is on.
#include "MtlCommon.h"

#include "core/Assert.h"
#include "core/Log.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <format>

namespace eng::rhi::metal {

namespace {

std::unexpected<Error> usage(std::string message) {
    return std::unexpected(Error{kExitUsage, "metal: " + std::move(message)});
}

} // namespace

// --- buffers ----------------------------------------------------------------------------------------

Result<BufferHandle> MetalDevice::createBuffer(const BufferDesc& desc, std::span<const std::byte> init) {
    @autoreleasepool {
        if (desc.size == 0) {
            return usage("createBuffer with size 0");
        }
        if (init.size() > desc.size) {
            return usage("createBuffer: initial data larger than the buffer");
        }
        if (desc.size > device_.maxBufferLength) {
            return usage(std::format("createBuffer of {} bytes; the device allows {}", desc.size,
                                     static_cast<uint64_t>(device_.maxBufferLength)));
        }
        if (desc.dynamic && (any(desc.usage, BufferUsage::Index | BufferUsage::CopySrc | BufferUsage::CopyDst) ||
                             !any(desc.usage, BufferUsage::Uniform | BufferUsage::Storage | BufferUsage::Vertex))) {
            return usage("a dynamic buffer must be Uniform, Storage and / or Vertex");
        }
        Buffer b;
        b.size = desc.size;
        b.usage = desc.usage;
        b.hostVisible = desc.hostVisible;
        b.dynamic = desc.dynamic;
        b.version = 1;
        for (uint32_t i = 0; i < (desc.dynamic ? kFramesInFlight : 1u); ++i) {
            // Metal fills a new buffer with zeros. The length is a multiple of 16, as an MSL struct may be: the layer refuses a
            // buffer that is shorter than the struct.
            b.copies[i] = [device_ newBufferWithLength:(desc.size + 15) / 16 * 16 options:MTLResourceStorageModeShared];
            if (!b.copies[i]) {
                return std::unexpected(creationFailed("newBufferWithLength", nil));
            }
            b.copies[i].label = label(desc.debugName);
            if (!init.empty()) {
                std::memcpy(b.copies[i].contents, init.data(), init.size());
            }
            b.copyVersions[i] = b.version;
        }
        if (desc.dynamic) {
            b.shadow.assign(desc.size, std::byte{0});
            std::copy(init.begin(), init.end(), b.shadow.begin());
        }
        return BufferHandle{buffers_.add(std::move(b))};
    }
}

Result<void> MetalDevice::updateBuffer(BufferHandle handle, std::span<const std::byte> data) {
    Buffer* b = buffers_.tryGet(handle.id);
    if (!b) {
        return usage("updateBuffer of an unknown buffer");
    }
    if (!b->dynamic) {
        return usage("updateBuffer of a buffer without BufferDesc::dynamic");
    }
    if (!recording_) {
        return usage("updateBuffer outside a frame (call it after beginFrame)");
    }
    if (b->updatedFrame == frameNumber_) {
        return usage("updateBuffer called twice for one buffer in one frame");
    }
    if (data.size() > b->size) {
        return usage(std::format("updateBuffer of {} bytes into a {}-byte buffer", data.size(), b->size));
    }
    std::copy(data.begin(), data.end(), b->shadow.begin());
    std::fill(b->shadow.begin() + static_cast<std::ptrdiff_t>(data.size()), b->shadow.end(), std::byte{0});
    ++b->version;
    b->updatedFrame = frameNumber_;
    (void)resolve(*b);
    return {};
}

id<MTLBuffer> MetalDevice::resolve(Buffer& b) {
    if (!b.dynamic) {
        return b.copies[0];
    }
    if (b.copyVersions[frameIndex_] != b.version) {
        // The GPU is done with this copy: beginFrame waited for the frame that used it last.
        std::memcpy(b.copies[frameIndex_].contents, b.shadow.data(), b.shadow.size());
        b.copyVersions[frameIndex_] = b.version;
    }
    return b.copies[frameIndex_];
}

BufferBinding MetalDevice::allocTransient(uint64_t size, uint64_t align) {
    if (!recording_) {
        ENG_LOG_ERROR("metal: allocTransient outside a frame (call it between beginFrame and submitAndWait)");
        return {};
    }
    Frame& f = frames_[frameIndex_];
    const uint64_t a = std::max<uint64_t>((align + 255) / 256 * 256, 256);
    const uint64_t offset = (f.ringUsed + a - 1) / a * a;
    if (size == 0 || size > kTransientRingBytes || offset > kTransientRingBytes - size) {
        ENG_LOG_ERROR("metal: allocTransient({}) does not fit the {}-byte frame ring", size, kTransientRingBytes);
        return {};
    }
    f.ringUsed = offset + size;
    auto* base = static_cast<std::byte*>(buffers_.get(f.ring.id)->copies[0].contents);
    return {f.ring, offset, size, base + offset};
}

// --- textures ---------------------------------------------------------------------------------------

Result<TextureHandle> MetalDevice::createTexture(const TextureDesc& d, std::span<const SubresourceData> init) {
    @autoreleasepool {
        if (deviceLost_) {
            return std::unexpected(deviceLost());
        }
        if (d.width == 0 || d.height == 0 || d.mipLevels == 0 || d.arrayLayers == 0) {
            return usage("createTexture with a zero dimension");
        }
        if (auto r = checkTextureSamples(d, !init.empty(), formatSampleCounts(caps_.msaaSampleCounts, d.format), "metal"); !r) {
            return std::unexpected(r.error());
        }
        const FormatCaps& c = caps_.format(d.format);
        if (!c.sample) {
            return usage(std::format("createTexture: {} is not a texture format of this device", toString(d.format)));
        }
        const uint32_t limit = d.cube ? caps_.maxCubeSize : caps_.maxTexture2D;
        if (d.width > limit || d.height > limit) {
            return usage(std::format("createTexture: {} x {} is larger than {}", d.width, d.height, limit));
        }
        if (d.arrayLayers > 2048) {
            return usage(std::format("createTexture: {} array layers, at most 2048", d.arrayLayers));
        }
        if (d.mipLevels > static_cast<uint32_t>(std::bit_width(std::max(d.width, d.height)))) {
            return usage(std::format("createTexture: {} mip levels for {} x {}", d.mipLevels, d.width, d.height));
        }
        if (d.cube && (d.width != d.height || d.arrayLayers != 6)) {
            return usage("createTexture: a cube needs equal width and height, and 6 layers");
        }
        if (isCompressed(d.format) &&
            any(d.usage, TextureUsage::RenderTarget | TextureUsage::DepthStencil | TextureUsage::Storage)) {
            return usage(std::format("createTexture: {} can only be sampled", toString(d.format)));
        }
        if ((any(d.usage, TextureUsage::RenderTarget) && !c.render) ||
            (any(d.usage, TextureUsage::DepthStencil) && !c.depth)) {
            return usage(std::format("createTexture: {} is not a format for this kind of attachment", toString(d.format)));
        }
        if (any(d.usage, TextureUsage::GenerateMips)) {
            if (!any(d.usage, TextureUsage::RenderTarget) || !any(d.usage, TextureUsage::Sampled)) {
                return usage("createTexture: GenerateMips needs RenderTarget | Sampled");
            }
            if (!c.mipGen) {
                return usage(std::format("createTexture: {} has no mip generation on this device (FormatCaps::mipGen)",
                                         toString(d.format)));
            }
        }
        if (!init.empty()) {
            if (init.size() != size_t(d.mipLevels) * d.arrayLayers) {
                return usage(std::format("createTexture: {} initial subresources, the texture has {} (mips x layers)",
                                         init.size(), d.mipLevels * d.arrayLayers));
            }
            if (c.depth) {
                return usage("createTexture: initial data for a depth format");
            }
        }
        MTLTextureDescriptor* td = [[MTLTextureDescriptor alloc] init];
        td.textureType = d.sampleCount > 1   ? MTLTextureType2DMultisample
                         : d.cube            ? MTLTextureTypeCube
                         : d.arrayLayers > 1 ? MTLTextureType2DArray
                                             : MTLTextureType2D;
        td.pixelFormat = pixelFormat(d.format);
        td.width = d.width;
        td.height = d.height;
        td.mipmapLevelCount = d.mipLevels;
        td.sampleCount = d.sampleCount;
        td.arrayLength = d.cube ? 1 : d.arrayLayers;
        td.storageMode = MTLStorageModePrivate;
        MTLTextureUsage u = MTLTextureUsageUnknown;
        if (any(d.usage, TextureUsage::Sampled)) {
            u |= MTLTextureUsageShaderRead;
        }
        if (any(d.usage, TextureUsage::RenderTarget | TextureUsage::DepthStencil)) {
            u |= MTLTextureUsageRenderTarget;
        }
        if (any(d.usage, TextureUsage::Storage)) {
            u |= MTLTextureUsageShaderWrite;
        }
        td.usage = u;
        Texture t;
        t.desc = d;
        t.texture = [device_ newTextureWithDescriptor:td];
        if (!t.texture) {
            return std::unexpected(creationFailed("newTextureWithDescriptor", nil));
        }
        t.texture.label = label(d.debugName);
        if (!init.empty()) {
            if (auto r = uploadTexture(t, init); !r) {
                return std::unexpected(r.error());
            }
            t.written = true;
        }
        return TextureHandle{textures_.add(std::move(t))};
    }
}

// --- samplers and shaders ---------------------------------------------------------------------------

Result<SamplerHandle> MetalDevice::createSampler(const SamplerDesc& desc) {
    @autoreleasepool {
        const auto address = [](AddressMode a) {
            switch (a) {
            case AddressMode::Repeat: return MTLSamplerAddressModeRepeat;
            case AddressMode::ClampToEdge: return MTLSamplerAddressModeClampToEdge;
            case AddressMode::MirroredRepeat: return MTLSamplerAddressModeMirrorRepeat;
            }
            return MTLSamplerAddressModeRepeat;
        };
        const uint32_t anisotropy = std::clamp(desc.maxAnisotropy, 1u, caps_.maxSamplerAnisotropy);
        // RhiTypes.h SamplerDesc::maxAnisotropy: an anisotropic sampler is linear in min, mag and mip.
        const auto linear = [&](Filter f) { return anisotropy > 1 || f == Filter::Linear; };
        MTLSamplerDescriptor* sd = [[MTLSamplerDescriptor alloc] init];
        sd.minFilter = linear(desc.minFilter) ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        sd.magFilter = linear(desc.magFilter) ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        sd.mipFilter = linear(desc.mipFilter) ? MTLSamplerMipFilterLinear : MTLSamplerMipFilterNearest;
        sd.sAddressMode = address(desc.addressU);
        sd.tAddressMode = address(desc.addressV);
        sd.rAddressMode = address(desc.addressW);
        sd.maxAnisotropy = anisotropy;
        sd.lodMinClamp = 0.0f;
        sd.lodMaxClamp = desc.maxLod;
        // MTLSamplerDescriptor.lodBias: "The precision format is S4.6, and the range is [-16.0, 15.999]"; from macOS 26 and iOS 26.
        // An older system has no bias for a sampler: SamplerDesc::mipLodBias has no effect there (docs/upscalers.md).
#if (TARGET_OS_OSX && __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000) || (!TARGET_OS_OSX && __IPHONE_OS_VERSION_MAX_ALLOWED >= 260000)
        if (@available(macOS 26.0, iOS 26.0, *)) {
            sd.lodBias = std::clamp(desc.mipLodBias, -16.0f, 15.984375f);
        }
#endif
        id<MTLSamplerState> state = [device_ newSamplerStateWithDescriptor:sd];
        if (!state) {
            return std::unexpected(creationFailed("newSamplerStateWithDescriptor", nil));
        }
        return SamplerHandle{samplers_.add({state})};
    }
}

Result<ShaderHandle> MetalDevice::createShader(const ShaderBlob& blob) {
    @autoreleasepool {
        if (blob.backend != Backend::Metal) {
            return usage(std::format("createShader with a {} blob ({})", toString(blob.backend), blob.entry));
        }
        if (blob.code.size() < 4 || std::memcmp(blob.code.data(), "MTLB", 4) != 0) {
            return usage("createShader: not a metallib (" + blob.entry + ")");
        }
        dispatch_data_t data =
            dispatch_data_create(blob.code.data(), blob.code.size(), nil, DISPATCH_DATA_DESTRUCTOR_DEFAULT); // copies
        NSError* error = nil;
        id<MTLLibrary> library = [device_ newLibraryWithData:data error:&error];
        if (!library) {
            return std::unexpected(creationFailed("newLibraryWithData", error));
        }
        // Metal has its own names for some entry points, so the function is found by being the only one.
        if (library.functionNames.count != 1) {
            return usage(std::format("createShader: the library of {} has {} functions, it needs exactly 1", blob.entry,
                                     static_cast<uint64_t>(library.functionNames.count)));
        }
        id<MTLFunction> function = [library newFunctionWithName:library.functionNames.firstObject];
        if (!function) {
            return std::unexpected(creationFailed("newFunctionWithName", nil));
        }
        const MTLFunctionType type = blob.stage == ShaderStage::Vertex     ? MTLFunctionTypeVertex
                                     : blob.stage == ShaderStage::Fragment ? MTLFunctionTypeFragment
                                                                           : MTLFunctionTypeKernel;
        if (function.functionType != type) {
            return usage("createShader: the function of " + blob.entry + " belongs to another stage");
        }
        return ShaderHandle{shaders_.add({function, blob.stage, blob.reflection})};
    }
}

void MetalDevice::destroy(Handle handle) {
    @autoreleasepool {
        switch (handle.type) {
        case HandleType::Buffer: buffers_.remove(handle.id); break;
        case HandleType::Texture:
            ENG_ASSERT_MSG(!textures_.get(handle.id) || !textures_.get(handle.id)->swapchainImage,
                           "destroy of a swapchain image (destroy the swapchain instead)");
            textures_.remove(handle.id);
            break;
        case HandleType::Sampler: samplers_.remove(handle.id); break;
        case HandleType::Shader: shaders_.remove(handle.id); break;
        case HandleType::Pipeline: pipelines_.remove(handle.id); break;
        case HandleType::BindGroup: bindGroups_.remove(handle.id); break;
        case HandleType::Swapchain:
            if (Swapchain* sc = swapchains_.get(handle.id)) {
                releaseImage(*sc);
                swapchains_.remove(handle.id);
            }
            break;
        case HandleType::None: break;
        }
    }
}

} // namespace eng::rhi::metal
