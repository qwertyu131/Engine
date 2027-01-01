// Formats and capabilities (plan F13 Task 5). Pure functions of MetalFeatures; the entries that Metal has no query for come
// from Apple's "Metal Feature Set Tables" (https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf, read in the version of
// October 23, 2026) for the families that capsFrom accepts. That version has no column for the family Mac2, so every value of
// Mac2 here is assumed, except where a run on the paravirtual device of a CI runner used it.
#include "MtlCommon.h"

#include "rhi/DeviceCaps.h"

#include <format>

namespace eng::rhi::metal {

MetalFeatures readFeatures(id<MTLDevice> device) {
    MetalFeatures m;
    m.mac2 = [device supportsFamily:MTLGPUFamilyMac2];
    m.apple4 = [device supportsFamily:MTLGPUFamilyApple4];
    m.apple7 = [device supportsFamily:MTLGPUFamilyApple7];
    m.unified = device.hasUnifiedMemory;
    m.osMajor = static_cast<uint32_t>(NSProcessInfo.processInfo.operatingSystemVersion.majorVersion);
    m.name = device.name.UTF8String;
#if TARGET_OS_OSX
    m.bc = device.supportsBCTextureCompression;
#else
    if (@available(iOS 16.4, *)) {
        m.bc = device.supportsBCTextureCompression;
    }
#endif
    m.float32Filter = device.supports32BitFloatFiltering;
    m.rayTracing = device.supportsRaytracing;
    m.argumentBuffersTier2 = device.argumentBuffersSupport == MTLArgumentBuffersTier2;
    const auto language = static_cast<uint64_t>([[MTLCompileOptions alloc] init].languageVersion); // default: the newest
    m.mslMajor = static_cast<uint32_t>(language >> 16);
    m.mslMinor = static_cast<uint32_t>(language & 0xFFFF);
#if TARGET_OS_SIMULATOR && defined(ENG_METAL_SIMULATOR)
    m.simulator = true;
#endif
    m.sampleCounts = 0;
    for (uint32_t n = 0; n < 4; ++n) {
        if ([device supportsTextureSampleCount:1u << n]) {
            m.sampleCounts |= 1u << n;
        }
    }
    return m;
}

namespace {

// The formats exist in the SDK from iOS 16.4 on. "Some GPU devices in the Apple7 and Apple8 families support BC texture
// compression in iPadOS", and "as of Apple9 all GPUs have support" (the tables above, note 2 of the features by family), so the
// device is asked: supportsBCTextureCompression. Not run on any of them.
MTLPixelFormat bcFormat(Format f) {
    if (@available(macOS 11.0, iOS 16.4, *)) {
        switch (f) {
        case Format::BC1_UNORM: return MTLPixelFormatBC1_RGBA;
        case Format::BC1_SRGB: return MTLPixelFormatBC1_RGBA_sRGB;
        case Format::BC2_UNORM: return MTLPixelFormatBC2_RGBA;
        case Format::BC2_SRGB: return MTLPixelFormatBC2_RGBA_sRGB;
        case Format::BC3_UNORM: return MTLPixelFormatBC3_RGBA;
        case Format::BC3_SRGB: return MTLPixelFormatBC3_RGBA_sRGB;
        case Format::BC4_UNORM: return MTLPixelFormatBC4_RUnorm;
        case Format::BC5_UNORM: return MTLPixelFormatBC5_RGUnorm;
        case Format::BC6H_UFLOAT: return MTLPixelFormatBC6H_RGBUfloat;
        case Format::BC7_UNORM: return MTLPixelFormatBC7_RGBAUnorm;
        case Format::BC7_SRGB: return MTLPixelFormatBC7_RGBAUnorm_sRGB;
        default: break;
        }
    }
    return MTLPixelFormatInvalid;
}

} // namespace

MTLPixelFormat pixelFormat(Format f) {
    switch (f) {
    case Format::Unknown: return MTLPixelFormatInvalid;
    case Format::RGBA8_UNORM: return MTLPixelFormatRGBA8Unorm;
    case Format::RGBA8_SRGB: return MTLPixelFormatRGBA8Unorm_sRGB;
    case Format::BGRA8_UNORM: return MTLPixelFormatBGRA8Unorm;
    case Format::BGRA8_SRGB: return MTLPixelFormatBGRA8Unorm_sRGB;
    case Format::RGBA16_FLOAT: return MTLPixelFormatRGBA16Float;
    case Format::RGBA32_FLOAT: return MTLPixelFormatRGBA32Float;
    case Format::D32_FLOAT: return MTLPixelFormatDepth32Float;
    case Format::D24_UNORM_S8_UINT: return MTLPixelFormatInvalid; // not in the tables above, for any family
    case Format::R32_FLOAT: return MTLPixelFormatR32Float;
    case Format::RG32_FLOAT: return MTLPixelFormatRG32Float;
    case Format::RGB32_FLOAT: return MTLPixelFormatInvalid; // vertex data only
    case Format::R32_UINT: return MTLPixelFormatR32Uint;
    case Format::RG32_UINT: return MTLPixelFormatRG32Uint;
    case Format::RGB32_UINT: return MTLPixelFormatInvalid; // vertex data only
    case Format::RGBA32_UINT: return MTLPixelFormatRGBA32Uint;
    case Format::R32_SINT: return MTLPixelFormatR32Sint;
    case Format::RGBA32_SINT: return MTLPixelFormatRGBA32Sint;
    case Format::RGBA16_UINT: return MTLPixelFormatRGBA16Uint;
    case Format::RGBA8_UINT: return MTLPixelFormatRGBA8Uint;
    case Format::BC1_UNORM:
    case Format::BC1_SRGB:
    case Format::BC2_UNORM:
    case Format::BC2_SRGB:
    case Format::BC3_UNORM:
    case Format::BC3_SRGB:
    case Format::BC4_UNORM:
    case Format::BC5_UNORM:
    case Format::BC6H_UFLOAT:
    case Format::BC7_UNORM:
    case Format::BC7_SRGB: return bcFormat(f);
    case Format::ETC2_RGBA8_UNORM: return MTLPixelFormatEAC_RGBA8;
    case Format::ETC2_RGBA8_SRGB: return MTLPixelFormatEAC_RGBA8_sRGB;
    case Format::ASTC_4x4_UNORM: return MTLPixelFormatASTC_4x4_LDR;
    case Format::ASTC_4x4_SRGB: return MTLPixelFormatASTC_4x4_sRGB;
    case Format::R8_UNORM: return MTLPixelFormatR8Unorm;
    case Format::RG16_FLOAT: return MTLPixelFormatRG16Float;
    }
    return MTLPixelFormatInvalid;
}

bool formatSupported(Format f, const MetalFeatures& m) {
    if (pixelFormat(f) == MTLPixelFormatInvalid) {
        return false;
    }
    switch (f) {
    case Format::BC1_UNORM:
    case Format::BC1_SRGB:
    case Format::BC2_UNORM:
    case Format::BC2_SRGB:
    case Format::BC3_UNORM:
    case Format::BC3_SRGB:
    case Format::BC4_UNORM:
    case Format::BC5_UNORM:
    case Format::BC6H_UFLOAT:
    case Format::BC7_UNORM:
    case Format::BC7_SRGB: return m.bc;
    case Format::ETC2_RGBA8_UNORM:
    case Format::ETC2_RGBA8_SRGB:
    case Format::ASTC_4x4_UNORM:
    case Format::ASTC_4x4_SRGB: return m.apple4;
    default: return true;
    }
}

namespace {

FormatCaps formatCaps(Format f, const MetalFeatures& m) {
    FormatCaps c;
    if (isCompressed(f)) {
        c.sample = c.filter = formatSupported(f, m);
        return c;
    }
    const bool depth = f == Format::D32_FLOAT || f == Format::D24_UNORM_S8_UINT;
    c.vertex = !depth && !isSrgbFormat(f);
    if (!formatSupported(f, m)) {
        return c; // the three-component formats stay vertex formats
    }
    c.sample = true;
    switch (f) {
    case Format::D32_FLOAT:
        c.depth = true;
        c.filter = m.float32Filter;
        break;
    case Format::R32_FLOAT:
    case Format::RG32_FLOAT:
    case Format::RGBA32_FLOAT:
        // "Texture capabilities by pixel format" in the tables above: R32Float, RG32Float and RGBA32Float blend on every family
        // from Apple2 on. Assumed for Mac2.
        c.render = c.blend = true;
        c.filter = m.float32Filter;
        break;
    case Format::R32_UINT:
    case Format::RG32_UINT:
    case Format::RGBA32_UINT:
    case Format::R32_SINT:
    case Format::RGBA32_SINT:
    case Format::RGBA16_UINT:
    case Format::RGBA8_UINT: c.render = true; break;
    default: c.render = c.blend = c.filter = true; break;
    }
    c.mipGen = c.render && c.filter; // generateMipmapsForTexture: colour-renderable and filterable
    return c;
}

} // namespace

Result<DeviceCaps> capsFrom(const MetalFeatures& m) {
    if (!m.mac2 && !m.apple4 && !m.simulator) {
        return std::unexpected(
            Error{kExitNoBackend, std::format("metal: '{}' has neither family Mac2 nor Apple4", m.name)});
    }
    DeviceCaps c;
    c.backend = Backend::Metal;
    c.tier = 2;
    const bool apple2 = !m.mac2 && !m.apple4; // the simulator: assumed to have the limits of the family Apple2
    // Only what was queried: the paravirtual device runs MSL 3 and denies the family Metal3.
    c.apiVersion = std::format("MSL {}.{}, system {}, families{}{}{}{}", m.mslMajor, m.mslMinor, m.osMajor, m.mac2 ? " Mac2" : "",
                               m.apple4 ? " Apple4" : "", m.apple7 ? " Apple7" : "", apple2 ? " none (simulator: the limits are assumed)" : "");
    c.adapterName = m.name;
    c.vendorId = m.apple4 ? 0x106B : 0; // Metal reports none; an Apple family is Apple's GPU
    c.maxTexture2D = c.maxCubeSize = apple2 ? 8192 : 16384;
    c.maxColorAttachments = 8;
    c.maxVertexAttributes = 31;
    c.maxUniformBufferBytes = 65536; // no limit in Metal below maxBufferLength; the value of Direct3D
    c.maxSamplerAnisotropy = 16;
    // One table of 31 buffers per stage for uniform, storage and vertex buffers together.
    c.maxBindingsPerStage = {31, m.mac2 || m.apple7 ? 128u : apple2 ? 31u : 96u, 16, 31};
    c.computeShaders = c.storageBuffers = c.vertexStorageBuffers = true;
    for (const Format f : allFormats()) {
        c.formatSupport.emplace_back(f, formatCaps(f, m));
    }
    c.bc = c.bc6h7 = m.bc;
    c.etc2 = c.astc = m.apple4;
    c.msaaSampleCounts = m.sampleCounts;
    c.float16 = true;
    c.waveOps = m.mac2 || m.apple7; // SIMD-scoped reductions
    c.rayTracing = m.rayTracing;
    c.bindless = m.argumentBuffersTier2;
    c.timestampQueries = true; // GPUStartTime / GPUEndTime of a command buffer
    c.maxStorageBuffers = uniformStorageLimits(c);
    return c;
}

} // namespace eng::rhi::metal
