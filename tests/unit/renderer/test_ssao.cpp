// Ambient occlusion from the depth of the scene (plan F8 Task 10; engine/renderer/Ssao.h, r.AO.Mode = SSAO).
//
//   renderer_ssao_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12 [doctest options]
//                                                                 (ctest unit.renderer.ssao.<backend>)
//
// The occlusion is read back from the texture that the shaders of the scene sample. On d3d11-fl10_0 (T0) there is none: the
// cases check that nothing changes. Its own process: it sets cvars at Console.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "DirectScene.h"
#include "RendererTestMain.h"
#include "renderer/RenderSettings.h"

#include <functional>

using namespace facade_test;
using namespace eng::renderer;
namespace rhi = eng::rhi;
namespace asset = eng::asset;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_ssao_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12", "metal"}, g_desc);
}

namespace {

using P3 = std::array<float, 3>;
constexpr uint32_t kN = 256;

struct Mesh { // quads, one material
    asset::Material material;
    std::vector<std::array<P3, 4>> quads; // counter-clockwise from the front
};
asset::Material plain() {
    asset::Material m;
    m.metallicFactor = 0;
    m.baseColorFactor = {0.8f, 0.8f, 0.8f, 1};
    return m;
}
std::array<P3, 4> floorQuad(float half) {
    return {P3{-half, 0, half}, P3{half, 0, half}, P3{half, 0, -half}, P3{-half, 0, -half}};
}
std::vector<std::array<P3, 4>> boxQuads(P3 lo, P3 hi) {
    const auto [a, b, c] = lo;
    const auto [x, y, z] = hi;
    return {{P3{a, b, z}, P3{x, b, z}, P3{x, y, z}, P3{a, y, z}}, {P3{x, b, c}, P3{a, b, c}, P3{a, y, c}, P3{x, y, c}},
            {P3{x, b, z}, P3{x, b, c}, P3{x, y, c}, P3{x, y, z}}, {P3{a, b, c}, P3{a, b, z}, P3{a, y, z}, P3{a, y, c}},
            {P3{a, y, z}, P3{x, y, z}, P3{x, y, c}, P3{a, y, c}}, {P3{a, b, c}, P3{x, b, c}, P3{x, b, z}, P3{a, b, z}}};
}
DirectScene::Setup sceneOf(const std::vector<Mesh>& meshes) {
    DirectScene::Setup setup;
    setup.edit = [meshes](asset::ModelData& m) {
        m.materials.clear();
        m.meshes.resize(1);
        m.meshes[0].primitives.clear();
        for (const Mesh& in : meshes) {
            asset::Primitive p;
            p.material = int(m.materials.size());
            m.materials.push_back(in.material);
            for (const auto& q : in.quads) {
                const auto base = uint32_t(p.position.size());
                const P3 u{q[1][0] - q[0][0], q[1][1] - q[0][1], q[1][2] - q[0][2]}, v{q[3][0] - q[0][0], q[3][1] - q[0][1], q[3][2] - q[0][2]};
                P3 n{u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
                const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                for (const P3& c : q) {
                    p.position.push_back({c[0], c[1], c[2]});
                    p.normal.push_back({n[0] / l, n[1] / l, n[2] / l});
                    for (size_t k = 0; k < 3; ++k) {
                        p.bounds.min[k] = p.position.size() == 1 ? c[k] : std::min(p.bounds.min[k], c[k]);
                        p.bounds.max[k] = p.position.size() == 1 ? c[k] : std::max(p.bounds.max[k], c[k]);
                    }
                }
                p.indices.insert(p.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
            }
            p.bounds.valid = true;
            p.vertexCount = uint32_t(p.position.size());
            m.meshes[0].primitives.push_back(p);
        }
        for (asset::Node& n : m.nodes) {
            n.hasMatrix = false;
        }
    };
    return setup;
}
eng::Camera cameraAt(P3 eye, P3 target) {
    eng::Camera c;
    c.position = {eye[0], eye[1], eye[2]};
    c.target = {target[0], target[1], target[2]};
    c.up = {0, 1, 0};
    c.yfov = 0.9f;
    c.znear = 0.05f;
    c.zfar = 100;
    return c;
}

struct Device {
    std::unique_ptr<rhi::IDevice> d;
    Device() {
        rhi::DeviceDesc dd;
        dd.backend = g_desc.backend;
        dd.warp = g_desc.warp;
        dd.gpuValidation = g_desc.gpuValidation;
        dd.d3d11FeatureLevelCap = g_desc.d3d11FeatureLevelCap;
        auto dev = rhi::createDevice(dd);
        REQUIRE(dev.has_value());
        d = std::move(*dev);
    }
    bool t0() const { return d->caps().tier == 0; }
};

struct AoScene : DirectScene {
    rhi::TextureHandle copy;
    rhi::ResourceState copyState = rhi::ResourceState::Undefined;

    AoScene(rhi::IDevice& device, const std::vector<Mesh>& meshes, const eng::Camera& c)
        : AoScene(device, sample("Box"), sceneOf(meshes)) {
        camera(c);
    }
    AoScene(rhi::IDevice& device, const std::filesystem::path& file, const Setup& setup = {})
        : DirectScene(device, file, kN, rhi::Format::RGBA8_UNORM, setup) {
        settings.forceHdr = true;
        frame.ssao = true;
        rhi::TextureDesc td;
        td.width = td.height = kN;
        td.format = rhi::Format::RGBA16_FLOAT;
        td.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc;
        auto t = d.createTexture(td);
        REQUIRE(t.has_value());
        copy = *t;
    }
    // The occlusion of every pixel, 0 .. 1, at 100 %.
    std::vector<float> occlusion() {
        frame.ssao = true;
        const eng::Result<void> r = run(0, true, {}, [&](FrameGraph& graph) {
            const FgTexture ao = mr->ambientOcclusion();
            REQUIRE(bool(ao));
            const FgTexture out = graph.import("copy", copy, &copyState, rhi::ResourceState::CopySrc, {kN, kN});
            REQUIRE(post->addCopy(graph, ao, {kN, kN}, "test copy", out).has_value());
        });
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        auto bytes = d.readbackSubresource(copy, 0, 0);
        REQUIRE(bytes.has_value());
        std::vector<float> v(size_t(kN) * kN);
        for (size_t i = 0; i < v.size(); ++i) {
            uint16_t h = 0; // a half in 0 .. 1
            std::memcpy(&h, bytes->data() + i * 8, 2);
            const int e = h >> 10, m = h & 1023;
            v[i] = e == 0 ? std::ldexp(float(m), -24) : std::ldexp(float(1024 + m), e - 25);
        }
        return v;
    }
    size_t pixelOf(P3 p) const {
        const eng::scene::Mat4 m = frame.proj * frame.view;
        const auto row = [&](int i) { return m.at(i, 0) * p[0] + m.at(i, 1) * p[1] + m.at(i, 2) * p[2] + m.at(i, 3); };
        const float x = (row(0) / row(3) * 0.5f + 0.5f) * float(kN), y = (0.5f - row(1) / row(3) * 0.5f) * float(kN);
        REQUIRE((x >= 0 && y >= 0 && x < float(kN) && y < float(kN)));
        return size_t(y) * kN + size_t(x);
    }
    std::vector<uint8_t> imageWith(bool ssao) {
        frame.ssao = ssao;
        return render();
    }
    void end() {
        d.destroy(copy);
        close();
        CHECK(d.validationErrorCount() == 0);
    }
};

const eng::Camera kOblique = cameraAt({1.5f, 2.2f, 3.6f}, {0, 0.4f, 0.4f});

} // namespace

TEST_SUITE("renderer.ssao") {

TEST_CASE("an open plane is open: to the border, at a grazing angle, in parallel projection") {
    Device dev;
    if (dev.t0()) {
        return;
    }
    AoScene s(*dev.d, {{plain(), {floorQuad(40)}}}, cameraAt({0, 5, 0.01f}, {0, 0, 0}));
    const auto lowest = [&] {
        const std::vector<float> v = s.occlusion();
        return *std::min_element(v.begin(), v.end());
    };
    CHECK(lowest() >= 0.98f);
    s.camera(cameraAt({3, 0.12f, 4}, {-2, 0, -5}));
    CHECK(lowest() >= 0.98f);
    s.camera(cameraAt({3, 1.0f, 4}, {-2, 0.4f, 1}));
    CHECK(lowest() >= 0.98f);
    s.frame.proj = eng::scene::orthoRhZo(-3, 3, -3, 3, 0.1f, 50.0f);
    CHECK(lowest() >= 0.98f);
    s.end();
}

TEST_CASE("a box on a plane: dark where they meet, open beyond the radius, the sky open") {
    Device dev;
    if (dev.t0()) {
        return;
    }
    AoScene s(*dev.d, {{plain(), {floorQuad(5)}}, {plain(), boxQuads({-0.5f, 0, -0.5f}, {0.5f, 1, 0.5f})}}, kOblique);
    std::vector<float> v = s.occlusion();
    const float contact = v[s.pixelOf({0, 0, 0.54f})], half = v[s.pixelOf({0, 0, 0.75f})], beyond = v[s.pixelOf({0, 0, 1.1f})];
    MESSAGE("radius 0.5: contact " << contact << ", half way " << half << ", beyond " << beyond << ", on the box "
                                   << v[s.pixelOf({0, 0.05f, 0.5f})]);
    CHECK(contact < 0.7f);
    CHECK(half > contact + 0.05f);
    CHECK(beyond >= 0.98f);
    CHECK(v[s.pixelOf({0, 0.05f, 0.5f})] < 0.75f);
    CHECK(v[s.pixelOf({0, 1, 0})] >= 0.98f); // the top
    CHECK(v[0] == 1.0f);                       // the sky
    s.frame.aoRadius = 1.2f;
    v = s.occlusion();
    CHECK(v[s.pixelOf({0, 0, 1.1f})] < 0.98f);
    s.frame.aoRadius = 0.5f;
    s.frame.aoIntensity = 0;
    v = s.occlusion();
    CHECK(*std::min_element(v.begin(), v.end()) == 1.0f);
    s.end();
}

TEST_CASE("the depth passes of a MASK material: a hole does not occlude; a culled back face neither") {
    Device dev;
    if (dev.t0()) {
        return;
    }
    const auto contact = [&](asset::Material wall, bool turned) {
        std::array<P3, 4> q{P3{-1, 0, 0}, P3{1, 0, 0}, P3{1, 1, 0}, P3{-1, 1, 0}};
        if (turned) {
            std::swap(q[1], q[3]);
        }
        AoScene s(*dev.d, {{plain(), {floorQuad(5)}}, {wall, {q}}}, kOblique);
        const float v = s.occlusion()[s.pixelOf({0, 0, 0.04f})];
        s.end();
        return v;
    };
    asset::Material mask = plain();
    CHECK(contact(mask, false) < 0.7f);
    CHECK(contact(mask, true) >= 0.98f);
    mask.alphaMode = asset::AlphaMode::Mask;
    CHECK(contact(mask, false) < 0.7f);
    mask.baseColorFactor[3] = 0.2f;
    CHECK(contact(mask, false) >= 0.98f);
}

TEST_CASE("what reads it: environment light on opaque surfaces only") {
    Device dev;
    if (dev.t0()) {
        return;
    }
    asset::Material glass = plain(), pane = plain();
    glass.transmission.emplace();
    glass.transmission->factor = 1;
    glass.roughnessFactor = 0;
    pane.alphaMode = asset::AlphaMode::Blend; // alpha 1: hides what is behind
    const std::vector<std::array<P3, 4>> screen{{P3{-3, -1, 1.2f}, P3{3, -1, 1.2f}, P3{3, 2, 1.2f}, P3{-3, 2, 1.2f}}};
    const Mesh floor{plain(), {floorQuad(5)}}, slab{plain(), {floorQuad(1.1f)}}, box{plain(), boxQuads({-0.5f, 0, -0.5f}, {0.5f, 1, 0.5f})};
    AoScene open(*dev.d, {floor, box}, kOblique);
    CHECK((open.imageWith(true) != open.imageWith(false)));
    // Punctual light alone.
    open.frame.intensity = 0;
    open.frame.environmentBackground = false;
    SceneLight sun;
    sun.type = asset::Light::Type::Directional;
    sun.intensity = 2;
    sun.direction = {0.2f, -0.9f, -0.4f};
    open.mr->lights().push_back(sun);
    const std::vector<uint8_t> lit = open.imageWith(false);
    CHECK(lit[open.pixelOf({0, 0, 0.8f}) * 4] > 20);
    CHECK((open.imageWith(true) == lit));
    open.end();
    // Through the transmission copy, and on a BLEND surface, the contact line under it changes nothing.
    for (const asset::Material& m : {glass, pane}) {
        AoScene s(*dev.d, {slab, box, {m, screen}}, kOblique);
        const std::vector<uint8_t> off = s.imageWith(false), on = s.imageWith(true);
        int worst = 0;
        for (const float x : {-0.4f, 0.0f, 0.4f}) {
            for (const float y : {0.3f, 0.5f, 0.7f, 0.9f}) {
                const size_t at = s.pixelOf({x, y, 1.2f}) * 4;
                for (size_t c = 0; c < 3; ++c) {
                    worst = std::max(worst, std::abs(int(on[at + c]) - int(off[at + c])));
                }
            }
        }
        CHECK(worst == 0);
        s.end();
    }
}

TEST_CASE("an unlit asset does not change") {
    Device dev;
    AoScene s(*dev.d, sample("UnlitTest"));
    const std::vector<uint8_t> off = s.imageWith(false);
    CHECK((s.imageWith(true) == off));
    s.end();
}

TEST_CASE("passes: none without it, three with it, the same bytes in every frame; T0 has none") {
    Device dev;
    AoScene s(*dev.d, {{plain(), {floorQuad(5)}}, {plain(), boxQuads({-0.5f, 0, -0.5f}, {0.5f, 1, 0.5f})}}, kOblique);
    const std::vector<uint8_t> off = s.imageWith(false);
    const uint32_t passes = s.stats.passes;
    CHECK_FALSE(bool(s.mr->ambientOcclusion()));
    const std::vector<uint8_t> on = s.imageWith(true);
    CHECK(s.stats.passes == passes + (dev.t0() ? 0u : 3u));
    CHECK((on == off) == dev.t0());
    CHECK((s.imageWith(true) == on));
    CHECK((s.imageWith(false) == off));
    if (!dev.t0()) {
        CHECK((s.occlusion() == s.occlusion()));
        // Nothing opaque: nothing to do.
        asset::Material pane = plain();
        pane.alphaMode = asset::AlphaMode::Blend;
        AoScene blend(*dev.d, {{pane, {floorQuad(5)}}}, kOblique);
        (void)blend.imageWith(false);
        const uint32_t without = blend.stats.passes;
        (void)blend.imageWith(true);
        CHECK(blend.stats.passes == without);
        blend.end();
    }
    s.end();
}

TEST_CASE("at 71 %, with TAA, and in the direct path") {
    Device dev;
    if (dev.t0()) {
        return;
    }
    AoScene s(*dev.d, {{plain(), {floorQuad(5)}}, {plain(), boxQuads({-0.5f, 0, -0.5f}, {0.5f, 1, 0.5f})}}, kOblique);
    const auto check = [&] {
        const std::vector<uint8_t> off = s.imageWith(false), on = s.imageWith(true);
        const size_t contact = s.pixelOf({0, 0, 0.54f}) * 4, beyond = s.pixelOf({0, 0, 1.3f}) * 4;
        CHECK(int(on[contact]) < int(off[contact]) - 10);
        CHECK(std::abs(int(on[beyond]) - int(off[beyond])) <= 2);
        CHECK(std::abs(int(on[0]) - int(off[0])) <= 1);
    };
    s.settings.forceHdr = false;
    check();
    s.settings.screenPercentage = 71;
    check();
    CHECK(s.renderedAt.width == 182);
    s.settings.taa = true;
    s.settings.taaSamples = 8;
    check();
    s.end();
}

TEST_CASE("instanced and single draws give the same occlusion") {
    Device dev;
    if (dev.t0()) {
        return;
    }
    (void)renderCVars();
    auto& registry = eng::CVarRegistry::get();
    AoScene s(*dev.d, u8(ENG_TEST_ASSET_DIR) / "f08" / "instances_grid.gltf");
    REQUIRE(registry.set("r.Instancing.Enable", "1", eng::CVarSource::Console));
    const std::vector<float> together = s.occlusion();
    REQUIRE(registry.set("r.Instancing.Enable", "0", eng::CVarSource::Console));
    CHECK((s.occlusion() == together));
    REQUIRE(registry.set("r.Instancing.Enable", "1", eng::CVarSource::Console));
    CHECK(*std::min_element(together.begin(), together.end()) < 0.8f);
    s.end();
}

TEST_CASE("r.AO.Mode, r.AO.Radius and r.AO.Intensity through the facade") {
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f08" / "ssao_box.gltf");
    const auto with = [&](const char* cvar, const char* value) {
        REQUIRE(f.r->settings().set(cvar, value, eng::CVarSource::Console));
        return render(f).rgba8;
    };
    const bool t0 = g_desc.d3d11FeatureLevelCap == 0xa000;
    const std::vector<uint8_t> off = with("r.AO.Mode", "Material"), on = with("r.AO.Mode", "SSAO");
    CHECK((on == off) == t0);
    CHECK((with("r.AO.Radius", "1.5") == on) == t0);
    CHECK((with("r.AO.Intensity", "0") == off));
    done(f);
}

} // TEST_SUITE
