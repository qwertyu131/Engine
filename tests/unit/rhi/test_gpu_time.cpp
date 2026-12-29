// IDevice::gpuFrameMs (plan F7 Task 4): suite rhi.device, so ctest unit.rhi.<backend> runs it on every backend. The scene
// is builtin:pbr-spheres at 1920 x 1080 (256 x 256 on WARP, which draws on the CPU).
#include "renderer/builtin/Scenes.h"

#include "rhi/Rhi.h"

#include <doctest/doctest.h>

#include <chrono>
#include <string>

#include "RhiTestEnv.h"

using namespace eng::rhi;

TEST_SUITE("rhi.device") {

TEST_CASE("gpuFrameMs: 0 before the first frame, then > 0 and at most the wall time of the frame") {
    auto device = createDevice(eng::rhi::test::currentBackend().desc);
    REQUIRE_MESSAGE(device.has_value(), (device ? std::string() : device.error().message));
    IDevice& dev = **device;
    CHECK(dev.gpuFrameMs() == 0.0);
#if defined(__EMSCRIPTEN__)
    const bool timed = dev.caps().timestampQueries || dev.caps().backend != Backend::GLES; // Firefox has no timer for WebGL2
#else
    const bool timed = true; // every native adapter that the gate runs on has them
#endif
    if (!timed) {
        for (int i = 0; i < 3; ++i) {
            dev.beginFrame();
            REQUIRE(dev.submitAndWait());
        }
        CHECK(dev.gpuFrameMs() == 0.0);
        CHECK(dev.validationErrorCount() == 0);
        return;
    }
    REQUIRE(dev.caps().timestampQueries);

    eng::scenes::SceneDesc sd;
    sd.shaderDir = eng::rhi::test::shaderLibDir();
    sd.assetDir = eng::rhi::test::assetDir();
    sd.colorFormat = Format::RGBA8_UNORM;
    sd.width = dev.caps().software ? 256 : 1920;
    sd.height = dev.caps().software ? 256 : 1080;
    auto scene = eng::scenes::createScene(dev, eng::scenes::kPbrSpheres, sd);
    REQUIRE_MESSAGE(scene.has_value(), (scene ? std::string() : scene.error().message));
    REQUIRE((*scene)->resize(sd.width, sd.height).has_value());
    TextureDesc td;
    td.width = sd.width;
    td.height = sd.height;
    td.format = sd.colorFormat;
    td.usage = TextureUsage::RenderTarget;
    auto target = dev.createTexture(td);
    REQUIRE_MESSAGE(target.has_value(), (target ? std::string() : target.error().message));

    ResourceState state = ResourceState::Undefined;
    double wallMs = 0.0;
    for (int i = 0; i < 5; ++i) { // the 5th frame, after 4 frames, is the measured one
        const auto start = std::chrono::steady_clock::now();
        ICommandList& cmd = dev.beginFrame();
        const TextureBarrier toRt{*target, state, ResourceState::RenderTarget};
        state = ResourceState::RenderTarget;
        cmd.barrier({&toRt, 1});
        REQUIRE((*scene)->record(cmd, *target).has_value());
        const auto r = dev.submitAndWait();
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        wallMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }
    MESSAGE(dev.caps().adapterName << ": gpuFrameMs " << dev.gpuFrameMs() << ", wall " << wallMs << " ms");
    CHECK(dev.gpuFrameMs() > 0.0);
    CHECK(dev.gpuFrameMs() <= wallMs);
    CHECK(dev.validationErrorCount() == 0);
    scene->reset();
    dev.destroy(*target);
}

} // TEST_SUITE
