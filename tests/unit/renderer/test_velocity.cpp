// Motion vectors (plan F8 Task 4, engine/renderer/Velocity.h), read back and compared with a CPU rasterizer.
//
//   renderer_velocity_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12 [doctest options]
//                                                                    (ctest unit.renderer.velocity.<backend>)
//
// The expected motion of a pixel: the triangle that covers its centre in this frame (double z buffer over the same vertices,
// deformed by CpuDeform.h), and where that point was in the last frame. Pixels at an edge, where the triangle depends on the
// last bit, are left out; the rest agrees within 0.05 px at 256 x 256. T0 has no motion vectors: only "T0" runs there.
// Its own process: it sets cvars at Console.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "DirectScene.h"
#include "RendererTestMain.h"
#include "renderer/CpuDeform.h"
#include "renderer/RenderSettings.h"
#include "renderer/RendererImpl.h"

#include <cmath>
#include <format>
#include <functional>
#include <set>

using namespace facade_test;
using namespace eng::renderer;
namespace scene = eng::scene;
namespace asset = eng::asset;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_velocity_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12", "metal"},
                                       g_desc);
}

namespace {

constexpr uint32_t kN = 256;
bool t0() { return g_desc.d3d11FeatureLevelCap == 0xa000; }

struct Device {
    std::unique_ptr<eng::rhi::IDevice> d;
    Device() {
        eng::rhi::DeviceDesc dd;
        dd.backend = g_desc.backend;
        dd.warp = g_desc.warp;
        dd.gpuValidation = g_desc.gpuValidation;
        dd.d3d11FeatureLevelCap = g_desc.d3d11FeatureLevelCap;
        auto dev = eng::rhi::createDevice(dd);
        REQUIRE(dev.has_value());
        d = std::move(*dev);
    }
    ~Device() { CHECK(d->validationErrorCount() == 0); }
};

struct Cvar { // set at Console, put back at the end
    eng::CVar* c;
    eng::CVarValue before;
    Cvar(const char* name, const char* value) : c(eng::CVarRegistry::get().find(name)), before(c->value()) {
        REQUIRE(eng::CVarRegistry::get().set(name, value, eng::CVarSource::Console));
    }
    ~Cvar() { (void)c->set(before, eng::CVarSource::Console); }
};

// The post chain behind a facade renderer. Hosts cannot reach it; an explicit instantiation may name the private member.
const PostChain& postChain(const eng::Renderer& r);
template <auto Impl>
struct PrivateState {
    friend const PostChain& postChain(const eng::Renderer& r) {
        REQUIRE((r.*Impl)->post != nullptr);
        return *(r.*Impl)->post;
    }
};
template struct PrivateState<&eng::Renderer::impl_>;

double half(uint16_t h) {
    const int e = (h >> 10) & 31, m = h & 1023;
    const double v = e == 0 ? std::ldexp(m, -24) : e == 31 ? (m ? std::nan("") : HUGE_VAL) : std::ldexp(1024 + m, e - 25);
    return h & 0x8000 ? -v : v;
}

using D4 = std::array<double, 4>;
D4 transform(const std::array<float, 16>& m, const D4& p) {
    D4 r{};
    for (size_t i = 0; i < 4; ++i) {
        for (size_t k = 0; k < 4; ++k) {
            r[i] += double(m[k * 4 + i]) * p[k];
        }
    }
    return r;
}

struct Shape { // a draw in one frame, in world space
    uint32_t draw = 0;
    const asset::Primitive* prim = nullptr;
    bool cull = false, flip = false;
    std::vector<D4> positions;
};
struct Snapshot {
    std::vector<Shape> shapes;
    scene::Mat4 viewProj;
};
struct Expected {
    int draw = -2; // -1 = background, -2 = not known (an edge)
    double x = 0, y = 0; // pixels
};

struct MotionScene : DirectScene {
    eng::rhi::TextureHandle copy; // RGBA16_FLOAT, the texture that a test looks at
    eng::rhi::ResourceState copyState = eng::rhi::ResourceState::Undefined;

    MotionScene(eng::rhi::IDevice& device, const std::filesystem::path& file, const Setup& setup = {})
        : DirectScene(device, file, kN, eng::rhi::Format::RGBA8_UNORM, setup) {
        DirectScene::motion = settings.forceHdr = true; // no TAA: the images stay those of one frame
        eng::rhi::TextureDesc td;
        td.width = td.height = kN;
        td.format = eng::rhi::Format::RGBA16_FLOAT;
        td.usage = eng::rhi::TextureUsage::RenderTarget | eng::rhi::TextureUsage::CopySrc;
        auto t = d.createTexture(td);
        REQUIRE(t.has_value());
        copy = *t;
    }
    // One frame; `pick` names the texture to keep (null: nothing is copied). Returns its texels.
    std::vector<std::array<double, 4>> frameOf(double time, const std::function<FgTexture(ModelRenderer&)>& pick) {
        const eng::Result<void> r = run(time, true, {}, [&](FrameGraph& graph) {
            const FgTexture source = pick(*mr);
            REQUIRE(bool(source));
            const FgTexture out = graph.import("copy", copy, &copyState, eng::rhi::ResourceState::CopySrc, {kN, kN});
            auto c = post->addCopy(graph, source, {kN, kN}, "test copy", out);
            REQUIRE(c.has_value());
        });
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        return texels();
    }
    // The scene's linear colour, straight into `copy`.
    std::vector<std::array<double, 4>> linear() {
        eng::rhi::ICommandList& cmd = d.beginFrame();
        REQUIRE(mr->enableMotion(false).has_value());
        REQUIRE(mr->update(0, false).has_value());
        FrameGraph graph(d, pool);
        FrameParams p = frame;
        p.linearOutput = true;
        mr->resize(kN, kN);
        REQUIRE(mr->addPasses(graph, graph.import("copy", copy, &copyState, eng::rhi::ResourceState::CopySrc, {kN, kN}), p).has_value());
        const eng::Result<void> r = graph.execute(cmd);
        pool.endFrame();
        REQUIRE(d.submitAndWait().has_value());
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        return texels();
    }
    std::vector<std::array<double, 4>> texels() {
        auto bytes = d.readbackSubresource(copy, 0, 0);
        REQUIRE(bytes.has_value());
        std::vector<std::array<double, 4>> out(size_t(kN) * kN);
        for (size_t i = 0; i < out.size(); ++i) {
            for (size_t c = 0; c < 4; ++c) {
                uint16_t h = 0;
                std::memcpy(&h, bytes->data() + (i * 4 + c) * 2, 2);
                out[i][c] = half(h);
            }
        }
        return out;
    }
    std::vector<std::array<double, 4>> motion(double time) {
        return frameOf(time, [](ModelRenderer& m) { return m.motion(); });
    }
    std::vector<std::byte> copyBytes() { // the texture kept by the last frame
        auto bytes = d.readbackSubresource(copy, 0, 0);
        REQUIRE(bytes.has_value());
        return std::move(*bytes);
    }
    // What the last frame drew, from the scene that it left.
    Snapshot snapshot() const {
        Snapshot s;
        s.viewProj = frame.proj * frame.view;
        for (uint32_t i = 0; i < inst.draws.size(); ++i) {
            const scene::DrawNode& dn = inst.draws[i];
            if (!dn.visible || !dn.nodeVisible) {
                continue;
            }
            for (const asset::Primitive& p : model.meshes[dn.mesh].primitives) {
                Shape shape;
                shape.draw = i;
                shape.prim = &p;
                shape.cull = p.material < 0 || !model.materials[p.material].doubleSided;
                shape.flip = dn.negativeScale;
                std::vector<PbrVertex> v(p.vertexCount);
                const bool skinned = model.nodes[dn.node].skin >= 0 && !p.joints[0].empty();
                deformCpu(p, skinned ? std::span<const scene::Mat4>(dn.joints) : std::span<const scene::Mat4>{}, dn.morphWeights, v);
                for (const PbrVertex& x : v) {
                    shape.positions.push_back(transform(dn.world.m, {x.position[0], x.position[1], x.position[2], 1.0}));
                }
                s.shapes.push_back(std::move(shape));
            }
        }
        return s;
    }
    void closeAll() {
        d.destroy(copy);
        close();
    }
};

// The background motion of a pixel centre: its view ray, rotated only.
std::array<double, 2> backgroundMotion(double px, double py, const scene::Mat4& proj, const scene::Mat4& view,
                                       const Snapshot& before) {
    const double nx = px / kN * 2 - 1, ny = 1 - py / kN * 2;
    const double vx = nx / proj.at(0, 0), vy = ny / proj.at(1, 1), vz = -1.0;
    D4 dir{};
    for (int k = 0; k < 3; ++k) { // transpose of the rotation
        dir[size_t(k)] = view.at(0, k) * vx + view.at(1, k) * vy + view.at(2, k) * vz;
    }
    const D4 c = transform(before.viewProj.m, dir);
    return {px - (c[0] / c[3] * 0.5 + 0.5) * kN, py - (0.5 - c[1] / c[3] * 0.5) * kN};
}

// Expected motion per pixel, sampled at the pixel centre minus the jitter and at four points around it.
std::vector<Expected> expected(const MotionScene& s, const Snapshot& now, const Snapshot& before) {
    constexpr double kAround = 0.1;
    const double offsets[5][2] = {{0, 0}, {kAround, 0}, {-kAround, 0}, {0, kAround}, {0, -kAround}};
    std::vector<Expected> out;
    for (const auto& o : offsets) {
        const double sx = 0.5 + o[0] - s.frame.jitterPixels[0], sy = 0.5 + o[1] - s.frame.jitterPixels[1];
        std::vector<double> z(size_t(kN) * kN, 1.0);
        std::vector<Expected> e(z.size());
        for (uint32_t y = 0; y < kN; ++y) {
            for (uint32_t x = 0; x < kN; ++x) {
                const auto m = backgroundMotion(x + sx, y + sy, s.frame.proj, s.frame.view, before);
                e[size_t(y) * kN + x] = {-1, m[0], m[1]};
            }
        }
        for (const Shape& shape : now.shapes) {
            const auto old = std::find_if(before.shapes.begin(), before.shapes.end(), [&](const Shape& b) {
                return b.draw == shape.draw && b.prim == shape.prim;
            });
            // A draw without history: the camera's motion only.
            const std::vector<D4>& previous = old != before.shapes.end() ? old->positions : shape.positions;
            for (size_t t = 0; t + 2 < shape.prim->indices.size(); t += 3) {
                double px[3], py[3], w[3], depth[3];
                D4 was[3];
                bool behind = false;
                for (size_t k = 0; k < 3; ++k) {
                    const uint32_t v = shape.prim->indices[t + k];
                    const D4 c = transform(now.viewProj.m, shape.positions[v]);
                    behind = behind || c[3] <= 0;
                    px[k] = (c[0] / c[3] * 0.5 + 0.5) * kN;
                    py[k] = (0.5 - c[1] / c[3] * 0.5) * kN;
                    depth[k] = c[2] / c[3];
                    w[k] = c[3];
                    was[k] = transform(before.viewProj.m, previous[v]);
                }
                REQUIRE_FALSE(behind);
                const double area = (px[1] - px[0]) * (py[2] - py[0]) - (px[2] - px[0]) * (py[1] - py[0]);
                // y down: a counter-clockwise front face has a negative area.
                if (area == 0.0 || (shape.cull && (area > 0) != shape.flip)) {
                    continue;
                }
                const auto range = [](double lo, double hi, double at) {
                    return std::pair{std::max(0, int(std::floor(lo - at))), std::min(int(kN) - 1, int(std::ceil(hi - at)))};
                };
                const auto [x0, x1] = range(std::min({px[0], px[1], px[2]}), std::max({px[0], px[1], px[2]}), sx);
                const auto [y0, y1] = range(std::min({py[0], py[1], py[2]}), std::max({py[0], py[1], py[2]}), sy);
                for (int y = y0; y <= y1; ++y) {
                    for (int x = x0; x <= x1; ++x) {
                        const double cx = x + sx, cy = y + sy;
                        double b[3];
                        for (size_t k = 0; k < 3; ++k) {
                            const size_t i = (k + 1) % 3, j = (k + 2) % 3;
                            b[k] = ((px[i] - cx) * (py[j] - cy) - (px[j] - cx) * (py[i] - cy)) / area;
                        }
                        if (b[0] < 0 || b[1] < 0 || b[2] < 0) {
                            continue;
                        }
                        const double d = b[0] * depth[0] + b[1] * depth[1] + b[2] * depth[2];
                        const size_t at = size_t(y) * kN + size_t(x);
                        if (d >= z[at]) {
                            continue;
                        }
                        z[at] = d;
                        D4 c{};
                        for (size_t k = 0; k < 3; ++k) {
                            for (size_t n = 0; n < 4; ++n) {
                                c[n] += b[k] / w[k] * was[k][n];
                            }
                        }
                        e[at] = {int(shape.draw), cx - (c[0] / c[3] * 0.5 + 0.5) * kN, cy - (0.5 - c[1] / c[3] * 0.5) * kN};
                    }
                }
            }
        }
        if (out.empty()) {
            out = std::move(e);
            continue;
        }
        for (size_t i = 0; i < out.size(); ++i) {
            if (e[i].draw != out[i].draw || std::hypot(e[i].x - out[i].x, e[i].y - out[i].y) > 0.05) {
                out[i].draw = -2;
            }
        }
    }
    return out;
}

struct Compared {
    size_t known = 0, geometry = 0, wrong = 0;
    double most = 0; // expected motion, pixels
    std::set<int> movingDraws; // draws with a pixel that moves by more than 0.1 px
};
Compared compare(const std::vector<std::array<double, 4>>& got, const std::vector<Expected>& want) {
    Compared c;
    double worst = 0;
    std::string where;
    for (size_t i = 0; i < want.size(); ++i) {
        if (want[i].draw == -2) {
            continue;
        }
        ++c.known;
        c.geometry += want[i].draw >= 0 ? 1 : 0;
        if (want[i].draw >= 0) {
            const double length = std::hypot(want[i].x, want[i].y);
            c.most = std::max(c.most, length);
            if (length > 0.1) {
                c.movingDraws.insert(want[i].draw);
            }
        }
        const double error = std::hypot(got[i][0] * kN - want[i].x, got[i][1] * kN - want[i].y);
        if (!(error <= 0.05)) {
            ++c.wrong;
            if (!(error <= worst)) {
                worst = error;
                where = std::format("({}, {}) draw {}: {:.3f}, {:.3f} px, expected {:.3f}, {:.3f}", i % kN, i / kN, want[i].draw,
                                    got[i][0] * kN, got[i][1] * kN, want[i].x, want[i].y);
            }
        }
    }
    INFO(where);
    CHECK(c.wrong == 0);
    CHECK(c.known > kN * kN / 2);
    CHECK(c.geometry > 500);
    return c;
}

bool allZero(const std::vector<std::array<double, 4>>& m) {
    return std::all_of(m.begin(), m.end(), [](const auto& p) { return p[0] == 0.0 && p[1] == 0.0; });
}

// Frame at `t0`, then at `t1`; the second one's motion against the oracle.
Compared moved(MotionScene& s, double t0, double t1, const std::function<void()>& between = {}) {
    CHECK(allZero(s.motion(t0)));
    CHECK(s.mr->motionReset());
    CHECK(s.mr->lastMovedDraws() == 0);
    const Snapshot before = s.snapshot();
    if (between) {
        between();
    }
    const auto got = s.motion(t1);
    CHECK_FALSE(s.mr->motionReset());
    CHECK(s.mr->historyFrame() == 2);
    const Snapshot now = s.snapshot();
    return compare(got, expected(s, now, before));
}

eng::Camera fit(const scene::SceneInstance& inst) {
    const scene::FitCamera fc = scene::fitCamera(inst, 1.0f);
    eng::Camera c;
    c.position = {fc.position[0], fc.position[1], fc.position[2]};
    c.target = {fc.target[0], fc.target[1], fc.target[2]};
    c.up = {fc.up[0], fc.up[1], fc.up[2]};
    c.yfov = fc.yfov;
    c.znear = fc.znear;
    c.zfar = fc.zfar;
    return c;
}
// Moves the camera sideways and turns it.
void pan(MotionScene& s) {
    eng::Camera c = fit(s.inst);
    const float distance = std::hypot(c.position[0] - c.target[0], c.position[1] - c.target[1], c.position[2] - c.target[2]);
    c.position[0] += 0.05f * distance;
    c.position[1] += 0.03f * distance;
    c.target[0] += 0.02f * distance;
    s.camera(c);
}

std::filesystem::path f04(const char* name) { return u8(ENG_TEST_ASSET_DIR) / "f04" / name; }

DirectScene::Setup everythingMoves() { // every node, morph weight and `visible` can change
    DirectScene::Setup s;
    s.writes = [](const asset::ModelData& m) {
        eng::interactivity::WriteSet w;
        w.nodes.assign(m.nodes.size(), 1);
        w.meshWeights.assign(m.meshes.size(), 1);
        w.materials.assign(m.materials.size(), 0);
        w.lights.assign(m.lights.size(), 0);
        w.cameras.assign(m.cameras.size(), 0);
        w.visibility = true;
        return w;
    };
    return s;
}

} // namespace

TEST_CASE("T0 has no motion vectors") {
    if (!t0()) {
        return;
    }
    Device dev;
    DirectScene s(*dev.d, sample("BoxAnimated"), 64);
    s.settings.taa = true; // resolvePostSettings never says so on T0
    s.render(0.0);
    s.render(0.1);
    CHECK_FALSE(bool(s.mr->motion()));
    CHECK(s.mr->lastMovedDraws() == 0);
    s.close();
}

TEST_CASE("a still scene has no motion; first frame, reset and the same time twice") {
    if (t0()) {
        return;
    }
    Device dev;
    MotionScene s(*dev.d, sample("BoxAnimated"));
    CHECK(allZero(s.motion(0.5)));
    CHECK(s.mr->motionReset());
    CHECK(s.mr->historyFrame() == 1);
    CHECK_FALSE(allZero(s.motion(0.6)));
    CHECK(s.mr->lastMovedDraws() == 1);
    CHECK(allZero(s.motion(0.6)));
    CHECK_FALSE(s.mr->motionReset());
    CHECK(s.mr->lastMovedDraws() == 0);
    CHECK(s.mr->historyFrame() == 3);
    s.mr->resetHistory();
    CHECK(s.mr->historyFrame() == 0);
    pan(s);
    CHECK(allZero(s.motion(0.5)));
    CHECK(s.mr->motionReset());
    CHECK(s.mr->lastMovedDraws() == 0);
    CHECK_FALSE(allZero(s.motion(0.6))); // later the moving box is inside the other one
    // A rebuild (Renderer.cpp rebuildDirty): a new renderer that adopts the state of the old one.
    std::vector<asset::Diagnostic> diags;
    auto fresh = ModelRenderer::create(s.d, u8(ENG_TEST_SHADER_LIB_DIR), s.format, s.model, s.inst, EnvironmentDesc{}, diags);
    REQUIRE(fresh.has_value());
    (*fresh)->adoptState(*s.mr);
    s.mr = std::move(*fresh);
    CHECK(allZero(s.motion(0.5)));
    CHECK(s.mr->motionReset());
    // Off and on again.
    s.DirectScene::motion = false;
    s.render(1.1);
    CHECK_FALSE(bool(s.mr->motion()));
    s.DirectScene::motion = true;
    CHECK(allZero(s.motion(1.2)));
    CHECK(s.mr->motionReset());
    s.closeAll();
}

TEST_CASE("the motion passes run only for a consumer") {
    if (t0()) {
        return;
    }
    Device dev;
    DirectScene s(*dev.d, sample("BoxAnimated"), 64);
    s.settings.forceHdr = true;
    s.render(0.0);
    const uint32_t passes = s.stats.passes;
    CHECK(s.stats.culled == 0);
    s.motion = true;
    s.render(0.0);
    s.render(0.1);
    CHECK(s.mr->lastMovedDraws() == 1);
    CHECK(s.stats.passes == passes);
    CHECK(s.stats.culled == 2);
    s.settings.taa = true; // plan F8 Task 5: the consumer
    s.render(0.2);
    CHECK(s.stats.passes == passes + 3); // two for the motion, taa
    CHECK(s.stats.culled == 0);
    s.close();
}

TEST_CASE("camera motion") {
    if (t0()) {
        return;
    }
    Device dev;
    for (const std::array<float, 2> jitter : {std::array{0.0f, 0.0f}, std::array{0.375f, -0.2f}}) {
        CAPTURE(jitter[0]);
        MotionScene s(*dev.d, sample("DamagedHelmet"));
        s.frame.jitterPixels = jitter;
        const Compared c = moved(s, 0.0, 0.0, [&] { pan(s); });
        CHECK(c.most > 2.0);
        CHECK(s.mr->lastMovedDraws() == 0);
        s.closeAll();
    }
}

TEST_CASE("node animation, skin, morph, the CPU path") {
    if (t0()) {
        return;
    }
    Device dev;
    struct Row {
        std::filesystem::path file;
        double from, to;
    };
    const Row rows[] = {{sample("BoxAnimated"), 0.6, 0.65},
                        {sample("SimpleSkin"), 0.5, 0.55},
                        {sample("SimpleMorph"), 0.5, 0.6},
                        {sample("Fox"), 0.2, 0.225},
                        {f04("scale_flip.gltf"), 0.2, 0.25}};
    for (const bool cpu : {false, true}) {
        CAPTURE(cpu);
        const Cvar force("r.Deform.ForceCpu", cpu ? "1" : "0");
        for (const Row& r : rows) {
            CAPTURE(r.file.string());
            for (const bool camera : {false, true}) {
                CAPTURE(camera);
                MotionScene s(*dev.d, r.file);
                s.frame.jitterPixels = {-0.3f, 0.45f};
                const Compared c = moved(s, r.from, r.to, [&] {
                    if (camera) {
                        pan(s);
                    }
                });
                CHECK(c.most > 0.5);
                CHECK(s.mr->lastMovedDraws() >= 1);
                s.closeAll();
            }
        }
    }
}

TEST_CASE("skin and morph targets in one draw") {
    if (t0()) {
        return;
    }
    Device dev;
    for (const bool cpu : {false, true}) {
        CAPTURE(cpu);
        const Cvar force("r.Deform.ForceCpu", cpu ? "1" : "0");
        DirectScene::Setup setup = everythingMoves();
        setup.edit = [](asset::ModelData& m) { // SimpleSkin with one target that widens it
            asset::Primitive& p = m.meshes[0].primitives[0];
            asset::MorphTarget t;
            for (const auto& v : p.position) {
                t.position.push_back({v[0], 0.1f * v[1], 0.0f});
            }
            p.targets.push_back(std::move(t));
            m.meshes[0].weights = {0.0f};
        };
        MotionScene s(*dev.d, sample("SimpleSkin"), setup);
        const uint32_t clip[] = {0};
        const auto poseAt = [&](double time, float weight) {
            scene::Pose p = scene::restPose(s.model);
            scene::applyAnimations(s.model, clip, time, true, p);
            p.meshWeights[0] = {weight};
            return p;
        };
        const scene::Pose a = poseAt(0.5, 0.2f), b = poseAt(0.53, 0.35f), c = poseAt(0.53, 0.5f);
        s.mr->setExternalPose(&a, 1);
        CHECK(moved(s, 0, 0, [&] { s.mr->setExternalPose(&b, 2); }).most > 0.5);
        CHECK(s.mr->lastMovedDraws() == 1);
        const Snapshot before = s.snapshot(); // the weight alone
        s.mr->setExternalPose(&c, 3);
        const auto got = s.motion(0);
        compare(got, expected(s, s.snapshot(), before));
        CHECK(s.mr->lastMovedDraws() == 1);
        s.closeAll();
    }
}

TEST_CASE("pose layers") {
    if (t0()) {
        return;
    }
    Device dev;
    MotionScene s(*dev.d, sample("Fox"));
    const auto layers = [&](double time) {
        return std::vector{scene::resolveLayer(s.model, 1, time, true, 1.0f, {}, {}),
                           scene::resolveLayer(s.model, 2, time * 1.5, true, 0.5f, {}, {})};
    };
    s.mr->setLayers(layers(0.3));
    CHECK(moved(s, 0, 0, [&] { s.mr->setLayers(layers(0.32)); }).most > 0.5);
    CHECK(s.mr->lastMovedDraws() == 1);
    // The same pose again: update() runs, nothing moved.
    s.mr->setLayers(layers(0.32));
    CHECK(allZero(s.motion(0)));
    CHECK(s.mr->lastMovedDraws() == 0);
    s.closeAll();
}

TEST_CASE("a behaviour graph moves, hides and shows a node") {
    if (t0()) {
        return;
    }
    Device dev;
    MotionScene s(*dev.d, sample("BoxTextured"), everythingMoves());
    const int node = s.inst.draws[0].node;
    const auto at = [&](float x, bool visible) {
        scene::Pose p = scene::restPose(s.model);
        p.nodes[node].translation[0] += x;
        p.visible[node] = visible ? 1 : 0;
        return p;
    };
    const scene::Pose first = at(0, true), second = at(0.1f, true), hidden = at(0.1f, false), shown = at(0.2f, true),
                      last = at(0.25f, true);
    s.mr->setExternalPose(&first, 1);
    CHECK(moved(s, 0, 0, [&] { s.mr->setExternalPose(&second, 2); }).most > 2.0);
    CHECK(s.mr->lastMovedDraws() == 1);
    s.mr->setExternalPose(&hidden, 3);
    CHECK(allZero(s.motion(0)));
    s.mr->setExternalPose(&shown, 4); // moved while it was hidden: no history of its own
    CHECK(allZero(s.motion(0)));
    CHECK_FALSE(s.mr->motionReset());
    CHECK(s.mr->lastMovedDraws() == 0);
    const Snapshot before = s.snapshot();
    s.mr->setExternalPose(&last, 5);
    const auto got = s.motion(0);
    compare(got, expected(s, s.snapshot(), before));
    CHECK(s.mr->lastMovedDraws() == 1);
    s.closeAll();
}

TEST_CASE("MASK draws move where their texture is, BLEND draws not at all") {
    if (t0()) {
        return;
    }
    Device dev;
    MotionScene s(*dev.d, sample("AlphaBlendModeTest"), everythingMoves());
    s.frame.environmentBackground = false;
    using Mode = asset::AlphaMode;
    for (const Mode mode : {Mode::Mask, Mode::Blend}) {
        CAPTURE(int(mode));
        scene::Pose rest = scene::restPose(s.model), hidden = rest, shifted = rest;
        uint32_t draws = 0;
        for (const scene::DrawNode& dn : s.inst.draws) {
            const auto& prims = s.model.meshes[dn.mesh].primitives;
            const bool chosen = std::any_of(prims.begin(), prims.end(), [&](const asset::Primitive& p) {
                return p.material >= 0 && s.model.materials[p.material].alphaMode == mode;
            });
            if (chosen) {
                hidden.visible[dn.node] = 0;
                shifted.nodes[dn.node].translation[0] += 0.01f;
                ++draws;
            }
        }
        REQUIRE(draws > 0);
        const uint64_t v = mode == Mode::Mask ? 10 : 20;
        s.mr->resetHistory();
        s.mr->setExternalPose(&hidden, v);
        const std::vector<uint8_t> without = s.render();
        s.mr->setExternalPose(&shifted, v + 1);
        const std::vector<uint8_t> with = s.render();
        s.mr->setExternalPose(&rest, v + 2);
        (void)s.motion(0);
        s.mr->setExternalPose(&shifted, v + 3);
        const auto got = s.motion(0);
        size_t drawn = 0, moving = 0, stray = 0;
        for (size_t i = 0; i < got.size(); ++i) {
            const bool differs = std::memcmp(&without[i * 4], &with[i * 4], 3) != 0;
            const bool moves = got[i][0] != 0.0 || got[i][1] != 0.0;
            drawn += differs ? 1 : 0;
            moving += moves ? 1 : 0;
            stray += moves && !differs ? 1 : 0;
        }
        CAPTURE(drawn);
        CAPTURE(moving);
        REQUIRE(drawn > 1000);
        if (mode == Mode::Mask) {
            CHECK(s.mr->lastMovedDraws() == draws);
            CHECK(stray <= drawn / 100); // a surface of the colour behind it
            CHECK(moving >= drawn * 7 / 10); // the rest: shadows and light that the other draws lost or got
        } else {
            CHECK(s.mr->lastMovedDraws() == 0);
            CHECK(moving == 0);
        }
    }
    s.closeAll();
}

TEST_CASE("opaqueColor") {
    if (t0()) {
        return;
    }
    Device dev;
    {
        DirectScene s(*dev.d, sample("BoxTextured"), 64);
        s.settings.forceHdr = s.settings.opaqueColor = true;
        s.render();
        CHECK_FALSE(bool(s.mr->opaqueColor()));
        s.close();
    }
    for (const std::string name : {"AlphaBlendModeTest", "TransmissionTest"}) {
        CAPTURE(name);
        MotionScene s(*dev.d, sample(name.c_str()), everythingMoves());
        s.settings.opaqueColor = true;
        const std::vector<uint8_t> image = s.render();
        const auto got = s.frameOf(0, [](ModelRenderer& m) { return m.opaqueColor(); });
        CHECK(s.image() == image);
        s.settings.opaqueColor = false; // not asked for: one main pass, the same image
        const uint32_t split = s.stats.passes;
        CHECK(s.render() == image);
        CHECK_FALSE(bool(s.mr->opaqueColor()));
        CHECK(s.stats.passes < split);
        scene::Pose opaque = scene::restPose(s.model);
        for (const scene::DrawNode& dn : s.inst.draws) {
            for (const asset::Primitive& p : s.model.meshes[dn.mesh].primitives) {
                const asset::Material* m = p.material < 0 ? nullptr : &s.model.materials[p.material];
                if (m && (m->alphaMode == asset::AlphaMode::Blend || (m->transmission && m->transmission->factor > 0.0f))) {
                    opaque.visible[dn.node] = 0;
                }
            }
        }
        s.mr->setExternalPose(&opaque, 1);
        const auto want = s.linear();
        size_t different = 0;
        for (size_t i = 0; i < got.size(); ++i) {
            for (size_t c = 0; c < 3; ++c) {
                if (std::abs(got[i][c] - want[i][c]) > 1e-3 * std::max(1.0, std::abs(want[i][c]))) {
                    ++different;
                    break;
                }
            }
        }
        CHECK(different == 0);
        s.closeAll();
    }
}

TEST_CASE("lastMovedDraws counts every moving draw of fox-x10") {
    if (t0()) {
        return;
    }
    Device dev;
    DirectScene s(*dev.d, f04("fox-x10.gltf"), 64);
    s.settings.taa = true;
    s.render(0.1);
    CHECK(s.mr->lastMovedDraws() == 0);
    s.render(0.1 + 1.0 / 60.0);
    CHECK(s.mr->lastMovedDraws() == s.inst.draws.size());
    CHECK(s.inst.draws.size() == 10);
    s.render(0.1 + 1.0 / 60.0);
    CHECK(s.mr->lastMovedDraws() == 0);
    s.close();
}

TEST_CASE("the inputs of an upscaler: time step and reset") {
    if (t0()) {
        return;
    }
    Device dev;
    DirectScene s(*dev.d, sample("BoxAnimated"), 64);
    s.settings.taa = true;
    s.frame.deltaSeconds = 0.02f;
    s.render(0.5);
    CHECK(s.post->lastInputs().reset);
    CHECK(s.post->lastInputs().deltaSeconds == 0.0f);
    s.render(0.52);
    CHECK_FALSE(s.post->lastInputs().reset);
    CHECK(s.post->lastInputs().deltaSeconds == 0.02f);
    CHECK(bool(s.post->lastInputs().motion));
    s.mr->resetHistory();
    s.render(0.54);
    CHECK(s.post->lastInputs().reset);
    CHECK(s.post->lastInputs().deltaSeconds == 0.0f);
    s.close();
}

TEST_CASE("the time step of an upscaler through the facade: the one between two setTime calls") {
    if (t0()) {
        return;
    }
    Fixture f = open(sample("BoxAnimated"));
    const Cvar taa("r.TAA.Enable", "1");
    const auto inputsAt = [&](double time) {
        f.r->setTime(time);
        (void)render(f);
        return postChain(*f.r).lastInputs();
    };
    const UpscalerInputs first = inputsAt(0.5);
    CHECK(first.reset);
    CHECK(first.deltaSeconds == 0.0f);
    const UpscalerInputs second = inputsAt(0.52);
    CHECK_FALSE(second.reset);
    CHECK(second.deltaSeconds == doctest::Approx(0.02).epsilon(1e-6));
    CHECK(inputsAt(0.52).deltaSeconds == 0.0f); // the time stands still
    CHECK(inputsAt(0.6).deltaSeconds == doctest::Approx(0.08).epsilon(1e-6));
    const UpscalerInputs back = inputsAt(0.1);
    CHECK(back.reset);
    CHECK(back.deltaSeconds == 0.0f);
    done(f);
}

TEST_CASE("a running behaviour graph through the facade") {
    if (t0()) {
        return;
    }
    // onStart plays an animation that moves node 0 and stops it at 0.5 s; node 1 stays.
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f16" / "animation.gltf");
    const Cvar taa("r.TAA.Enable", "1");
    const auto x = [&] {
        const auto m = f.r->nodeWorldMatrix(f.scene, 0);
        REQUIRE(m.has_value());
        return (*m)[12];
    };
    const auto at = [&](double seconds) {
        REQUIRE(f.r->tickInteractivity(seconds).has_value());
        REQUIRE(f.r->renderFrame().has_value());
        return f.r->frameStats();
    };
    REQUIRE(f.r->startInteractivity(f.scene).has_value());
    CHECK(at(0.0).historyFrame == 0);
    const float x0 = x();
    for (uint64_t i = 1; i <= 3; ++i) {
        const eng::FrameStats s = at(0.1 * double(i));
        CHECK(s.historyFrame == i);
        CHECK(s.movedDraws == 1);
    }
    CHECK(x() != x0);
    CHECK(at(0.7).movedDraws == 1); // to the stop time
    const eng::FrameStats still = at(0.8);
    CHECK(still.historyFrame == 5);
    CHECK(still.movedDraws == 0);
    done(f);
}

TEST_CASE("a material variant starts a new history") {
    if (t0()) {
        return;
    }
    Fixture f = open(sample("MaterialsVariantsShoe")); // nothing moves in it
    const Cvar taa("r.TAA.Enable", "1");
    const auto frame = [&] {
        REQUIRE(f.r->renderFrame().has_value());
        return f.r->frameStats().historyFrame;
    };
    CHECK(frame() == 0);
    CHECK(frame() == 1);
    for (const int variant : {1, 0, -1}) {
        CAPTURE(variant);
        REQUIRE(f.r->setMaterialVariant(f.scene, variant).has_value());
        CHECK(frame() == 0);
        CHECK(frame() == 1);
        REQUIRE(f.r->setMaterialVariant(f.scene, variant).has_value()); // the current one: no change
        CHECK(frame() == 2);
    }
    done(f);
}

// Plan F8 Task 7: the main pass draws the row of cubes under the animated node with instanced draws, together with cubes that
// stand still. The motion pass takes the batches apart (Passes.cpp addMotion): every cube has its own previous matrix.
TEST_CASE("instanced draws: every instance has its own motion, the same as with single draws") {
    if (t0()) {
        return;
    }
    const std::filesystem::path file = u8(ENG_TEST_ASSET_DIR) / "f08" / "instances_grid.gltf";
    eng::Camera close; // closer than the fit camera: each cube of the row is a few pixels wide
    close.position = {0.0f, 7.0f, 7.5f};
    close.target = {0.0f, 2.0f, -1.5f};
    close.yfov = 0.8f;
    close.znear = 0.1f;
    close.zfar = 60.0f;
    {
        Device dev;
        MotionScene s(*dev.d, file);
        s.frame.jitterPixels = {-0.3f, 0.45f};
        std::set<int> row; // indices into the draws
        for (size_t i = 0; i < s.inst.draws.size(); ++i) {
            if (s.model.nodes[s.inst.draws[i].node].name == "row") {
                row.insert(int(i));
            }
        }
        REQUIRE(row.size() == 7);
        for (const bool camera : {false, true}) {
            CAPTURE(camera);
            std::vector<std::byte> motion[2];
            std::vector<uint8_t> image[2];
            for (const bool instancing : {false, true}) {
                CAPTURE(instancing);
                const Cvar c("r.Instancing.Enable", instancing ? "1" : "0");
                s.mr->resetHistory();
                s.camera(close);
                const Compared r = moved(s, 0.4, 0.5, [&] {
                    if (camera) {
                        eng::Camera to = close;
                        to.position[0] += 0.3f;
                        to.target[1] += 0.1f;
                        s.camera(to);
                    }
                });
                CHECK(s.mr->lastMovedDraws() == row.size());
                CHECK(r.most > 2.0);
                if (!camera) {
                    CHECK(r.movingDraws == row); // each of them is seen, nothing else moves
                }
                motion[instancing] = s.copyBytes();
                image[instancing] = s.image();
            }
            CHECK(motion[0] == motion[1]);
            CHECK(image[0] == image[1]);
        }
        s.closeAll();
    }
    // Through the facade, which counts the draws: the frames above had instanced draws.
    Fixture f = open(file);
    f.r->setCamera(close);
    const Cvar taa("r.TAA.Enable", "1"), noCache("r.Shadow.Cache", "0"), single("r.Shadow.MergeCasters", "0");
    eng::FrameStats stats[2];
    std::vector<uint8_t> image[2];
    for (const bool instancing : {false, true}) {
        CAPTURE(instancing);
        const Cvar c("r.Instancing.Enable", instancing ? "1" : "0");
        f.r->resetTemporalHistory();
        f.r->setTime(0.4);
        (void)render(f);
        CHECK(f.r->frameStats().movedDraws == 0);
        f.r->setTime(0.5);
        image[instancing] = render(f).rgba8;
        stats[instancing] = f.r->frameStats();
        CHECK(stats[instancing].historyFrame == 1);
        CHECK(stats[instancing].movedDraws == 7);
    }
    CHECK(stats[1].drawCalls - stats[1].shadowDraws < stats[0].drawCalls - stats[0].shadowDraws);
    CHECK(image[0] == image[1]);
    done(f);
}

TEST_CASE("the facade starts a new history by itself") {
    Fixture f = open(sample("Fox"));
    const Cvar taa("r.TAA.Enable", "1");
    const Cvar percentage("r.ScreenPercentage", "100"), force("r.Deform.ForceCpu", "0"); // put back at the end
    const auto setCvar = [](const char* name, const char* value) {
        REQUIRE(eng::CVarRegistry::get().set(name, value, eng::CVarSource::Console));
    };
    const auto frame = [&] {
        REQUIRE(f.r->renderFrame().has_value());
        return f.r->frameStats();
    };
    if (t0()) {
        frame();
        const eng::FrameStats s = frame();
        CHECK(s.historyFrame == 0);
        CHECK(s.movedDraws == 0);
        done(f);
        return;
    }
    double time = 0.0;
    const auto next = [&](double step = 0.02) {
        f.r->setTime(time += step);
        return frame();
    };
    // Continues: two more frames count on. Then `change`: the next frame starts at 0, the one after it goes on.
    const auto restarts = [&](const std::string& what, const std::function<void()>& change) {
        CAPTURE(what);
        next();
        const uint64_t before = next().historyFrame;
        CHECK(next().historyFrame == before + 1);
        change();
        const eng::FrameStats first = next();
        CHECK(first.historyFrame == 0);
        CHECK(first.movedDraws == 0);
        const eng::FrameStats second = next();
        CHECK(second.historyFrame == 1);
        CHECK(second.movedDraws == 1);
    };
    CHECK(next().historyFrame == 0);
    CHECK(next().movedDraws == 1);
    restarts("resetTemporalHistory", [&] { f.r->resetTemporalHistory(); });
    restarts("resize", [&] { f.r->resize(kSize / 2, kSize / 2); });
    restarts("r.ScreenPercentage", [&] { setCvar("r.ScreenPercentage", "50"); });
    restarts("time jump", [&] { time += 1.0; });
    restarts("time back", [&] { time -= 0.5; });
    restarts("rebuild", [&] {
        setCvar("r.Deform.ForceCpu", "1");
    });
    setCvar("r.Deform.ForceCpu", "0");
    next();
    restarts("r.TAA.Enable", [&] {
        setCvar("r.TAA.Enable", "0");
        CHECK(next().historyFrame == 0);
        CHECK(next().historyFrame == 0);
        setCvar("r.TAA.Enable", "1");
    });
    restarts("another scene in between", [&] {
        auto other = f.r->instantiate(f.asset); // active
        REQUIRE(other.has_value());
        CHECK(next().historyFrame == 0);
        CHECK(next().historyFrame == 1);
        f.r->setActiveScene(f.scene);
    });
    // Layers: time and weight go on, another animation or a jump does not.
    std::vector<eng::AnimationLayer> layers(1);
    layers[0].animation = 1;
    const auto setLayers = [&] { REQUIRE(f.r->setAnimationLayers(f.scene, layers).has_value()); };
    const auto play = [&] {
        layers[0].time += 0.02;
        setLayers();
        return frame();
    };
    setLayers();
    CHECK(frame().historyFrame == 0);
    layers[0].weight = 0.9f;
    eng::FrameStats s = play();
    CHECK(s.historyFrame == 1);
    CHECK(s.movedDraws == 1);
    layers[0].animation = 2;
    CHECK(play().historyFrame == 0);
    CHECK(play().historyFrame == 1);
    layers[0].time += 0.5;
    CHECK(play().historyFrame == 0);
    done(f);
}
