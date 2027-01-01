// The filter of an environment in fragment passes on OpenGL ES (plan F10 Task 14b): Ibl.cpp buildGpu against IblCpu.cpp, natively
// and in Firefox. The bounds are those of test_reference_mode.cpp, where the other backends are compared.
//
//   renderer_ibl_fragment_tests --backend=gles-es300|gles-es320 [doctest options]
//                               (ctest unit.renderer.ibl.fragment.<backend>, web.renderer.ibl.fragment.webgl2)
#define DOCTEST_CONFIG_IMPLEMENT
#include "../common/CrashReport.h"
#include "renderer/DeviceLimits.h"
#include "renderer/Ibl.h"
#include "rhi/Rhi.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rhi = eng::rhi;
namespace ibl = eng::renderer::ibl;

namespace {

int g_glesVersion = 300;

std::filesystem::path u8(std::string_view s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

rhi::DeviceDesc deviceDesc() {
    rhi::DeviceDesc dd;
    dd.backend = rhi::Backend::GLES;
    dd.glesVersionCap = g_glesVersion;
    return dd;
}

template <class T>
T must(eng::Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}

ibl::Params smallParams() { // those of test_reference_mode.cpp: the CPU path stays short in Debug
    ibl::Params p;
    p.textureSize = 64;
    p.ggxSampleCount = 128;
    p.lambertianSampleCount = 256;
    p.lutResolution = 64;
    p.lutSampleCount = 128;
    return p;
}

// The rgb of every texel: |a - b| / max(1, |b|).
struct Diff {
    double worst = 0.0, sum = 0.0;
    size_t values = 0;
    double mean() const { return sum / double(std::max<size_t>(values, 1)); }
};
void compare(Diff& d, std::span<const float> gpu, std::span<const float> cpu) {
    REQUIRE(gpu.size() == cpu.size());
    size_t bad = 0;
    for (size_t i = 0; i < cpu.size(); ++i) {
        if (i % 4 == 3) {
            continue;
        }
        bad += !std::isfinite(gpu[i]);
        const double e = std::abs(double(gpu[i]) - double(cpu[i])) / std::max(1.0, std::abs(double(cpu[i])));
        d.worst = std::max(d.worst, e);
        d.sum += e;
        ++d.values;
    }
    CHECK(bad == 0);
}

struct Bench {
    std::unique_ptr<rhi::IDevice> dev = must(rhi::createDevice(deviceDesc()));

    std::vector<float> texels(rhi::TextureHandle t, uint32_t mip, uint32_t face) {
        const std::vector<std::byte> bytes = must(dev->readbackSubresource(t, mip, face));
        std::vector<float> v(bytes.size() / 4);
        std::memcpy(v.data(), bytes.data(), bytes.size());
        return v;
    }
    ibl::GpuIbl build(const ibl::Panorama& pano, const ibl::Params& p) {
        REQUIRE((ibl::iblFormat(dev->caps()) == rhi::Format::RGBA32_FLOAT));
        return must(ibl::buildGpu(*dev, u8(ENG_TEST_SHADER_LIB_DIR), pano, p, /*copySrc=*/true, /*sheen=*/true));
    }
    void end(ibl::GpuIbl& g) {
        ibl::destroy(*dev, g);
        REQUIRE(dev->submitAndWait().has_value());
        CHECK(dev->validationErrorCount() == 0);
    }
};

constexpr double kTexel = 2.0 / 255.0; // every texel of the GGX and Lambertian cubes and of the tables
constexpr double kSheenMean = 1.0 / 255.0; // the mean of a mip of the Charlie cube

void comparePaths(const std::string& name, const ibl::Panorama& pano, const ibl::Params& p) {
    CAPTURE(name);
    const ibl::Cube source = ibl::panoramaToCube(pano, p.textureSize);
    const ibl::Cube lambert = ibl::cubeMapToLambertian(source, p);
    const ibl::Cube ggx = ibl::cubeMapToGGX(source, p);
    const ibl::Cube charlie = ibl::cubeMapToSheen(source, p);
    Bench b;
    ibl::GpuIbl gpu = b.build(pano, p);
    CHECK(gpu.mipCount == p.mipmapLevels());
    const auto level = [&](const ibl::Cube& cpu, rhi::TextureHandle t, uint32_t mip) {
        Diff d;
        const size_t n = cpu.levels[mip].size() / 6;
        for (uint32_t face = 0; face < 6; ++face) {
            compare(d, b.texels(t, mip, face), std::span(cpu.levels[mip]).subspan(face * n, n));
        }
        return d;
    };
    const auto print = [&](const std::string& what, uint32_t mip, const Diff& d) {
        MESSAGE(name << ": " << what << " level " << mip << ": worst " << d.worst * 255.0 << " / 255, mean " << d.mean() * 255.0);
    };
    const Diff irradiance = level(lambert, gpu.irradiance, 0);
    print("Lambertian", 0, irradiance);
    CHECK(irradiance.worst <= kTexel);
    REQUIRE(ggx.levels.size() == p.ggxLevels());
    for (uint32_t mip = 0; mip < p.ggxLevels(); ++mip) {
        const Diff specular = level(ggx, gpu.specular, mip), sheen = level(charlie, gpu.charlie, mip);
        print("GGX", mip, specular);
        print("Charlie", mip, sheen);
        CHECK(specular.worst <= kTexel);
        CHECK(sheen.mean() <= kSheenMean);
    }
    b.end(gpu);
}

// Another colour in every direction and a sun of 60, so that a wrong face, a turned face or a wrong mip shows. The sun has a soft
// edge: a GPU filters with weights of 8 bits, so a step of 60 between two texels alone gives 60 / 512 (measured with a hard edge:
// 0.088 at level 0 of the GGX cube, WebGL2 on an RTX 3070 Ti).
ibl::Panorama syntheticHdr() {
    ibl::Panorama pano;
    pano.width = 128;
    pano.height = 64;
    for (uint32_t y = 0; y < pano.height; ++y) {
        for (uint32_t x = 0; x < pano.width; ++x) {
            const float phi = (float(x) + 0.5f) / float(pano.width) * 6.2831853f, v = (float(y) + 0.5f) / float(pano.height);
            const float dx = float(x) - 90.0f, dy = float(y) - 20.0f, sun = std::exp(-(dx * dx + dy * dy) / 72.0f);
            pano.rgb.push_back(60.0f * sun + 1.0f + std::cos(phi));
            pano.rgb.push_back(50.0f * sun + 1.0f + std::sin(phi) * v);
            pano.rgb.push_back(40.0f * sun + 4.0f * v * v);
        }
    }
    return pano;
}

void compareTables(const ibl::Panorama& pano, const ibl::Params& p) {
    Bench b;
    ibl::LutTexels luts;
    ibl::GpuIbl gpu = must(ibl::buildGpu(*b.dev, u8(ENG_TEST_SHADER_LIB_DIR), pano, p, true, true, &luts));
    Diff ggx, charlie;
    compare(ggx, b.texels(gpu.lut, 0, 0), ibl::sampleGGXLut(p));
    compare(charlie, b.texels(gpu.charlieLut, 0, 0), ibl::sampleCharlieLut(p));
    MESSAGE("GGX worst " << ggx.worst * 255.0 << " / 255, Charlie worst " << charlie.worst * 255.0 << " / 255");
    CHECK(ggx.worst <= kTexel);
    CHECK(charlie.worst <= kTexel);
    CHECK(luts.ggx == b.texels(gpu.lut, 0, 0)); // what uploadIblLut merges
    CHECK(luts.charlie == b.texels(gpu.charlieLut, 0, 0));
    b.end(gpu);
}

} // namespace

int main(int argc, char** argv) {
    eng::test::installCrashReport();
    std::vector<char*> args;
    std::string_view backend;
    for (int i = 0; i < argc; ++i) {
        if (std::strncmp(argv[i], "--backend=", 10) == 0) {
            backend = argv[i] + 10;
        } else {
            args.push_back(argv[i]);
        }
    }
    if (backend != "gles-es300" && backend != "gles-es320") {
        std::printf("usage: renderer_ibl_fragment_tests --backend=gles-es300|gles-es320 [doctest options]\n");
        return 2;
    }
    g_glesVersion = backend == "gles-es320" ? 320 : 300;
    if (auto d = rhi::createDevice(deviceDesc()); !d) {
        std::printf("%s: %s\n", d.error().exitCode == 3 ? "SKIP" : "FAIL", d.error().message.c_str());
        return d.error().exitCode == 3 ? 77 : 1;
    } else {
        std::printf("%s, tier %d\n", (*d)->caps().adapterName.c_str(), (*d)->caps().tier);
    }
    return doctest::Context(static_cast<int>(args.size()), args.data()).run();
}

TEST_CASE("the bands of a target have every row once, and no draw has more than its share of samples") {
    for (const uint32_t edge : {1u, 16u, 256u, 1000u, 1024u, 4096u}) {
        for (const uint32_t samples : {1u, 64u, 512u, 2048u, 65536u}) {
            CAPTURE(edge);
            CAPTURE(samples);
            uint32_t next = 0;
            for (const ibl::Band& b : ibl::filterBands(edge, samples)) {
                CHECK(b.y == next);
                CHECK(b.height > 0);
                CHECK((b.height == 1 || uint64_t(b.height) * edge * samples <= ibl::kBandSamples));
                next += b.height;
            }
            CHECK(next == edge);
        }
    }
    const ibl::Params p; // the sizes of the renderer
    CHECK(ibl::filterBands(p.textureSize, p.lambertianSampleCount).size() == 8);
    CHECK(ibl::filterBands(p.lutResolution, p.lutSampleCount).size() == 32);
    CHECK(ibl::filterBands(p.textureSize / 4, p.ggxSampleCount).size() == 1);
}

TEST_CASE("the device filters an environment in fragment passes") {
    Bench b;
    CHECK(eng::renderer::lacksIblPasses(b.dev->caps()).empty());
    CHECK(b.dev->caps().tier == (g_glesVersion == 320 ? 1 : 0));
}

TEST_CASE("a constant environment is constant on every face and mip") {
    ibl::Panorama pano;
    pano.width = 64;
    pano.height = 32;
    const float color[3] = {0.25f, 1.5f, 20.0f};
    for (uint32_t i = 0; i < pano.width * pano.height; ++i) {
        pano.rgb.insert(pano.rgb.end(), color, color + 3);
    }
    const ibl::Params p = smallParams();
    comparePaths("constant", pano, p);
    Bench b;
    ibl::GpuIbl gpu = b.build(pano, p);
    double worst = 0.0;
    const auto check = [&](rhi::TextureHandle t, uint32_t mips, uint32_t first) {
        for (uint32_t mip = first; mip < mips; ++mip) {
            for (uint32_t face = 0; face < 6; ++face) {
                const std::vector<float> v = b.texels(t, mip, face);
                for (size_t i = 0; i < v.size(); ++i) {
                    worst = std::max(worst, i % 4 == 3 ? 0.0 : std::abs(double(v[i]) / color[i % 4] - 1.0));
                }
            }
        }
    };
    check(gpu.irradiance, 1, 0);
    check(gpu.specular, p.ggxLevels(), 0);
    check(gpu.charlie, p.ggxLevels(), 1); // level 0 has no sample above the horizon: black (IblCpu.cpp)
    MESSAGE("largest relative difference from the colour: " << worst);
    CHECK(worst <= 1.0e-5);
    b.end(gpu);
}

TEST_CASE("a synthetic HDR environment: the passes give what the CPU path gives") {
    comparePaths("synthetic", syntheticHdr(), smallParams());
}

// The sizes of smallParams() need one draw per target. Here a face of the Lambertian cube takes two, of 43 and 21 rows, and a table
// two of 64: a row that is missing, drawn twice or in the wrong place shows at the edge of a band.
TEST_CASE("targets that are drawn in several bands: the passes give what the CPU path gives") {
    ibl::Params p = smallParams();
    p.lambertianSampleCount = 6000;
    p.lutResolution = 128;
    p.lutSampleCount = 2048;
    REQUIRE(ibl::filterBands(p.textureSize, p.lambertianSampleCount).size() == 2);
    REQUIRE(ibl::filterBands(p.lutResolution, p.lutSampleCount).size() == 2);
    const ibl::Panorama pano = syntheticHdr();
    comparePaths("synthetic, several bands", pano, p);
    compareTables(pano, p);
}

TEST_CASE("the default environment: the passes give what the CPU path gives") {
    comparePaths("Cannon_Exterior", must(ibl::loadHdr(u8(ENG_TEST_ASSET_DIR) / "environments" / "Cannon_Exterior.hdr")),
                 smallParams());
}

TEST_CASE("the tables of the passes and of the CPU path are equal") {
    ibl::Panorama pano;
    pano.width = 2;
    pano.height = 1;
    pano.rgb.assign(6, 1.0f);
    compareTables(pano, smallParams());
}
