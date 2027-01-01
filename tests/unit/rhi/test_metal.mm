// Metal backend (plan F13 Task 5): device, resources, upload, readback, validation.
//
// Suites:
//   rhi.metal.formats  formats and caps from given features; needs no device (ctest unit.rhi.metal_formats)
//   rhi.metal          on the device (unit.rhi.metal, together with the shared cases of rhi.device)
//   rhi.metal.nolayer  own process, without MTL_DEBUG_LAYER (unit.rhi.metal_no_layer)
// In CI these run on the "Apple Paravirtual device" of a hosted runner. That is no proof for Apple hardware.
#include "RhiTestEnv.h"

#include "rhi/metal/MtlCommon.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>

using namespace eng;
using namespace eng::rhi;
using namespace eng::rhi::test;
using namespace eng::rhi::metal;

namespace {

std::unique_ptr<IDevice> device() {
    auto dev = createDevice(currentBackend().desc);
    REQUIRE_MESSAGE(dev.has_value(), (dev ? std::string() : dev.error().message));
    return std::move(*dev);
}

// A different byte for every position, subresource and format.
std::vector<std::byte> pattern(size_t bytes, uint32_t seed) {
    std::vector<std::byte> out(bytes);
    for (size_t i = 0; i < bytes; ++i) {
        out[i] = static_cast<std::byte>((i * 7 + seed * 31 + (i >> 8)) & 0xFF);
    }
    return out;
}

struct TextureData {
    std::vector<std::vector<std::byte>> bytes; // SubresourceData order: layer * mipLevels + mip
    std::vector<SubresourceData> init;
    explicit TextureData(const TextureDesc& d) {
        for (uint32_t layer = 0; layer < d.arrayLayers; ++layer) {
            for (uint32_t mip = 0; mip < d.mipLevels; ++mip) {
                const uint32_t w = std::max(1u, d.width >> mip), h = std::max(1u, d.height >> mip);
                bytes.push_back(pattern(size_t(subresourceRowBytes(d.format, w)) * subresourceRows(d.format, h),
                                        layer * 16 + mip + 1));
            }
        }
        for (const auto& b : bytes) {
            init.push_back({b, 0});
        }
    }
};

NSError* commandBufferError(NSInteger code) {
    return [NSError errorWithDomain:MTLCommandBufferErrorDomain code:code userInfo:nil];
}

std::vector<uint8_t> readFile(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    REQUIRE_MESSAGE(f.good(), p.string());
    return {std::istreambuf_iterator<char>(f), {}};
}

ShaderBlob metallib(const char* file, const char* entry, ShaderStage stage) {
    ShaderBlob b;
    b.backend = Backend::Metal;
    b.stage = stage;
    b.entry = entry;
    b.code = readFile(std::filesystem::path(ENG_TEST_METALLIB_DIR) / file);
    return b;
}

} // namespace

TEST_SUITE("rhi.metal.formats") {

TEST_CASE("pixelFormat: every texture format has its own MTLPixelFormat, the others are Invalid") {
    CHECK(pixelFormat(Format::BGRA8_SRGB) == MTLPixelFormatBGRA8Unorm_sRGB);
    CHECK(pixelFormat(Format::RGBA8_UNORM) == MTLPixelFormatRGBA8Unorm);
    CHECK(pixelFormat(Format::D32_FLOAT) == MTLPixelFormatDepth32Float);
    CHECK(pixelFormat(Format::BC6H_UFLOAT) == MTLPixelFormatBC6H_RGBUfloat);
    CHECK(pixelFormat(Format::ETC2_RGBA8_SRGB) == MTLPixelFormatEAC_RGBA8_sRGB);
    CHECK(pixelFormat(Format::ASTC_4x4_UNORM) == MTLPixelFormatASTC_4x4_LDR);
    CHECK(pixelFormat(Format::D24_UNORM_S8_UINT) == MTLPixelFormatInvalid);
    CHECK(pixelFormat(Format::Unknown) == MTLPixelFormatInvalid);
    CHECK(pixelFormat(static_cast<Format>(9999)) == MTLPixelFormatInvalid);
    std::set<NSUInteger> seen;
    std::string invalid;
    for (const Format f : allFormats()) {
        CAPTURE(toString(f));
        if (const MTLPixelFormat p = pixelFormat(f); p == MTLPixelFormatInvalid) {
            invalid += std::string(toString(f)) + " ";
        } else {
            CHECK(seen.insert(static_cast<NSUInteger>(p)).second);
        }
    }
    CHECK(invalid == "D24_UNORM_S8_UINT RGB32_FLOAT RGB32_UINT "); // three-component formats: vertex data only
}

TEST_CASE("formatSupported: BC needs supportsBCTextureCompression, ETC2 and ASTC an Apple family") {
    const MetalFeatures mac{.mac2 = true, .bc = true};
    const MetalFeatures phone{.apple4 = true};
    CHECK(formatSupported(Format::BC7_SRGB, mac));
    CHECK_FALSE(formatSupported(Format::ETC2_RGBA8_UNORM, mac));
    CHECK_FALSE(formatSupported(Format::ASTC_4x4_SRGB, mac));
    CHECK_FALSE(formatSupported(Format::BC1_UNORM, phone));
    CHECK(formatSupported(Format::ETC2_RGBA8_UNORM, phone));
    CHECK(formatSupported(Format::ASTC_4x4_SRGB, phone));
    CHECK(formatSupported(Format::RGBA16_FLOAT, phone));
    CHECK_FALSE(formatSupported(Format::D24_UNORM_S8_UINT, mac));
}

TEST_CASE("a new swapchain has no frame without an image (plan F13 Task 10b)") {
    // MetalDevice::frameNumber_ starts at 0 and only counts up.
    CHECK(Swapchain{}.noImageFrame == kNoFrame);
    CHECK(kNoFrame == std::numeric_limits<uint64_t>::max());
}

TEST_CASE("capsFrom: tier 2 with Mac2 or Apple4, no Metal3 family needed; exit 3 without them") {
    REQUIRE(capsFrom({.mac2 = true, .name = "x"}).has_value());
    CHECK(capsFrom({.mac2 = true, .name = "x"})->tier == 2);
    CHECK(capsFrom({.apple4 = true, .name = "x"})->tier == 2);
    auto old = capsFrom({.name = "old"});
    REQUIRE_FALSE(old.has_value());
    CHECK(old.error().exitCode == 3);
    CHECK(old.error().message == "metal: 'old' has neither family Mac2 nor Apple4");
    // The iOS simulator has neither, too (docs/spikes/f13-metal-runner.json, simulator.device).
    auto simulator = capsFrom({.osMajor = 26, .name = "sim", .mslMajor = 3, .simulator = true});
    REQUIRE(simulator.has_value());
    CHECK(simulator->tier == 2);
    CHECK(simulator->apiVersion == "MSL 3.0, system 26, families none (simulator: the limits are assumed)");
    CHECK(simulator->maxTexture2D == 8192);
    CHECK(simulator->maxBindingsPerStage.texture == 31);
    CHECK_FALSE(simulator->astc);
    CHECK_FALSE(simulator->waveOps);

    const DeviceCaps c =
        *capsFrom({.mac2 = true, .bc = false, .osMajor = 15, .name = "x", .sampleCounts = 7, .mslMajor = 3, .mslMinor = 2});
    CHECK((c.backend == Backend::Metal));
    CHECK(c.adapterName == "x");
    CHECK(c.apiVersion == "MSL 3.2, system 15, families Mac2"); // no word about the family Metal3
    CHECK(capsFrom({.apple4 = true, .apple7 = true, .osMajor = 16, .mslMajor = 3})->apiVersion ==
          "MSL 3.0, system 16, families Apple4 Apple7");
    CHECK_FALSE(c.software);
    CHECK_FALSE(c.bc);
    CHECK_FALSE(c.bc6h7);
    CHECK_FALSE(c.etc2);
    CHECK(capsFrom({.mac2 = true, .bc = true})->bc);
    CHECK(capsFrom({.mac2 = true, .bc = true})->bc6h7);
    CHECK(capsFrom({.apple4 = true})->astc);
    CHECK(c.msaaSampleCounts == 7);
    CHECK(c.formatSupport.size() == allFormats().size());
    CHECK(c.computeShaders);
    CHECK(c.vertexStorageBuffers);
    CHECK(c.timestampQueries);
    CHECK(c.maxBindingsPerStage.sampler == 16);
    CHECK(c.format(Format::RGBA16_FLOAT) == FormatCaps{true, true, true, true, false, true, true});
    CHECK(c.format(Format::RGBA32_FLOAT) == FormatCaps{true, false, true, true, false, true, false});
    CHECK(c.format(Format::D32_FLOAT) == FormatCaps{true, false, false, false, true, false, false});
    CHECK(c.format(Format::RGB32_FLOAT) == FormatCaps{false, false, false, false, false, true, false});
    CHECK(c.format(Format::RGBA8_UINT) == FormatCaps{true, false, true, false, false, true, false});
    CHECK(c.format(Format::D24_UNORM_S8_UINT) == FormatCaps{});
    CHECK(capsFrom({.mac2 = true, .float32Filter = true})->format(Format::RGBA32_FLOAT).mipGen);
    CHECK(capsFrom({.apple4 = true})->format(Format::RGBA32_FLOAT).blend); // Metal Feature Set Tables, see formatCaps
    // docs/caps and headless --dump-caps.
    auto back = capsFromJson(capsToJson(c, "a note"));
    REQUIRE_MESSAGE(back.has_value(), (back ? std::string() : back.error().message));
    for (const Format f : allFormats()) {
        CAPTURE(toString(f));
        CHECK(back->format(f) == c.format(f));
    }
    back->formatSupport = c.formatSupport; // the reader sorts the table by name
    CHECK(*back == c);
}

TEST_CASE("isDeviceLoss: removed access, a removed device and a page fault; every other error is a validation error") {
    CHECK(isDeviceLoss(commandBufferError(MTLCommandBufferErrorAccessRevoked)));
    CHECK(isDeviceLoss(commandBufferError(MTLCommandBufferErrorPageFault)));
#if TARGET_OS_OSX
    CHECK(isDeviceLoss(commandBufferError(MTLCommandBufferErrorDeviceRemoved)));
#endif
    CHECK_FALSE(isDeviceLoss(commandBufferError(MTLCommandBufferErrorInvalidResource)));
    CHECK_FALSE(isDeviceLoss(commandBufferError(MTLCommandBufferErrorOutOfMemory)));
    CHECK_FALSE(isDeviceLoss([NSError errorWithDomain:NSCocoaErrorDomain code:MTLCommandBufferErrorPageFault userInfo:nil]));
    CHECK_FALSE(isDeviceLoss(nil));
}

} // TEST_SUITE

TEST_SUITE("rhi.metal") {

TEST_CASE("the device: validation layer active, tier 2, native handles") {
    auto dev = device();
    const NativeHandles h = dev->nativeHandles();
    CHECK((h.backend == Backend::Metal));
    REQUIRE(h.metalDevice != nullptr);
    REQUIRE(h.metalQueue != nullptr);
    CHECK(h.vkDevice == nullptr);
    id<MTLDevice> mtl = (__bridge id<MTLDevice>)h.metalDevice;
    CHECK(validationLayerActive(mtl));
    const bool sameDevice = ((__bridge id<MTLCommandQueue>)h.metalQueue).device == mtl;
    CHECK(sameDevice);
    CHECK(dev->caps().tier == 2);
    CHECK(dev->caps().apiVersion.starts_with("MSL "));
    CHECK(dev->caps().apiVersion[4] >= '3'); // the shader libraries need MSL 3.0
    CHECK(dev->caps().adapterName == std::string(mtl.name.UTF8String));
    CHECK_FALSE(dev->caps().software);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("createDevice refuses an adapter index out of range and the Direct3D option --warp") {
    DeviceDesc d = currentBackend().desc;
    d.adapterIndex = 99;
    auto far = createDevice(d);
    REQUIRE_FALSE(far.has_value());
    CHECK(far.error().exitCode == 2);
    d.adapterIndex = 0;
    CHECK(createDevice(d).has_value());
    d.warp = true;
    auto warp = createDevice(d);
    REQUIRE_FALSE(warp.has_value());
    CHECK(warp.error().exitCode == 2);
}

TEST_CASE("texture upload and readback of every supported colour format is exact") {
    auto dev = device();
    int formats = 0;
    for (const Format f : allFormats()) {
        const FormatCaps& c = dev->caps().format(f);
        if (!c.sample || c.depth || isCompressed(f)) {
            continue;
        }
        CAPTURE(toString(f));
        TextureDesc td;
        td.width = 13; // odd: rows are padded in every copy path
        td.height = 5;
        td.mipLevels = 3;
        td.format = f;
        td.usage = TextureUsage::Sampled | TextureUsage::CopySrc;
        if (c.render) { // the table's claim, checked by the validation layer
            td.usage = td.usage | TextureUsage::RenderTarget;
        }
        const TextureData data(td);
        auto t = dev->createTexture(td, data.init);
        REQUIRE_MESSAGE(t.has_value(), (t ? std::string() : t.error().message));
        for (uint32_t mip = 0; mip < td.mipLevels; ++mip) {
            CAPTURE(mip);
            auto back = dev->readbackSubresource(*t, mip, 0);
            REQUIRE_MESSAGE(back.has_value(), (back ? std::string() : back.error().message));
            CHECK((*back == data.bytes[mip]));
        }
        dev->destroy(*t);
        ++formats;
    }
    MESSAGE(formats << " colour formats");
    CHECK(formats >= 14);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("readbackSubresource of mip 1, layer 3, of an array and of a cube") {
    auto dev = device();
    for (const bool cube : {false, true}) {
        CAPTURE(cube);
        TextureDesc td;
        td.width = td.height = 16;
        td.mipLevels = 3;
        td.arrayLayers = cube ? 6 : 5;
        td.cube = cube;
        td.usage = TextureUsage::Sampled | TextureUsage::CopySrc;
        TextureData data(td);
        // Source rows with padding: 80 bytes for 64.
        std::vector<std::byte> padded = pattern(80 * 16, 77);
        data.init[0] = {padded, 80};
        auto t = dev->createTexture(td, data.init);
        REQUIRE_MESSAGE(t.has_value(), (t ? std::string() : t.error().message));
        auto back = dev->readbackSubresource(*t, 1, 3);
        REQUIRE_MESSAGE(back.has_value(), (back ? std::string() : back.error().message));
        CHECK((*back == data.bytes[3 * 3 + 1]));
        auto first = dev->readbackSubresource(*t, 0, 0);
        REQUIRE(first.has_value());
        int wrongRows = 0;
        for (size_t y = 0; y < 16; ++y) {
            wrongRows += std::memcmp(first->data() + y * 64, padded.data() + y * 80, 64) != 0;
        }
        CHECK(wrongRows == 0);
        dev->destroy(*t);
    }
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("readback gives RGBA8 for RGBA and BGRA textures and refuses other formats") {
    auto dev = device();
    for (const Format f : {Format::RGBA8_UNORM, Format::BGRA8_SRGB, Format::R8_UNORM}) {
        CAPTURE(toString(f));
        TextureDesc td;
        td.width = td.height = 1;
        td.format = f;
        td.usage = TextureUsage::Sampled | TextureUsage::CopySrc;
        const std::byte texel[4] = {std::byte{10}, std::byte{20}, std::byte{30}, std::byte{40}};
        const SubresourceData init{texel, 0};
        auto t = dev->createTexture(td, {&init, 1});
        REQUIRE(t.has_value());
        auto img = dev->readback(*t);
        if (f == Format::R8_UNORM) {
            REQUIRE_FALSE(img.has_value());
            CHECK(img.error().exitCode == 2);
        } else {
            REQUIRE_MESSAGE(img.has_value(), (img ? std::string() : img.error().message));
            const bool bgra = f == Format::BGRA8_SRGB;
            CHECK((img->rgba8 == std::vector<uint8_t>{uint8_t(bgra ? 30 : 10), 20, uint8_t(bgra ? 10 : 30), 40}));
        }
        dev->destroy(*t);
    }
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("compressed textures of the supported families are created and filled, the others are refused") {
    auto dev = device();
    int created = 0;
    for (const Format f : allFormats()) {
        if (!isCompressed(f)) {
            continue;
        }
        CAPTURE(toString(f));
        TextureDesc td;
        td.width = td.height = 16;
        td.mipLevels = 5; // down to 1 x 1, smaller than a block
        td.format = f;
        const TextureData data(td);
        auto t = dev->createTexture(td, data.init);
        CHECK(t.has_value() == dev->caps().format(f).sample);
        if (t) {
            dev->destroy(*t);
            ++created;
        } else {
            CHECK(t.error().exitCode == 2);
        }
    }
    MESSAGE(created << " compressed formats");
    CHECK(created > 0);
    REQUIRE(dev->submitAndWait().has_value());
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("uploads larger than the staging ring, and more than it holds at once") {
    auto dev = device();
    TextureDesc td;
    td.width = 2048;
    td.height = 2048; // 16 MiB
    td.usage = TextureUsage::Sampled | TextureUsage::CopySrc;
    const TextureData big(td);
    auto t = dev->createTexture(td, big.init);
    REQUIRE_MESSAGE(t.has_value(), (t ? std::string() : t.error().message));
    td.width = td.height = 512; // 1 MiB each, 24 in a row without a wait
    std::vector<TextureHandle> small;
    std::vector<TextureData> data;
    for (uint32_t i = 0; i < 24; ++i) {
        data.emplace_back(td);
        std::fill(data.back().bytes[0].begin(), data.back().bytes[0].end(), static_cast<std::byte>(i + 1));
        const SubresourceData init{data.back().bytes[0], 0};
        auto s = dev->createTexture(td, {&init, 1});
        REQUIRE(s.has_value());
        small.push_back(*s);
    }
    auto back = dev->readbackSubresource(*t, 0, 0);
    REQUIRE(back.has_value());
    CHECK((*back == big.bytes[0]));
    for (size_t i = 0; i < small.size(); ++i) {
        CAPTURE(i);
        auto b = dev->readbackSubresource(small[i], 0, 0);
        REQUIRE(b.has_value());
        CHECK((*b == data[i].bytes[0]));
    }
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("wrong arguments are Error{2} before Metal sees them") {
    auto dev = device();
    const auto refused = [&](const TextureDesc& d, std::span<const SubresourceData> init = {}) {
        auto t = dev->createTexture(d, init);
        return !t.has_value() && t.error().exitCode == 2;
    };
    TextureDesc td;
    td.width = td.height = 8;
    CHECK(dev->createTexture(td).has_value());
    TextureDesc zero = td;
    zero.width = 0;
    CHECK(refused(zero));
    TextureDesc wide = td;
    wide.width = dev->caps().maxTexture2D + 1;
    CHECK(refused(wide));
    TextureDesc mips = td;
    mips.mipLevels = 5; // 8 x 8 has 4
    CHECK(refused(mips));
    TextureDesc cube = td;
    cube.cube = true;
    cube.arrayLayers = 5;
    CHECK(refused(cube));
    cube.arrayLayers = 6;
    cube.height = 4;
    CHECK(refused(cube));
    TextureDesc vertexOnly = td;
    vertexOnly.format = Format::RGB32_FLOAT;
    CHECK(refused(vertexOnly));
    TextureDesc d24 = td;
    d24.format = Format::D24_UNORM_S8_UINT;
    d24.usage = TextureUsage::DepthStencil;
    CHECK(refused(d24));
    TextureDesc depthColour = td;
    depthColour.format = Format::D32_FLOAT;
    depthColour.usage = TextureUsage::RenderTarget;
    CHECK(refused(depthColour));
    TextureDesc gen = td;
    gen.usage = TextureUsage::Sampled | TextureUsage::GenerateMips;
    CHECK(refused(gen)); // needs RenderTarget
    const std::byte few[8] = {};
    const SubresourceData tooSmall{few, 0};
    CHECK(refused(td, {&tooSmall, 1}));
    TextureDesc two = td;
    two.mipLevels = 2;
    CHECK(refused(two, {&tooSmall, 1})); // one of two subresources

    BufferDesc bd;
    CHECK_FALSE(dev->createBuffer(bd).has_value());
    bd.size = 4;
    CHECK_FALSE(dev->createBuffer(bd, few).has_value());
    bd.dynamic = true;
    bd.usage = BufferUsage::Index;
    CHECK_FALSE(dev->createBuffer(bd).has_value());
    bd.dynamic = false;
    bd.size = ~0ull;
    CHECK_FALSE(dev->createBuffer(bd).has_value());

    auto swapchain = dev->createSwapchain({});
    REQUIRE_FALSE(swapchain.has_value());
    CHECK(swapchain.error().message == "metal: createSwapchain without a native window (CAMetalLayer*)");
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("dynamic buffers: one update per frame, inside a frame only") {
    auto dev = device();
    BufferDesc bd;
    bd.size = 64;
    bd.usage = BufferUsage::Uniform;
    auto fixed = dev->createBuffer(bd);
    REQUIRE(fixed.has_value());
    bd.dynamic = true;
    auto dyn = dev->createBuffer(bd);
    REQUIRE(dyn.has_value());
    const std::byte bytes[65] = {};
    const std::span<const std::byte> all(bytes);
    CHECK_FALSE(dev->updateBuffer(*dyn, all.first(64)).has_value()); // no frame
    for (int frame = 0; frame < 3; ++frame) {
        dev->beginFrame();
        CHECK_FALSE(dev->updateBuffer(*fixed, all.first(4)).has_value());
        CHECK_FALSE(dev->updateBuffer(*dyn, all).has_value()); // 65 bytes
        CHECK(dev->updateBuffer(*dyn, all.first(4)).has_value());
        CHECK_FALSE(dev->updateBuffer(*dyn, all.first(4)).has_value()); // twice
        REQUIRE(dev->submitAndWait().has_value());
    }
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("allocTransient: aligned to 256, a ring of its own per frame in flight, null when full or outside a frame") {
    auto dev = device();
    CHECK_FALSE(dev->allocTransient(16).buffer);
    BufferBinding first[3];
    for (BufferBinding& b : first) {
        dev->beginFrame();
        b = dev->allocTransient(20);
        REQUIRE(b.buffer);
        REQUIRE(b.cpu != nullptr);
        std::memset(b.cpu, 0x5A, 20);
        const BufferBinding next = dev->allocTransient(300, 16);
        REQUIRE(next.buffer);
        CHECK(next.offset % 256 == 0);
        CHECK(next.offset >= b.offset + 20);
        CHECK(next.cpu == b.cpu + (next.offset - b.offset));
        CHECK_FALSE(dev->allocTransient(1ull << 30).buffer);
        REQUIRE(dev->submitAndWait().has_value());
    }
    CHECK(first[0].cpu != first[1].cpu); // frames in flight = 2
    CHECK(first[0].cpu == first[2].cpu);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("createShader takes a metallib of the committed MSL and refuses everything else") {
    auto dev = device();
    auto vs = dev->createShader(metallib("pbr.VSMain.metallib", "VSMain", ShaderStage::Vertex));
    REQUIRE_MESSAGE(vs.has_value(), (vs ? std::string() : vs.error().message));
    auto ps = dev->createShader(metallib("pbr.PSMain.metallib", "PSMain", ShaderStage::Fragment));
    REQUIRE_MESSAGE(ps.has_value(), (ps ? std::string() : ps.error().message));
    dev->destroy(*vs);
    dev->destroy(*ps);
    auto wrongStage = dev->createShader(metallib("pbr.VSMain.metallib", "VSMain", ShaderStage::Fragment));
    REQUIRE_FALSE(wrongStage.has_value());
    CHECK(wrongStage.error().exitCode == 2);
    auto two = dev->createShader(metallib("two_functions.metallib", "VSMain", ShaderStage::Vertex));
    REQUIRE_FALSE(two.has_value());
    CHECK(two.error().exitCode == 2);
    ShaderBlob spirv = metallib("pbr.VSMain.metallib", "VSMain", ShaderStage::Vertex);
    spirv.backend = Backend::Vulkan;
    auto wrongBackend = dev->createShader(spirv);
    REQUIRE_FALSE(wrongBackend.has_value());
    CHECK(wrongBackend.error().exitCode == 2);
    // A failed creation inside Metal is counted: exit 4 now and at the end of the frame.
    ShaderBlob text = spirv;
    text.backend = Backend::Metal;
    text.code.assign(64, 0x5A);
    auto notALibrary = dev->createShader(text);
    REQUIRE_FALSE(notALibrary.has_value());
    CHECK(notALibrary.error().exitCode == 2);
    ShaderBlob garbage = metallib("pbr.VSMain.metallib", "VSMain", ShaderStage::Vertex);
    garbage.code.resize(100); // cut off after the header
    CHECK(dev->validationErrorCount() == 0);
    auto bad = dev->createShader(garbage);
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().exitCode == 4);
    CHECK(dev->validationErrorCount() == 1);
    auto end = dev->submitAndWait();
    REQUIRE_FALSE(end.has_value());
    CHECK(end.error().exitCode == 4);
}

TEST_CASE("createSampler takes every filter, address mode and anisotropy") {
    auto dev = device();
    for (const Filter f : {Filter::Nearest, Filter::Linear}) {
        for (const AddressMode a : {AddressMode::Repeat, AddressMode::ClampToEdge, AddressMode::MirroredRepeat}) {
            for (const uint32_t aniso : {0u, 1u, 16u, 64u}) {
                SamplerDesc sd;
                sd.minFilter = sd.magFilter = sd.mipFilter = f;
                sd.addressU = sd.addressV = sd.addressW = a;
                sd.maxAnisotropy = aniso;
                sd.maxLod = f == Filter::Nearest ? 0.25f : kNoLodClamp;
                auto s = dev->createSampler(sd);
                REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
                dev->destroy(*s);
            }
        }
    }
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("gpuFrameMs: 0 before the first frame, > 0 after a frame with work") {
    auto dev = device();
    CHECK(dev->gpuFrameMs() == 0.0);
    TextureDesc td;
    td.width = td.height = 1024;
    td.usage = TextureUsage::RenderTarget;
    auto t = dev->createTexture(td);
    REQUIRE(t.has_value());
    ICommandList& cmd = dev->beginFrame();
    ColorAttachment ca;
    ca.texture = *t;
    RenderPassDesc rp;
    rp.colors.push_back(ca);
    cmd.beginRenderPass(rp);
    cmd.endRenderPass();
    REQUIRE(dev->submitAndWait().has_value());
    MESSAGE("gpuFrameMs " << dev->gpuFrameMs());
    CHECK(dev->gpuFrameMs() > 0.0);
    CHECK(dev->gpuFrameMs() < 10000.0);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("100 frames with a new texture each do not grow the allocated size by more than 10 %") {
    auto dev = device();
    id<MTLDevice> mtl = (__bridge id<MTLDevice>)dev->nativeHandles().metalDevice;
    TextureDesc td;
    td.width = td.height = 1024; // 4 MiB
    const TextureData data(td);
    NSUInteger before = 0, alive = 0, after = 0;
    // Metal releases what a completed command buffer retained on a thread of its own, some time after the wait. A leak of
    // 100 textures never gets below the limit.
    const auto settled = [&](NSUInteger limit) {
        for (int i = 0; i < 200 && mtl.currentAllocatedSize > limit; ++i) {
            [NSThread sleepForTimeInterval:0.01];
        }
        return mtl.currentAllocatedSize;
    };
    for (int frame = 0; frame < 105; ++frame) {
        dev->beginFrame();
        auto t = dev->createTexture(td, data.init);
        REQUIRE_MESSAGE(t.has_value(), (t ? std::string() : t.error().message));
        alive = mtl.currentAllocatedSize;
        dev->destroy(*t);
        REQUIRE(dev->submitAndWait().has_value());
        if (frame == 4) {
            before = settled(alive - 4u * 1024u * 1024u); // the rings exist now
        }
    }
    after = settled(before);
    MESSAGE("currentAllocatedSize after 5 frames " << before << ", after 105 " << after << ", with one texture " << alive);
    CHECK(alive >= after + 4u * 1024u * 1024u); // the counter sees a texture
    CHECK(double(after) <= double(before) * 1.1);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("a texture destroyed in the open frame stays alive until the frame has completed") {
    auto dev = device();
    TextureDesc td;
    td.width = td.height = 64;
    td.usage = TextureUsage::RenderTarget;
    for (int i = 0; i < 4; ++i) {
        auto t = dev->createTexture(td);
        REQUIRE(t.has_value());
        ICommandList& cmd = dev->beginFrame();
        ColorAttachment ca;
        ca.texture = *t;
        RenderPassDesc rp;
        rp.colors.push_back(ca);
        cmd.beginRenderPass(rp);
        cmd.endRenderPass();
        dev->destroy(*t);
        REQUIRE(dev->submitAndWait().has_value());
    }
    // A device that is closed inside a frame must end its encoder and leave nothing in flight.
    auto t = dev->createTexture(td);
    REQUIRE(t.has_value());
    ICommandList& cmd = dev->beginFrame();
    ColorAttachment ca;
    ca.texture = *t;
    RenderPassDesc rp;
    rp.colors.push_back(ca);
    cmd.beginRenderPass(rp);
    CHECK(dev->validationErrorCount() == 0);
    dev.reset();
}

} // TEST_SUITE

TEST_SUITE("rhi.metal.nolayer") {

TEST_CASE("createDevice with validation is exit 4 when MTL_DEBUG_LAYER was not set; without validation it works") {
    DeviceDesc d;
    d.backend = Backend::Metal;
    auto dev = createDevice(d);
    REQUIRE_FALSE(dev.has_value());
    CHECK(dev.error().exitCode == 4);
    CHECK(dev.error().message ==
          "metal: MTL_DEBUG_LAYER is not active; it must be set before the first MTLDevice (a program that embeds the engine "
          "sets it itself)");
    d.validation = false;
    auto plain = createDevice(d);
    REQUIRE_MESSAGE(plain.has_value(), (plain ? std::string() : plain.error().message));
    CHECK((*plain)->validationErrorCount() == 0);
}

} // TEST_SUITE
