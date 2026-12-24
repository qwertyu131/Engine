// The smallest host of the installed library (plan F7 Task 8): loads a glTF file in the background, renders it offscreen
// and reads the image back.
//   consumer <vulkan|d3d11|d3d12> <shader dir> <file.gltf|.glb>        exit 0 and "consumer: ok", else 1
#include <engine/Renderer.h>

#include <imgui.h>

#include <cstdio>
#include <filesystem>
#include <string>

namespace {

int fail(const std::string& what) {
    std::printf("consumer: %s\n", what.c_str());
    return 1;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) {
        return fail("usage: consumer <backend> <shader dir> <file>");
    }
    eng::RendererDesc desc;
    const std::filesystem::path backend = argv[1];
    for (const eng::rhi::Backend b : eng::Renderer::compiledBackends()) {
        if (backend == eng::rhi::toString(b)) {
            desc.backend = b;
        }
    }
    if (backend != eng::rhi::toString(desc.backend)) {
        return fail("unknown backend");
    }
    desc.shaderDir = argv[2];
    auto renderer = eng::Renderer::create(desc);
    if (!renderer) {
        return fail(renderer.error().message);
    }
    eng::Renderer& r = **renderer;
    if (!r.settings().set("r.IBL.Environment", "builtin")) {
        return fail("r.IBL.Environment was rejected");
    }
    const auto asset = r.loadAssetAsync(argv[3]);
    if (!asset) {
        return fail(asset.error().message);
    }
    int frames = 0;
    while (r.assetStatus(*asset).state == eng::AssetState::Loading) {
        if (const auto f = r.renderFrame(); !f) { // a real host draws its loading screen here
            return fail(f.error().message);
        }
        ++frames;
    }
    const auto scene = r.instantiate(*asset); // a failed load: its error
    if (!scene) {
        return fail(scene.error().message);
    }
    r.setCamera(r.fitCamera(*scene, 1.0f));
    if (const auto f = r.renderFrame(); !f) {
        return fail(f.error().message);
    }
    const auto image = r.readback();
    if (!image) {
        return fail(image.error().message);
    }
    bool drawn = false;
    for (size_t i = 4; i < image->rgba8.size(); i += 4) {
        drawn = drawn || image->rgba8[i] != image->rgba8[0];
    }
    if (const auto f = r.finish(); !f) {
        return fail(f.error().message);
    }
    if (!drawn) {
        return fail("the image has one colour");
    }
    std::printf("consumer: ok, %d frames while loading, Dear ImGui %s\n", frames, IMGUI_VERSION);
    return 0;
}
