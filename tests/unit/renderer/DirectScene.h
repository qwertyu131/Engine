#pragma once
// One glTF file in a ModelRenderer without the facade, for tests of engine internals: the graph, the transient pool and the
// colour target are the test's. The camera is the fit camera, the environment the built-in one. After FacadeTestUtil.h.
#include "asset/GltfLoader.h"
#include "renderer/Passes.h"
#include "renderer/PostChain.h"
#include "scene/Scene.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace facade_test {

struct DirectScene {
    struct Setup {
        std::function<void(eng::asset::ModelData&)> edit; // before the scene is made
        std::function<eng::interactivity::WriteSet(const eng::asset::ModelData&)> writes; // ModelRenderer::create
    };
    eng::rhi::IDevice& d;
    uint32_t size; // of the square output
    eng::rhi::Format format;
    eng::asset::ModelData model;
    eng::scene::SceneInstance inst;
    std::unique_ptr<eng::renderer::ModelRenderer> mr;
    std::unique_ptr<eng::renderer::PostChain> post; // made by the first frame that needs it
    eng::renderer::TransientPool pool{d};
    eng::rhi::TextureHandle color;
    eng::rhi::ResourceState state = eng::rhi::ResourceState::Undefined;
    eng::renderer::FrameParams frame;
    eng::renderer::PostSettings settings;
    bool motion = false; // motion vectors also without settings.needsMotion()
    eng::renderer::UpscalePass* upscaler = nullptr; // for settings.temporalUpscaler()
    eng::renderer::FrameGraph::Stats stats; // of the last executed frame
    eng::renderer::FgSize renderedAt;

    DirectScene(eng::rhi::IDevice& device, const std::filesystem::path& file, uint32_t outputSize = kSize,
                eng::rhi::Format colorFormat = eng::rhi::Format::RGBA8_UNORM, const Setup& setup = {})
        : d(device), size(outputSize), format(colorFormat) {
        std::vector<eng::asset::Diagnostic> diags;
        auto m = eng::asset::loadGltf(file, eng::asset::LoadOptions{}, &diags);
        REQUIRE_MESSAGE(m.has_value(), (m ? std::string() : m.error().message));
        model = std::move(*m);
        if (setup.edit) {
            setup.edit(model);
        }
        std::optional<eng::interactivity::WriteSet> writes;
        if (setup.writes) {
            writes = setup.writes(model);
        }
        auto i = eng::scene::instantiate(model, -1);
        REQUIRE(i.has_value());
        inst = std::move(*i);
        auto r = eng::renderer::ModelRenderer::create(d, u8(ENG_TEST_SHADER_LIB_DIR), format, model, inst,
                                                      eng::renderer::EnvironmentDesc{}, diags, -1, writes ? &*writes : nullptr);
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        mr = std::move(*r);
        eng::rhi::TextureDesc td;
        td.width = td.height = size;
        td.format = format;
        td.usage = eng::rhi::TextureUsage::RenderTarget | eng::rhi::TextureUsage::CopySrc;
        auto c = d.createTexture(td);
        REQUIRE(c.has_value());
        color = *c;
        const eng::scene::FitCamera fc = eng::scene::fitCamera(inst, 1.0f);
        eng::Camera cam;
        cam.position = {fc.position[0], fc.position[1], fc.position[2]};
        cam.target = {fc.target[0], fc.target[1], fc.target[2]};
        cam.up = {fc.up[0], fc.up[1], fc.up[2]};
        cam.yfov = fc.yfov;
        cam.znear = fc.znear;
        cam.zfar = fc.zfar;
        camera(cam);
        frame.gammaEncode = !eng::rhi::isSrgbFormat(format);
    }
    void camera(const eng::Camera& c) {
        const eng::scene::Vec3 eye{c.position[0], c.position[1], c.position[2]};
        frame.view = eng::scene::lookAt(eye, {c.target[0], c.target[1], c.target[2]}, {c.up[0], c.up[1], c.up[2]});
        frame.proj = eng::scene::perspectiveRhZo(c.yfov, 1.0f, c.znear, c.zfar);
        frame.cameraPosition = eye;
        frame.yfov = c.yfov;
        frame.aspect = 1.0f;
        frame.znear = c.znear;
        frame.zfar = c.zfar;
    }
    // One frame at `time`: the passes of the scene, those of `more`, then `last`. Without `execute` the graph is dropped. The frame is
    // submitted also after an error.
    eng::Result<void> run(double time, bool execute = true, eng::renderer::FgExecute last = {},
                          const std::function<void(eng::renderer::FrameGraph&)>& more = {}) {
        eng::rhi::ICommandList& cmd = d.beginFrame();
        REQUIRE(mr->enableMotion(settings.needsMotion() || motion).has_value());
        REQUIRE(mr->update(time, false).has_value());
        eng::renderer::FrameGraph graph(d, pool);
        const eng::renderer::FgTexture target =
            graph.import("color", color, &state, eng::rhi::ResourceState::CopySrc, {size, size});
        // A pass that draws nothing must not leave the image of the frame before.
        graph.raster("poison", [](eng::renderer::FgContext&) -> eng::Result<void> { return {}; })
            .color(target, eng::renderer::FgLoad::Clear, {1.0f, 0.0f, 1.0f, 0.0f})
            .sideEffect();
        auto at = eng::renderer::addScenePasses(graph, *mr, post, u8(ENG_TEST_SHADER_LIB_DIR), target, format, {size, size},
                                                frame, settings, upscaler);
        REQUIRE_MESSAGE(at.has_value(), (at ? std::string() : at.error().message));
        renderedAt = *at;
        if (more) {
            more(graph);
        }
        if (last) {
            graph.raw("last", std::move(last)).sideEffect();
        }
        eng::Result<void> r;
        if (execute) {
            r = graph.execute(cmd);
            stats = graph.stats();
            pool.endFrame();
        }
        REQUIRE(d.submitAndWait().has_value());
        return r;
    }
    std::vector<uint8_t> image() {
        auto img = d.readback(color);
        REQUIRE(img.has_value());
        return img->rgba8;
    }
    std::vector<uint8_t> render(double time = 0.0) {
        const eng::Result<void> r = run(time);
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        return image();
    }
    void close() {
        mr.reset();
        post.reset();
        pool.clear();
        d.destroy(color);
        REQUIRE(d.submitAndWait().has_value());
    }
};

inline int maxDifference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    REQUIRE(a.size() == b.size());
    int m = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        m = std::max(m, std::abs(int(a[i]) - int(b[i])));
    }
    return m;
}

} // namespace facade_test
