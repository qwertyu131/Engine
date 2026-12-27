// Diffuse environment light from spherical harmonics (plan F8 Task 9; engine/renderer/IblSh.h, r.IBL.DiffuseMode = SH).
//
//   renderer_ibl_sh_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12 [doctest options]
//                                                                 (ctest unit.renderer.ibl_sh.<backend>)
//
// The projection against closed forms, against the prefiltered irradiance cube, and the shader against evaluateIrradiance():
// quads whose normals point in every direction, a white material without any reflection, read back as linear light. Its own
// process: it sets cvars at Console.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "DirectScene.h"
#include "RendererTestMain.h"
#include "renderer/Ibl.h"
#include "renderer/IblSh.h"
#include "renderer/builtin/Ibl.h"

#include <chrono>
#include <functional>

using namespace facade_test;
using namespace eng::renderer;
namespace rhi = eng::rhi;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_ibl_sh_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12"}, g_desc);
}

namespace {

using D3 = std::array<float, 3>;
constexpr float kPi = 3.14159265358979f;

D3 unit(float x, float y, float z) {
    const float l = std::sqrt(x * x + y * y + z * z);
    return {x / l, y / l, z / l};
}
// Every direction about evenly (a Fibonacci spiral).
std::vector<D3> sphere(int n) {
    std::vector<D3> out;
    for (int i = 0; i < n; ++i) {
        const float z = 1.0f - 2.0f * (float(i) + 0.5f) / float(n), r = std::sqrt(1.0f - z * z), a = float(i) * 2.39996323f;
        out.push_back({r * std::cos(a), r * std::sin(a), z});
    }
    return out;
}
std::vector<float> cubeOf(uint32_t size, const std::function<D3(D3)>& radiance) {
    std::vector<float> out;
    for (uint32_t face = 0; face < 6; ++face) {
        for (uint32_t y = 0; y < size; ++y) {
            for (uint32_t x = 0; x < size; ++x) {
                const eng::scenes::ibl::Vec3 d = eng::scenes::ibl::cubeTexelDirection(face, x, y, size);
                const D3 c = radiance({d.x, d.y, d.z});
                out.insert(out.end(), {c[0], c[1], c[2], 1.0f});
            }
        }
    }
    return out;
}
double worstAgainst(const ShIrradiance& sh, const std::function<D3(D3)>& want) {
    double w = 0;
    for (const D3& n : sphere(500)) {
        const D3 got = evaluateIrradiance(sh, n), e = want(n);
        for (size_t c = 0; c < 3; ++c) {
            w = std::max(w, double(std::abs(got[c] - e[c])));
        }
    }
    return w;
}
double fromHalf(uint16_t h) {
    const int e = (h >> 10) & 31, m = h & 1023;
    const double v = e == 0 ? std::ldexp(m, -24) : e == 31 ? HUGE_VAL : std::ldexp(1024 + m, e - 25);
    return h & 0x8000 ? -v : v;
}

} // namespace

TEST_SUITE("renderer.ibl_sh") {

// evaluateIrradiance() is E / pi, what the irradiance cube holds too: of a constant environment the constant.
TEST_CASE("closed forms: constant, one axis, one direction") {
    for (const uint32_t size : {16u, 64u}) {
        CAPTURE(size);
        CHECK(worstAgainst(projectIrradiance(size, cubeOf(size, [](D3) { return D3{0.25f, 1.0f, 3.0f}; })),
                           [](D3) { return D3{0.25f, 1.0f, 3.0f}; }) < 1e-3);
        // L = 1 + d.a along an axis: the cosine lobe scales band 1 by 2/3.
        CHECK(worstAgainst(projectIrradiance(size, cubeOf(size, [](D3 d) { return D3{1 + d[0], 1 + d[1], 1 + d[2]}; })),
                           [](D3 n) { return D3{1 + n[0] * 2 / 3, 1 + n[1] * 2 / 3, 1 + n[2] * 2 / 3}; }) < 1e-3);
    }
    // L = max(0, d.a): bands 0 .. 2 of the clamped cosine are 1/4, 1/2 and 5/16 (times P_l), the lobe's 1, 2/3 and 1/4.
    const D3 a = unit(1, 2, -0.5f);
    const auto lobe = [&](D3 d) {
        const float v = std::max(0.0f, d[0] * a[0] + d[1] * a[1] + d[2] * a[2]);
        return D3{v, v, v};
    };
    CHECK(worstAgainst(projectIrradiance(64, cubeOf(64, lobe)), [&](D3 n) {
              const float x = n[0] * a[0] + n[1] * a[1] + n[2] * a[2];
              const float v = 0.25f + 0.5f * 2 / 3 * x + 5.0f / 16 / 4 * (1.5f * x * x - 0.5f);
              return D3{std::max(v, 0.0f), std::max(v, 0.0f), std::max(v, 0.0f)};
          }) < 1e-3);
}

TEST_CASE("never below 0") { // a small bright light: two bands of a lobe undershoot behind it
    const ShIrradiance sh = projectIrradiance(64, cubeOf(64, [](D3 d) { return D3{d[2] > 0.95f ? 100.0f : 0.0f, 0, 0}; }));
    float lowest = 1;
    for (const D3& n : sphere(500)) {
        lowest = std::min(lowest, evaluateIrradiance(sh, n)[0]);
    }
    CHECK(lowest == 0.0f);
}

TEST_CASE("Cannon_Exterior: against the prefiltered cube") {
    auto pano = ibl::loadHdr(u8(ENG_TEST_ASSET_DIR) / "environments" / "Cannon_Exterior.hdr");
    REQUIRE(pano.has_value());
    ibl::Params p;
    p.textureSize = 64;
    const ibl::Cube source = ibl::panoramaToCube(*pano, 64);
    const ibl::Cube irradiance = ibl::cubeMapToLambertian(source, p);
    const ShIrradiance sh = projectIrradiance(64, source.levels[0]);
    double worst = 0, brightest = 0;
    for (const D3& n : sphere(500)) {
        const D3 got = evaluateIrradiance(sh, n);
        float want[3];
        ibl::sampleCubeLod(irradiance, n.data(), 0, want);
        for (size_t c = 0; c < 3; ++c) {
            worst = std::max(worst, double(std::abs(got[c] - want[c])));
            brightest = std::max(brightest, double(want[c]));
        }
    }
    MESSAGE("largest difference " << worst << " of a largest value " << brightest << " = " << 100 * worst / brightest << " %");
    CHECK(worst < 0.1 * brightest);
}

TEST_CASE("the shader evaluates what the CPU does; the mode switches from frame to frame") {
    rhi::DeviceDesc dd;
    dd.backend = g_desc.backend;
    dd.warp = g_desc.warp;
    dd.gpuValidation = g_desc.gpuValidation;
    dd.d3d11FeatureLevelCap = g_desc.d3d11FeatureLevelCap;
    auto dev = rhi::createDevice(dd);
    REQUIRE(dev.has_value());
    rhi::IDevice& d = **dev;
    constexpr int kGrid = 16;
    const std::vector<D3> normals = sphere(kGrid * kGrid);
    DirectScene::Setup setup;
    setup.edit = [&](eng::asset::ModelData& m) {
        eng::asset::Primitive p;
        for (int i = 0; i < kGrid * kGrid; ++i) {
            const auto x = float(i % kGrid), y = float(i / kGrid);
            const auto base = static_cast<uint32_t>(p.position.size());
            for (const auto& [dx, dy] : {std::pair{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}}) {
                p.position.push_back({x + dx, y + dy, 0});
                p.normal.push_back({normals[size_t(i)][0], normals[size_t(i)][1], normals[size_t(i)][2]});
            }
            p.indices.insert(p.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        }
        p.vertexCount = static_cast<uint32_t>(p.position.size());
        p.bounds.min = {0, 0, 0};
        p.bounds.max = {float(kGrid), float(kGrid), 0};
        p.bounds.valid = true;
        eng::asset::Material white; // diffuse light alone
        white.metallicFactor = 0;
        white.specular.emplace();
        white.specular->factor = 0;
        m.materials = {white};
        p.material = 0;
        m.meshes.resize(1);
        m.meshes[0].primitives = {p};
        for (eng::asset::Node& n : m.nodes) {
            n.hasMatrix = false; // Box stands on a rotated node
        }
    };
    DirectScene s(d, sample("Box"), kSize, rhi::Format::RGBA16_FLOAT, setup);
    s.settings.forceHdr = true;
    s.frame.gammaEncode = false;
    s.frame.tonemap = uint32_t(TonemapOp::None);
    s.frame.intensity = 0.5f;
    s.frame.rotationDeg = 30.0f;
    const auto frame = [&](bool sh) {
        s.frame.shDiffuse = sh;
        const eng::Result<void> r = s.run(0);
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        auto bytes = d.readbackSubresource(s.color, 0, 0);
        REQUIRE(bytes.has_value());
        return std::move(*bytes);
    };
    const std::vector<std::byte> cube = frame(false), harmonics = frame(true);
    CHECK((cube != harmonics));
    CHECK((frame(false) == cube));
    CHECK((frame(true) == harmonics));

    const eng::scenes::ibl::Cube env = eng::scenes::ibl::environmentCube(32); // EnvironmentDesc "builtin"
    const ShIrradiance sh = projectIrradiance(env.size, env.levels[0]);
    const float c = std::cos(30.0f / 180 * kPi), sn = std::sin(30.0f / 180 * kPi);
    const eng::scene::Mat4 vp = s.frame.proj * s.frame.view;
    double worst = 0;
    for (int i = 0; i < kGrid * kGrid; ++i) {
        const float x = float(i % kGrid) + 0.5f, y = float(i / kGrid) + 0.5f;
        const float w = vp.at(3, 0) * x + vp.at(3, 1) * y + vp.at(3, 3);
        const auto px = size_t(((vp.at(0, 0) * x + vp.at(0, 1) * y + vp.at(0, 3)) / w * 0.5f + 0.5f) * float(kSize));
        const auto py = size_t((0.5f - (vp.at(1, 0) * x + vp.at(1, 1) * y + vp.at(1, 3)) / w * 0.5f) * float(kSize));
        REQUIRE((px < kSize && py < kSize));
        const D3 n = normals[size_t(i)];
        const D3 want = evaluateIrradiance(sh, {c * n[0] + sn * n[2], n[1], c * n[2] - sn * n[0]});
        for (size_t k = 0; k < 3; ++k) {
            uint16_t h = 0;
            std::memcpy(&h, harmonics.data() + ((py * kSize + px) * 4 + k) * 2, 2);
            worst = std::max(worst, std::abs(fromHalf(h) - 0.5 * want[k]) / std::max(1.0, 0.5 * want[k]));
        }
    }
    MESSAGE("largest difference of shader to CPU " << worst);
    CHECK(worst < 1e-3);
    s.close();
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("r.IBL.DiffuseMode through the facade, an .hdr environment") {
    Fixture f = open(sample("DamagedHelmet"));
    const auto mode = [&](const char* value) {
        REQUIRE(f.r->settings().set("r.IBL.DiffuseMode", value, eng::CVarSource::Console));
        return render(f).rgba8;
    };
    const std::vector<uint8_t> cube = mode("IrradianceMap");
    const auto start = std::chrono::steady_clock::now();
    const std::vector<uint8_t> harmonics = mode("SH");
    MESSAGE("first frame with SH " << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() << " ms");
    CHECK((cube != harmonics));
    CHECK(maxDifference(cube, harmonics) <= 16);
    CHECK((mode("IrradianceMap") == cube));
    done(f);
}

} // TEST_SUITE
