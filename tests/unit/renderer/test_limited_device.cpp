// The renderer on a tier 1 / tier 2 device with the limits of a minimum GLES 3.2 device (plan F10 Task 13, section 1.3), from
// docs/caps/gles32-minimum.json: no storage buffers in the vertex stage, 4 in a compute shader, no filterable 32-bit float.
// LimitedDevice.h refuses what these limits forbid, so a draw that takes the wrong path fails here and not on the first such
// device. Suite gles, on OpenGL ES 3.2 only: a driver with fewer fragment storage buffers than the tier 1 shaders need, and one
// that cannot render into a float format (plan F10 Task 14b).
//
//   renderer_limited_device_tests --backend=vulkan|d3d11|d3d12|webgpu|gles-es320 [doctest options]
//                                                                    (ctest unit.renderer.limited_device.<backend>)
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "DirectScene.h"
#include "LimitedDevice.h"
#include "RendererTestMain.h"
#include "renderer/Capabilities.h"
#include "renderer/Ibl.h"
#include "renderer/Splats.h"
#if defined(ENG_RHI_HAS_GLES)
#include "rhi/gles/GlesTesting.h"
#endif

#include <cmath>
#include <iterator>

using namespace facade_test;
using eng::test::LimitedDevice;
namespace rhi = eng::rhi;
namespace ibl = eng::renderer::ibl;

int main(int argc, char** argv) {
    std::vector<char*> args(argv, argv + argc);
    std::string noGles = "--test-suite-exclude=gles";
    if (std::find(args.begin(), args.end(), std::string_view("--backend=gles-es320")) == args.end()) {
        std::printf("not run: suite gles, for --backend=gles-es320\n");
        args.push_back(noGles.data());
    }
    return eng::test::rendererTestMain(int(args.size()), args.data(), "renderer_limited_device_tests",
                                       {"vulkan", "d3d11", "d3d12", "webgpu", "gles-es320"}, g_desc);
}

namespace {

rhi::DeviceDesc deviceDesc() {
    rhi::DeviceDesc dd;
    dd.backend = g_desc.backend;
    dd.warp = g_desc.warp;
    dd.gpuValidation = g_desc.gpuValidation;
    dd.glesVersionCap = g_desc.glesVersionCap;
    return dd;
}
std::unique_ptr<rhi::IDevice> device() {
    auto d = rhi::createDevice(deviceDesc());
    REQUIRE_MESSAGE(d.has_value(), (d ? std::string() : d.error().message));
    return std::move(*d);
}

const rhi::DeviceCaps& minimum() {
    static const rhi::DeviceCaps caps = [] {
        std::ifstream in(u8(ENG_TEST_CAPS_DIR) / "gles32-minimum.json", std::ios::binary);
        auto c = rhi::capsFromJson(std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()));
        REQUIRE_MESSAGE(c.has_value(), (c ? std::string() : c.error().message));
        return std::move(*c);
    }();
    return caps;
}

// What both the device and the minimum device have. Backend, tier and names stay those of the device: they choose the shaders.
rhi::DeviceCaps limited(rhi::DeviceCaps c) {
    const rhi::DeviceCaps& m = minimum();
    const auto least = [](auto& value, auto limit) { value = std::min<std::remove_reference_t<decltype(value)>>(value, limit); };
    least(c.maxTexture2D, m.maxTexture2D);
    least(c.maxCubeSize, m.maxCubeSize);
    least(c.maxColorAttachments, m.maxColorAttachments);
    least(c.maxVertexAttributes, m.maxVertexAttributes);
    least(c.maxUniformBufferBytes, m.maxUniformBufferBytes);
    least(c.maxSamplerAnisotropy, m.maxSamplerAnisotropy);
    least(c.maxBindingsPerStage.cbuffer, m.maxBindingsPerStage.cbuffer);
    least(c.maxBindingsPerStage.texture, m.maxBindingsPerStage.texture);
    least(c.maxBindingsPerStage.sampler, m.maxBindingsPerStage.sampler);
    least(c.maxBindingsPerStage.storage, m.maxBindingsPerStage.storage);
    least(c.maxStorageBuffers.vertex, m.maxStorageBuffers.vertex);
    least(c.maxStorageBuffers.fragment, m.maxStorageBuffers.fragment);
    least(c.maxStorageBuffers.compute, m.maxStorageBuffers.compute);
    least(c.maxStorageBuffers.combined, m.maxStorageBuffers.combined);
    for (bool rhi::DeviceCaps::* has :
         {&rhi::DeviceCaps::computeShaders, &rhi::DeviceCaps::storageBuffers, &rhi::DeviceCaps::vertexStorageBuffers,
          &rhi::DeviceCaps::bc, &rhi::DeviceCaps::bc6h7, &rhi::DeviceCaps::etc2, &rhi::DeviceCaps::astc,
          &rhi::DeviceCaps::float16, &rhi::DeviceCaps::waveOps, &rhi::DeviceCaps::rayTracing, &rhi::DeviceCaps::bindless,
          &rhi::DeviceCaps::timestampQueries}) {
        c.*has = c.*has && m.*has;
    }
    for (auto& [format, f] : c.formatSupport) {
        for (bool rhi::FormatCaps::* has :
             {&rhi::FormatCaps::sample, &rhi::FormatCaps::filter, &rhi::FormatCaps::render, &rhi::FormatCaps::blend,
              &rhi::FormatCaps::depth, &rhi::FormatCaps::vertex, &rhi::FormatCaps::mipGen}) {
            f.*has = f.*has && m.format(format).*has;
        }
    }
    c.msaaSampleCounts &= m.msaaSampleCounts;
    return c;
}

// The caps of the device but for two limits that change the picture on every path: the anisotropic filter and the largest
// texture (the size of the shadow maps).
rhi::DeviceCaps samePicture(rhi::DeviceCaps c) {
    c.maxTexture2D = std::min(c.maxTexture2D, minimum().maxTexture2D);
    c.maxSamplerAnisotropy = std::min(c.maxSamplerAnisotropy, minimum().maxSamplerAnisotropy);
    return c;
}

// Pixels with a channel that differs by more than 8 of 255.
size_t different(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    REQUIRE(a.size() == b.size());
    size_t n = 0;
    for (size_t i = 0; i < a.size(); i += 4) {
        bool d = false;
        for (size_t k = 0; k < 3; ++k) {
            d = d || std::abs(int(a[i + k]) - int(b[i + k])) > 8;
        }
        n += d;
    }
    return n;
}
size_t distinctPixels(const std::vector<uint8_t>& a) {
    std::vector<uint32_t> v(a.size() / 4);
    std::memcpy(v.data(), a.data(), a.size());
    std::sort(v.begin(), v.end());
    return size_t(std::unique(v.begin(), v.end()) - v.begin());
}

float fromHalf(uint16_t h) {
    const int e = (h >> 10) & 31, m = h & 1023;
    const float v = e == 0 ? std::ldexp(float(m), -24) : e == 31 ? INFINITY : std::ldexp(float(1024 + m), e - 25);
    return (h & 0x8000) != 0 ? -v : v;
}

} // namespace

TEST_CASE("skinning, morphing, instancing, shadows and splats draw the same picture without vertex storage buffers") {
    struct Case {
        const char* name;
        std::filesystem::path file;
        double time;
    };
    const auto assets = u8(ENG_TEST_ASSET_DIR);
    const Case cases[] = {{"CesiumMan", sample("CesiumMan"), 0.5},
                          {"MorphStressTest", sample("MorphStressTest"), 0.5},
                          {"instances_grid", assets / "f08" / "instances_grid.gltf", 0.0},
                          {"many_10k", assets / "f06b" / "many_10k.glb", 0.0}};
    auto dev = device();
    LimitedDevice reference(*dev, samePicture(dev->caps()));
    for (const Case& c : cases) {
        CAPTURE(c.name);
        DirectScene full(reference, c.file);
        const std::vector<uint8_t> want = full.render(c.time);
        full.close();
        CHECK(distinctPixels(want) > 100);
        LimitedDevice small(*dev, limited(dev->caps()));
        {
            DirectScene s(small, c.file);
            const std::vector<uint8_t> got = s.render(c.time);
            const size_t n = different(got, want);
            MESSAGE(std::string(c.name) << ": " << n << " of " << got.size() / 4 << " pixels differ by more than 8 / 255");
            CHECK(n <= got.size() / 4 / 1000);
            s.close();
        }
        CHECK(small.computePipelines == 0);
    }
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("TAA, SSAO, bloom and the motion vectors of a CPU-deformed draw need no vertex storage buffers") {
    auto dev = device();
    const auto twoFrames = [](rhi::IDevice& d) {
        DirectScene s(d, sample("CesiumMan"));
        s.settings.taa = true; // FacadeTestUtil.h switches the default off
        s.settings.taaSamples = 8;
        s.settings.bloomQuality = 2;
        s.frame.ssao = true;
        s.render(0.5);
        CHECK(s.mr->lastMovedDraws() == 0);
        std::vector<uint8_t> image = s.render(0.525);
        CHECK(s.mr->lastMovedDraws() == 1);
        s.close();
        return image;
    };
    LimitedDevice reference(*dev, samePicture(dev->caps()));
    const std::vector<uint8_t> want = twoFrames(reference);
    CHECK(distinctPixels(want) > 100);
    LimitedDevice small(*dev, limited(dev->caps()));
    const std::vector<uint8_t> got = twoFrames(small);
    const size_t n = different(got, want);
    MESSAGE(n << " of " << got.size() / 4 << " pixels differ by more than 8 / 255");
    CHECK(n <= got.size() / 4 / 1000);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("the CPU sort of a device without the storage buffers of the GPU sort has the budget of T0") {
    auto dev = device();
    CHECK(eng::renderer::splatBudget(dev->caps()) == uint32_t(eng::renderer::splatCVars().maxSplats->getInt()));
    CHECK(eng::renderer::splatBudget(limited(dev->caps())) == uint32_t(eng::renderer::splatCVars().t0MaxSplats->getInt()));
}

TEST_CASE("the 16-bit IBL has the values of the 32-bit one") {
    auto dev = device();
    REQUIRE((ibl::iblFormat(dev->caps()) == rhi::Format::RGBA32_FLOAT));
    LimitedDevice small(*dev, limited(dev->caps()));
    REQUIRE((ibl::iblFormat(small.caps()) == rhi::Format::RGBA16_FLOAT));
    auto pano = ibl::loadHdr(u8(ENG_TEST_ASSET_DIR) / "environments" / "Cannon_Exterior.hdr");
    REQUIRE_MESSAGE(pano.has_value(), (pano ? std::string() : pano.error().message));
    pano->rgb[0] = 1.0e6f; // above the largest half: the 16-bit texture gets 65504, not infinity
    ibl::Params p;
    p.textureSize = 32;
    p.lowestMipLevel = 2;
    p.ggxSampleCount = p.lambertianSampleCount = 64;
    p.lutResolution = 64;
    p.lutSampleCount = 64;
    const auto dir = u8(ENG_TEST_SHADER_LIB_DIR);

    // `half`: the texels of `a` are 16-bit, those of `b` 32-bit. The largest |a - b| / max(1, |b|) where b is a finite half.
    const auto worst = [&](rhi::TextureHandle a, rhi::TextureHandle b, uint32_t mip, uint32_t layer) {
        auto h = dev->readbackSubresource(a, mip, layer), f = dev->readbackSubresource(b, mip, layer);
        REQUIRE(h.has_value());
        REQUIRE(f.has_value());
        REQUIRE(h->size() * 2 == f->size());
        double w = 0;
        for (size_t i = 0; i < f->size() / 4; ++i) {
            uint16_t bits = 0;
            float want = 0;
            std::memcpy(&bits, h->data() + i * 2, 2);
            std::memcpy(&want, f->data() + i * 4, 4);
            const float got = fromHalf(bits);
            REQUIRE(std::isfinite(got));
            w = std::max(w, std::abs(double(got) - double(want)) / std::max(1.0, std::abs(double(want))));
        }
        return w;
    };
    const auto compare = [&](const ibl::GpuIbl& a, const ibl::GpuIbl& b) {
        for (uint32_t face = 0; face < 6; ++face) {
            for (uint32_t mip = 0; mip < p.ggxLevels(); ++mip) {
                CHECK(worst(a.specular, b.specular, mip, face) <= 2.0 / 255.0);
            }
            CHECK(worst(a.irradiance, b.irradiance, 0, face) <= 2.0 / 255.0);
        }
        CHECK(worst(a.lut, b.lut, 0, 0) <= 0.001);
        CHECK(worst(a.charlieLut, b.charlieLut, 0, 0) <= 0.001);
        CHECK(worst(a.charlie, b.charlie, 0, 0) <= 2.0 / 255.0);
    };

    ibl::Panorama clamped = *pano; // what the 16-bit panorama holds
    clamped.rgb[0] = 65504.0f;
    auto a = ibl::buildGpu(small, dir, *pano, p, true, true);
    REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
    auto b = ibl::buildGpu(*dev, dir, clamped, p, true, true);
    REQUIRE_MESSAGE(b.has_value(), (b ? std::string() : b.error().message));
    compare(*a, *b);

    // upload(): the CPU path.
    const ibl::Cube source = ibl::panoramaToCube(clamped, p.textureSize);
    ibl::Cube ggx = ibl::cubeMapToGGX(source, p);
    const ibl::Cube lambert = ibl::cubeMapToLambertian(source, p);
    const std::vector<float> lut = ibl::sampleGGXLut(p);
    const ibl::SheenData sheen{ibl::cubeMapToSheen(source, p), ibl::sampleCharlieLut(p)};
    auto cb = ibl::upload(*dev, ggx, lambert, lut, p.lutResolution, p.mipmapLevels(), true, &sheen);
    auto ca = ibl::upload(small, ggx, lambert, lut, p.lutResolution, p.mipmapLevels(), true, &sheen);
    REQUIRE_MESSAGE(ca.has_value(), (ca ? std::string() : ca.error().message));
    REQUIRE(cb.has_value());
    compare(*ca, *cb);
    for (ibl::GpuIbl* g : {&*a, &*b, &*ca, &*cb}) {
        ibl::destroy(*dev, *g);
    }
    REQUIRE(dev->submitAndWait().has_value());
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("a readback of another size than the table is an error of buildGpu") {
    auto dev = device();
    LimitedDevice wrong(*dev, dev->caps());
    ibl::Panorama pano;
    pano.width = 2;
    pano.height = 1;
    pano.rgb.assign(6, 1.0f);
    ibl::Params p;
    p.textureSize = 32;
    p.lowestMipLevel = 2;
    p.ggxSampleCount = p.lambertianSampleCount = p.lutSampleCount = 16;
    p.lutResolution = 64;
    for (const int extra : {-16, 16, 0}) {
        CAPTURE(extra);
        wrong.readbackExtra = extra;
        ibl::LutTexels luts;
        auto built = ibl::buildGpu(wrong, u8(ENG_TEST_SHADER_LIB_DIR), pano, p, true, true, &luts);
        CHECK(built.has_value() == (extra == 0));
        if (built) {
            ibl::destroy(*dev, *built);
        } else {
            CHECK(built.error().message == std::format("IBL: the readback of a table has {} bytes, not 65536", 65536 + extra));
        }
    }
    REQUIRE(dev->submitAndWait().has_value());
    CHECK(dev->validationErrorCount() == 0);
}

#if defined(ENG_RHI_HAS_GLES)
TEST_SUITE("gles") {

// Plan F10, "For 13-G": every tier 1 `pbr` shader declares 3 storage buffers in the fragment stage. A device with 2 is a tier 0
// device and draws the picture of OpenGL ES 3.0.
TEST_CASE("a driver with 2 storage buffers in the fragment stage renders on the OpenGL ES 3.0 path, and the row has the count") {
    rhi::DeviceDesc dd = deviceDesc();
    dd.glesVersionCap = 0;
    rhi::GlesDriverClaims claims;
    claims.fragmentStorageBlocks = 2;
    auto two = rhi::createGlesDeviceAs(dd, claims);
    REQUIRE_MESSAGE(two.has_value(), (two ? std::string() : two.error().message));
    dd.glesVersionCap = 300;
    auto es300 = rhi::createDevice(dd);
    REQUIRE_MESSAGE(es300.has_value(), (es300 ? std::string() : es300.error().message));
    REQUIRE((*two)->caps().tier == 0);

    bool found = false;
    eng::CVarRegistry& cvars = eng::CVarRegistry::get();
    REQUIRE(cvars.set("r.Lighting.Clustered", "1", eng::CVarSource::Console)); // the F8 pins have 0
    for (const eng::FeatureStatus& f : eng::renderer::resolveCapabilities({(*two)->caps(), nullptr, {}})) {
        if (f.feature == "clustered lighting") {
            found = true;
            CHECK((f.state == eng::FeatureState::Fallback));
            CHECK(f.detail == "forward, 8 lights: 2 storage buffers per fragment stage, 3 needed");
        }
    }
    CHECK(found);
    REQUIRE(cvars.set("r.Lighting.Clustered", "0", eng::CVarSource::Console));

    const auto assets = u8(ENG_TEST_ASSET_DIR);
    const std::pair<std::filesystem::path, double> scenes[] = {{sample("CesiumMan"), 0.5}, // joints in a uniform array
                                                               {sample("MorphStressTest"), 0.5},
                                                               {assets / "f08" / "instances_grid.gltf", 0.0},
                                                               {assets / "f03" / "lights" / "spot.gltf", 0.0},
                                                               {assets / "f06b" / "many_10k.glb", 0.0}};
    for (const auto& [file, time] : scenes) {
        const std::string name = file.filename().string();
        CAPTURE(name);
        const auto draw = [&, at = time](rhi::IDevice& d) {
            DirectScene s(d, file);
            std::vector<uint8_t> image = s.render(at);
            s.close();
            return image;
        };
        const std::vector<uint8_t> want = draw(**es300);
        CHECK(distinctPixels(want) > 100);
        CHECK(different(draw(**two), want) == 0);
    }
    CHECK((*two)->validationErrorCount() == 0);
    CHECK((*es300)->validationErrorCount() == 0);
}

// Plan F10 Task 14b: the environment is filtered in fragment passes where the context can render into a float format.
TEST_CASE("OpenGL ES 3.0 filters an environment on the GPU, and without a renderable float format on the CPU: the same picture") {
    rhi::DeviceDesc dd = deviceDesc();
    dd.glesVersionCap = 300;
    auto full = rhi::createDevice(dd);
    REQUIRE_MESSAGE(full.has_value(), (full ? std::string() : full.error().message));
    rhi::GlesDriverClaims claims;
    claims.noExtensions = true;
    auto bare = rhi::createGlesDeviceAs(dd, claims);
    REQUIRE_MESSAGE(bare.has_value(), (bare ? std::string() : bare.error().message));
    REQUIRE(!(*bare)->caps().format(rhi::Format::RGBA16_FLOAT).render);

    eng::CVarRegistry& cvars = eng::CVarRegistry::get();
    const std::string before(cvars.find("r.IBL.Environment")->getString());
    REQUIRE(cvars.set("r.IBL.Environment", "Cannon_Exterior", eng::CVarSource::Console));
    const auto row = [](rhi::IDevice& d) {
        for (const eng::FeatureStatus& f : eng::renderer::resolveCapabilities({d.caps(), nullptr, {}})) {
            if (f.feature == "IBL") {
                return f;
            }
        }
        return eng::FeatureStatus{};
    };
    const eng::FeatureStatus on = row(**full), off = row(**bare);
    REQUIRE(cvars.set("r.IBL.Environment", before, eng::CVarSource::Console));
    CHECK((on.state == eng::FeatureState::On));
    CHECK(on.detail == "GPU prefilter");
    CHECK((off.state == eng::FeatureState::Fallback));
    CHECK(off.detail == "CPU prefilter: no float format to render into");

    eng::renderer::EnvironmentDesc environment;
    environment.source = std::string(ENG_TEST_ASSET_DIR) + "/environments/Cannon_Exterior.hdr";
    environment.params.textureSize = 32;
    environment.params.lowestMipLevel = 2;
    environment.params.ggxSampleCount = environment.params.lambertianSampleCount = 64;
    environment.params.lutResolution = environment.params.lutSampleCount = 64;
    for (const std::string name : {"MetalRoughSpheresNoTextures", "SheenCloth"}) { // base key; LAYER: the Charlie cube and the merged tables
        CAPTURE(name);
        const auto draw = [&](rhi::IDevice& d) {
            LimitedDevice same(d, samePicture(d.caps()));
            DirectScene s(same, sample(name.c_str()));
            const auto set = s.mr->setEnvironment(environment);
            REQUIRE_MESSAGE(set.has_value(), (set ? std::string() : set.error().message));
            std::vector<uint8_t> image = s.render(0.0);
            s.close();
            return image;
        };
        const std::vector<uint8_t> want = draw(**full), got = draw(**bare);
        CHECK(distinctPixels(want) > 100);
        const size_t n = different(got, want);
        MESSAGE(name << ": " << n << " of " << got.size() / 4 << " pixels differ by more than 8 / 255, the largest by "
                                  << maxDifference(got, want));
        CHECK(n <= got.size() / 4 / 1000);
    }
    CHECK((*full)->validationErrorCount() == 0);
    CHECK((*bare)->validationErrorCount() == 0);
}

} // TEST_SUITE
#endif
