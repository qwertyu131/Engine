// The renderer on a tier 1 / tier 2 device with the limits of a minimum GLES 3.2 device (plan F10 Task 13, section 1.3): no
// storage buffers in the vertex stage, 4 in a compute shader, no filterable 32-bit float. LimitedDevice.h refuses what these
// limits forbid, so a draw that takes the wrong path fails here and not on the first such device.
//
//   renderer_limited_device_tests --backend=vulkan|d3d11|d3d12|webgpu [doctest options]
//                                                                    (ctest unit.renderer.limited_device.<backend>)
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "DirectScene.h"
#include "LimitedDevice.h"
#include "RendererTestMain.h"
#include "renderer/Ibl.h"
#include "renderer/Splats.h"

#include <cmath>

using namespace facade_test;
using eng::test::LimitedDevice;
namespace rhi = eng::rhi;
namespace ibl = eng::renderer::ibl;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_limited_device_tests", {"vulkan", "d3d11", "d3d12", "webgpu"}, g_desc);
}

namespace {

std::unique_ptr<rhi::IDevice> device() {
    rhi::DeviceDesc dd;
    dd.backend = g_desc.backend;
    dd.warp = g_desc.warp;
    dd.gpuValidation = g_desc.gpuValidation;
    auto d = rhi::createDevice(dd);
    REQUIRE_MESSAGE(d.has_value(), (d ? std::string() : d.error().message));
    return std::move(*d);
}

rhi::DeviceCaps limited(rhi::DeviceCaps c) {
    c.vertexStorageBuffers = false;
    c.maxStorageBuffers = {0, 4, 4, 4};
    for (auto& [format, f] : c.formatSupport) {
        if (format == rhi::Format::RGBA32_FLOAT) {
            f.filter = f.blend = false;
        }
    }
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
    for (const Case& c : cases) {
        CAPTURE(c.name);
        DirectScene full(*dev, c.file);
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
    const std::vector<uint8_t> want = twoFrames(*dev);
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
