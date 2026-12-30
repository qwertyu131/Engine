// Cross-backend image equality (plan F2 Task 4, F7 Task 3): builtin:textured-cube on D3D11 vs Vulkan and on D3D12 vs
// both, mean FLIP <= 0.01. Run by ctest unit.rhi.cross (rhi_unit_tests --rhi-backend=cross), which needs every
// backend of the build (exit 77 = Skipped otherwise, see test_main.cpp); a build without D3D12 runs the first case. An error made identically on both backends cannot
// be caught here; the absolute probes of test_cube.cpp cover that (Review Focus 1).
#include "Compare.h"
#include "renderer/builtin/Scenes.h"

#include "rhi/Rhi.h"

#include <doctest/doctest.h>

#include <string>
#include <utility>

#include "RhiTestEnv.h"

using namespace eng::rhi;
using eng::rhi::test::assetDir;
using eng::rhi::test::shaderLibDir;

namespace {

eng::golden::Image renderCubeOn(const DeviceDesc& desc) {
    auto dev = createDevice(desc);
    REQUIRE_MESSAGE(dev.has_value(), (dev ? std::string() : dev.error().message));
    eng::scenes::CubeOptions o;
    o.width = 128;
    o.height = 128;
    auto img = eng::scenes::renderTexturedCube(**dev, shaderLibDir(), assetDir(), o);
    REQUIRE_MESSAGE(img.has_value(), (img ? std::string() : img.error().message));
    CHECK((*dev)->validationErrorCount() == 0);
    eng::golden::Image out;
    out.width = static_cast<int>(img->width);
    out.height = static_cast<int>(img->height);
    out.channels = 4;
    out.rgba8 = std::move(img->rgba8);
    return out;
}

} // namespace

TEST_SUITE("rhi.cross") {

TEST_CASE("builtin:textured-cube: D3D11 (hardware and WARP) vs Vulkan, mean FLIP <= 0.01") {
    DeviceDesc vk;
    vk.backend = Backend::Vulkan;
    DeviceDesc hw;
    hw.backend = Backend::D3D11;
    DeviceDesc warp = hw;
    warp.warp = true;
    const eng::golden::Image vkImg = renderCubeOn(vk);
    for (const DeviceDesc& d3d : {hw, warp}) {
        CAPTURE(d3d.warp);
        const eng::golden::Image d3dImg = renderCubeOn(d3d);
        auto cmp = eng::golden::compare(d3dImg, vkImg);
        REQUIRE_MESSAGE(cmp.has_value(), (cmp ? std::string() : cmp.error()));
        MESSAGE("cube " << std::string(d3d.warp ? "d3d11-warp" : "d3d11") << " vs vulkan: flipMean=" << cmp->flipMean
                        << " psnr=" << cmp->psnr);
        CHECK(cmp->flipMean <= 0.01);
    }
}

#if defined(ENG_RHI_HAS_D3D12)
TEST_CASE("builtin:textured-cube: D3D12 (hardware and WARP) vs Vulkan and vs D3D11, mean FLIP <= 0.01") {
    DeviceDesc vk;
    vk.backend = Backend::Vulkan;
    const eng::golden::Image vkImg = renderCubeOn(vk);
    for (const bool warp : {false, true}) {
        CAPTURE(warp);
        DeviceDesc d12, d11;
        d12.backend = Backend::D3D12;
        d11.backend = Backend::D3D11;
        d12.warp = d11.warp = warp;
        const eng::golden::Image img = renderCubeOn(d12), d11Img = renderCubeOn(d11);
        for (const auto& [name, ref] : {std::pair{"vulkan", &vkImg}, std::pair{"d3d11", &d11Img}}) {
            auto cmp = eng::golden::compare(img, *ref);
            REQUIRE_MESSAGE(cmp.has_value(), (cmp ? std::string() : cmp.error()));
            MESSAGE("cube d3d12" << std::string(warp ? "-warp" : "") << " vs " << std::string(name)
                                 << ": flipMean=" << cmp->flipMean << " psnr=" << cmp->psnr);
            CHECK(cmp->flipMean <= 0.01);
        }
    }
}
#endif

#if defined(ENG_RHI_HAS_WEBGPU) && defined(ENG_RHI_HAS_D3D12)
TEST_CASE("builtin:textured-cube: WebGPU vs D3D12 and vs Vulkan, mean FLIP <= 0.01 (plan F10 Task 10)") {
    DeviceDesc web, d12, vk;
    web.backend = Backend::WebGPU;
    d12.backend = Backend::D3D12;
    vk.backend = Backend::Vulkan;
    const eng::golden::Image img = renderCubeOn(web);
    for (const DeviceDesc& other : {d12, vk}) {
        auto cmp = eng::golden::compare(img, renderCubeOn(other));
        REQUIRE_MESSAGE(cmp.has_value(), (cmp ? std::string() : cmp.error()));
        MESSAGE("cube webgpu vs " << std::string(toString(other.backend)) << ": flipMean=" << cmp->flipMean << " psnr=" << cmp->psnr);
        CHECK(cmp->flipMean <= 0.01);
    }
}
#endif

} // TEST_SUITE

#if defined(ENG_RHI_HAS_GLES)
TEST_SUITE("rhi.cross.gles") {

TEST_CASE("builtin:textured-cube: OpenGL ES 3.0 and 3.2 vs Vulkan and vs D3D11, mean FLIP <= 0.01 (plan F10 Task 8)") {
    DeviceDesc vk, d11;
    vk.backend = Backend::Vulkan;
    d11.backend = Backend::D3D11;
    const eng::golden::Image vkImg = renderCubeOn(vk), d11Img = renderCubeOn(d11);
    for (const int version : {300, 320}) {
        CAPTURE(version);
        DeviceDesc gles;
        gles.backend = Backend::GLES;
        gles.glesVersionCap = version;
        const eng::golden::Image img = renderCubeOn(gles);
        for (const auto& [name, ref] : {std::pair{"vulkan", &vkImg}, std::pair{"d3d11", &d11Img}}) {
            auto cmp = eng::golden::compare(img, *ref);
            REQUIRE_MESSAGE(cmp.has_value(), (cmp ? std::string() : cmp.error()));
            MESSAGE("cube gles " << version << " vs " << std::string(name) << ": flipMean=" << cmp->flipMean
                                 << " psnr=" << cmp->psnr);
            CHECK(cmp->flipMean <= 0.01);
        }
    }
}

} // TEST_SUITE
#endif
