// Diffuse environment light from spherical harmonics (plan F8 Task 9; engine/renderer/IblSh.h, r.IBL.DiffuseMode = SH), and
// the light of EXT_lights_image_based (engine/renderer/AssetLight.h, r.IBL.AssetLight).
//
//   renderer_ibl_sh_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12 [doctest options]
//                                                                 (ctest unit.renderer.ibl_sh.<backend>)
//
// The projection against closed forms, against the prefiltered irradiance cube, and the shader against evaluateIrradiance():
// quads whose normals point in every direction, a white material without any reflection, read back as linear light. The
// images and coefficients of the asset lights are made here, and what they must show is computed here from the rules of the
// plan (Task 9 Step 1, answer A), not with the functions of the engine. Its own process: it sets cvars at Console.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "DirectScene.h"
#include "RendererTestMain.h"
#include "renderer/Ibl.h"
#include "renderer/IblSh.h"
#include "renderer/builtin/Ibl.h"

#include <chrono>
#include <filesystem>
#include <functional>

using namespace facade_test;
using namespace eng::renderer;
namespace rhi = eng::rhi;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_ibl_sh_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12", "metal"}, g_desc);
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

// --- EXT_lights_image_based ---
// The rule of the plan for one texel, a constant colour here: linear(rgb) / a.
struct Rgbd {
    std::array<uint8_t, 4> bytes;
    double linear(size_t c) const {
        const double v = bytes[c] / 255.0;
        return (v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4)) / (bytes[3] / 255.0);
    }
};
// A colour of its own per face and quadrant (0 right down, 1 left down, 2 right up, 3 left up, in the image).
Rgbd mark(uint32_t face, uint32_t quadrant) {
    constexpr uint8_t kAlpha[4] = {255, 128, 64, 191};
    return {{uint8_t(40 + 40 * face), uint8_t(60 + 50 * quadrant), uint8_t(230 - 30 * face), kAlpha[(face + quadrant) % 4]}};
}
using Texel = std::function<Rgbd(uint32_t mip, uint32_t face, uint32_t quadrant)>;
// Adds a light with a cube of `mips` levels to the model and gives it to scene 0.
void addLight(eng::asset::ModelData& m, uint32_t size, uint32_t mips, const Texel& texel, const std::array<D3, 9>& coefficients,
              std::array<float, 4> rotation, float intensity) {
    eng::asset::ImageBasedLight light;
    light.intensity = intensity;
    light.rotation = rotation;
    light.specularSize = size;
    for (size_t i = 0; i < 9; ++i) {
        light.irradiance[i] = {coefficients[i][0], coefficients[i][1], coefficients[i][2]};
    }
    for (uint32_t mip = 0; mip < mips; ++mip) {
        std::array<int, 6> faces{};
        const uint32_t s = size >> mip;
        for (uint32_t face = 0; face < 6; ++face) {
            eng::asset::Image image;
            image.decoded = true;
            image.width = image.height = s;
            for (uint32_t y = 0; y < s; ++y) {
                for (uint32_t x = 0; x < s; ++x) {
                    const Rgbd t = texel(mip, face, (x < s / 2 ? 1u : 0u) + (y < s / 2 ? 2u : 0u));
                    image.rgba8.insert(image.rgba8.end(), t.bytes.begin(), t.bytes.end());
                }
            }
            faces[face] = int(m.images.size());
            m.images.push_back(std::move(image));
        }
        light.specular.push_back(faces);
    }
    m.scenes.at(0).imageBasedLight = int(m.imageBasedLights.size());
    m.imageBasedLights.push_back(std::move(light));
}
// v turned by the unit quaternion q.
D3 turned(const std::array<float, 4>& q, D3 v) {
    const auto cross3 = [](D3 a, D3 b) { return D3{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
    const D3 u{q[0], q[1], q[2]};
    D3 t = cross3(u, v);
    t = {2 * t[0], 2 * t[1], 2 * t[2]};
    const D3 w = cross3(u, t);
    return {v[0] + q[3] * t[0] + w[0], v[1] + q[3] * t[1] + w[1], v[2] + q[3] * t[2] + w[2]};
}
constexpr std::array<float, 4> kTurn{0.1f, 0.7f, -0.1f, 0.7f}; // a unit quaternion, about no axis of the cube
const EnvironmentDesc kAssetLight{.source = "builtin", .params = {}, .assetLight = 0};

std::unique_ptr<rhi::IDevice> makeDevice() {
    rhi::DeviceDesc dd;
    dd.backend = g_desc.backend;
    dd.warp = g_desc.warp;
    dd.gpuValidation = g_desc.gpuValidation;
    dd.d3d11FeatureLevelCap = g_desc.d3d11FeatureLevelCap;
    auto dev = rhi::createDevice(dd);
    REQUIRE(dev.has_value());
    return std::move(*dev);
}
// The linear colour of a pixel, one frame of a scene with an RGBA16_FLOAT target.
struct LinearImage {
    std::vector<std::byte> bytes;
    uint32_t size;
    std::array<double, 3> at(size_t x, size_t y) const {
        std::array<double, 3> out{};
        for (size_t k = 0; k < 3; ++k) {
            uint16_t h = 0;
            std::memcpy(&h, bytes.data() + ((y * size + x) * 4 + k) * 2, 2);
            out[k] = fromHalf(h);
        }
        return out;
    }
};
void linearOutput(DirectScene& s) {
    s.settings.forceHdr = true;
    s.frame.gammaEncode = false;
    s.frame.tonemap = uint32_t(TonemapOp::None);
}
LinearImage linearFrame(DirectScene& s) {
    const eng::Result<void> r = s.run(0);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    auto bytes = s.d.readbackSubresource(s.color, 0, 0);
    REQUIRE(bytes.has_value());
    return {std::move(*bytes), s.size};
}
double relative(double got, double want) {
    return std::abs(got - want) / std::max(0.02, std::abs(want));
}
// kGrid x kGrid unit squares in the plane z = 0 with a normal each, one material.
constexpr int kGrid = 16;
void normalGrid(eng::asset::ModelData& m, const std::vector<D3>& normals, const eng::asset::Material& material) {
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
    m.materials = {material};
    p.material = 0;
    m.meshes.resize(1);
    m.meshes[0].primitives = {p};
    for (eng::asset::Node& n : m.nodes) {
        n.hasMatrix = false; // Box stands on a rotated node
    }
}
eng::asset::Material whiteDiffuse() {
    eng::asset::Material white; // diffuse light alone
    white.metallicFactor = 0;
    white.specular.emplace();
    white.specular->factor = 0;
    return white;
}
std::array<size_t, 2> gridPixel(const DirectScene& s, int i) {
    const eng::scene::Mat4 vp = s.frame.proj * s.frame.view;
    const float x = float(i % kGrid) + 0.5f, y = float(i / kGrid) + 0.5f;
    const float w = vp.at(3, 0) * x + vp.at(3, 1) * y + vp.at(3, 3);
    const auto px = size_t(((vp.at(0, 0) * x + vp.at(0, 1) * y + vp.at(0, 3)) / w * 0.5f + 0.5f) * float(s.size));
    const auto py = size_t((0.5f - (vp.at(1, 0) * x + vp.at(1, 1) * y + vp.at(1, 3)) / w * 0.5f) * float(s.size));
    REQUIRE((px < s.size && py < s.size));
    return {px, py};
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
    const std::unique_ptr<rhi::IDevice> dev = makeDevice();
    rhi::IDevice& d = *dev;
    const std::vector<D3> normals = sphere(kGrid * kGrid);
    DirectScene::Setup setup;
    setup.edit = [&](eng::asset::ModelData& m) { normalGrid(m, normals, whiteDiffuse()); };
    DirectScene s(d, sample("Box"), kSize, rhi::Format::RGBA16_FLOAT, setup);
    linearOutput(s);
    s.frame.intensity = 0.5f;
    s.frame.rotationDeg = 30.0f;
    const auto frame = [&](bool sh) {
        s.frame.shDiffuse = sh;
        return linearFrame(s);
    };
    const LinearImage cube = frame(false), harmonics = frame(true);
    CHECK((cube.bytes != harmonics.bytes));
    CHECK((frame(false).bytes == cube.bytes));
    CHECK((frame(true).bytes == harmonics.bytes));

    const eng::scenes::ibl::Cube env = eng::scenes::ibl::environmentCube(32); // EnvironmentDesc "builtin"
    const ShIrradiance sh = projectIrradiance(env.size, env.levels[0]);
    const float c = std::cos(30.0f / 180 * kPi), sn = std::sin(30.0f / 180 * kPi);
    double worst = 0;
    for (int i = 0; i < kGrid * kGrid; ++i) {
        const auto [px, py] = gridPixel(s, i);
        const D3 n = normals[size_t(i)];
        const D3 want = evaluateIrradiance(sh, {c * n[0] + sn * n[2], n[1], c * n[2] - sn * n[0]});
        const std::array<double, 3> got = harmonics.at(px, py);
        for (size_t k = 0; k < 3; ++k) {
            worst = std::max(worst, std::abs(got[k] - 0.5 * want[k]) / std::max(1.0, 0.5 * want[k]));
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

TEST_CASE("asset light: the background shows the texel of the cube, decoded, mirrored, turned and scaled") {
    const std::unique_ptr<rhi::IDevice> dev = makeDevice();
    DirectScene::Setup setup;
    setup.edit = [](eng::asset::ModelData& m) {
        addLight(m, 32, 1, [](uint32_t, uint32_t face, uint32_t quadrant) { return mark(face, quadrant); }, {}, kTurn, 2.0f);
    };
    DirectScene s(*dev, sample("Box"), 17, rhi::Format::RGBA16_FLOAT, setup);
    REQUIRE(s.mr->setEnvironment(kAssetLight).has_value());
    linearOutput(s);
    s.frame.environmentBackground = true;
    s.frame.intensity = 0.25f;
    s.frame.rotationDeg = 30.0f; // r.IBL.Rotation: the rotation of the light takes its place
    double worst = 0;
    for (uint32_t face = 0; face < 6; ++face) {
        for (uint32_t quadrant = 0; quadrant < 4; ++quadrant) {
            CAPTURE(face);
            CAPTURE(quadrant);
            // The middle of the quadrant, column right, row down; the vertical mirror turns the row round.
            const float c = quadrant & 1 ? -0.5f : 0.5f, r = quadrant & 2 ? 0.5f : -0.5f;
            const D3 inCube[6] = {{1, -r, -c}, {-1, -r, c}, {c, 1, r}, {c, -1, -r}, {c, -r, 1}, {-c, -r, -1}};
            // cube = turned(kTurn, world) with z negated, so world = turned back(cube with z negated)
            const D3 cube = inCube[face];
            const D3 to = turned({-kTurn[0], -kTurn[1], -kTurn[2], kTurn[3]}, {cube[0], cube[1], -cube[2]});
            eng::Camera camera; // away from the box, which stands at the origin
            camera.position = {40 * to[0], 40 * to[1], 40 * to[2]};
            camera.target = {80 * to[0], 80 * to[1], 80 * to[2]};
            camera.up = std::abs(to[1]) > 0.8f ? std::array<float, 3>{1, 0, 0} : std::array<float, 3>{0, 1, 0};
            camera.yfov = 0.2f;
            s.camera(camera);
            const std::array<double, 3> got = linearFrame(s).at(8, 8);
            for (size_t k = 0; k < 3; ++k) {
                const double want = 2.0 * 0.25 * mark(face, quadrant).linear(k);
                CAPTURE(got[k]);
                CAPTURE(want);
                CHECK(relative(got[k], want) < 5e-3);
                worst = std::max(worst, relative(got[k], want));
            }
        }
    }
    MESSAGE("largest relative difference " << worst);
    s.close();
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("asset light: diffuse light is the sum of coefficient, basis constant and polynomial over pi, whatever the cube has") {
    const std::array<D3, 9> coefficients{{{3, 2, 1}, {0.5f, -0.25f, 0.1f}, {-0.3f, 0.4f, 0.2f}, {0.2f, 0.6f, -0.1f}, {0.3f, 0.1f, 0.05f},
                                          {-0.2f, 0.15f, 0.1f}, {0.1f, 0.3f, -0.05f}, {0.25f, -0.35f, 0.02f}, {-0.15f, 0.2f, 0.3f}}};
    const std::unique_ptr<rhi::IDevice> dev = makeDevice();
    const std::vector<D3> normals = sphere(kGrid * kGrid);
    DirectScene::Setup setup;
    setup.edit = [&](eng::asset::ModelData& m) {
        normalGrid(m, normals, whiteDiffuse());
        addLight(m, 4, 2, [](uint32_t, uint32_t, uint32_t) { return Rgbd{{255, 0, 255, 10}}; }, coefficients, kTurn, 1.5f);
    };
    DirectScene s(*dev, sample("Box"), kSize, rhi::Format::RGBA16_FLOAT, setup);
    REQUIRE(s.mr->setEnvironment(kAssetLight).has_value());
    linearOutput(s);
    s.frame.environmentBackground = false;
    s.frame.intensity = 0.5f;
    s.frame.shDiffuse = false; // r.IBL.DiffuseMode = IrradianceMap
    const LinearImage image = linearFrame(s);
    s.frame.shDiffuse = true;
    CHECK((linearFrame(s).bytes == image.bytes));
    double worst = 0;
    for (int i = 0; i < kGrid * kGrid; ++i) {
        const D3 n = turned(kTurn, normals[size_t(i)]);
        const double x = n[0], y = n[1], z = -n[2], pi = 3.14159265358979; // z as in the lookup of the cube
        const double basis[9] = {std::sqrt(1 / (4 * pi)),
                                 std::sqrt(3 / (4 * pi)) * y,
                                 std::sqrt(3 / (4 * pi)) * z,
                                 std::sqrt(3 / (4 * pi)) * x,
                                 std::sqrt(15 / (4 * pi)) * x * y,
                                 std::sqrt(15 / (4 * pi)) * y * z,
                                 std::sqrt(5 / (16 * pi)) * (3 * z * z - 1),
                                 std::sqrt(15 / (4 * pi)) * x * z,
                                 std::sqrt(15 / (16 * pi)) * (x * x - y * y)};
        const auto [px, py] = gridPixel(s, i);
        const std::array<double, 3> got = image.at(px, py);
        for (size_t k = 0; k < 3; ++k) {
            double want = 0;
            for (size_t j = 0; j < 9; ++j) {
                want += coefficients[j][k] * basis[j];
            }
            want = std::max(0.0, want) / pi * 1.5 * 0.5;
            worst = std::max(worst, std::abs(got[k] - want));
        }
    }
    MESSAGE("largest difference to the sum " << worst);
    CHECK(worst < 1e-3);
    s.close();
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("asset light: roughness 0 .. 1 covers the mips of the asset; sheen comes from mip 0") {
    const Rgbd kMip[3] = {{{200, 0, 0, 255}}, {{0, 200, 0, 255}}, {{0, 0, 200, 255}}};
    const std::unique_ptr<rhi::IDevice> dev = makeDevice();
    const auto lit = [&](const eng::asset::Material& material) {
        DirectScene::Setup setup;
        setup.edit = [&](eng::asset::ModelData& m) {
            normalGrid(m, std::vector<D3>(size_t(kGrid * kGrid), D3{0, 0, 1}), material);
            addLight(m, 16, 3, [&](uint32_t mip, uint32_t, uint32_t) { return kMip[mip]; }, {}, {0, 0, 0, 1}, 1.0f);
        };
        DirectScene s(*dev, sample("Box"), 64, rhi::Format::RGBA16_FLOAT, setup);
        REQUIRE(s.mr->setEnvironment(kAssetLight).has_value());
        linearOutput(s);
        s.frame.environmentBackground = false;
        const std::array<double, 3> c = linearFrame(s).at(32, 32);
        s.close();
        return c;
    };
    eng::asset::Material metal;
    metal.metallicFactor = 1;
    const auto share = [](const std::array<double, 3>& c, size_t k) { return c[k] / (c[0] + c[1] + c[2]); };
    for (const auto& [roughness, mip] : {std::pair{0.0f, size_t(0)}, {0.5f, size_t(1)}, {1.0f, size_t(2)}}) {
        CAPTURE(roughness);
        metal.roughnessFactor = roughness;
        const std::array<double, 3> c = lit(metal);
        CHECK(share(c, mip) > 0.99);
        CHECK(c[mip] > 0.2);
    }
    eng::asset::Material cloth;
    cloth.baseColorFactor = {0, 0, 0, 1};
    cloth.metallicFactor = 1;
    cloth.sheen.emplace();
    cloth.sheen->colorFactor = {1, 1, 1};
    cloth.sheen->roughnessFactor = 1;
    cloth.roughnessFactor = 0.5f;
    const std::array<double, 3> c = lit(cloth); // mips 1 and 2 have no red
    CHECK(c[0] > 0.01);
    CHECK(share(c, 0) > 0.99);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("asset light through the facade: chosen, turned off by r.IBL.AssetLight and by reference mode") {
    Fixture plain = open(sample("EnvironmentTest")); // the same file without the extension
    Fixture f = open(sample("EnvironmentTest", "glTF-IBL"));
    const auto set = [&](const char* name, const char* value) { REQUIRE(f.r->settings().set(name, value, eng::CVarSource::Console)); };
    const auto row = [&](const char* id) {
        for (const eng::FeatureStatus& s : f.r->capabilityTable(f.scene)) {
            if (s.feature == id) {
                return s;
            }
        }
        FAIL("no row " << id);
        return eng::FeatureStatus{};
    };
    set("r.Background", "Environment");
    const std::vector<uint8_t> asset = render(f).rgba8;
    CHECK(row("EXT_lights_image_based").state == eng::FeatureState::On);
    CHECK(row("IBL").detail == "EXT_lights_image_based: the cube of the asset");
    set("r.IBL.Environment", "builtin");
    CHECK((render(f).rgba8 == asset)); // the asset's light takes its place
    set("r.IBL.DiffuseMode", "SH");
    CHECK((render(f).rgba8 == asset));
    CHECK(f.r->frameStats().sceneRebuilds == 0);
    set("r.IBL.DiffuseMode", "IrradianceMap");
    set("r.IBL.AssetLight", "0");
    const std::vector<uint8_t> off = render(f).rgba8;
    CHECK((off != asset));
    CHECK(f.r->frameStats().sceneRebuilds == 0);
    CHECK(row("EXT_lights_image_based").detail == "r.IBL.AssetLight = 0");
    CHECK(row("IBL").detail == "builtin gradient, CPU prefilter");
    CHECK((render(plain).rgba8 == off));
    set("r.IBL.AssetLight", "1");
    CHECK((render(f).rgba8 == asset));

    set("r.IBL.Environment", "Cannon_Exterior");
    REQUIRE(eng::CVarRegistry::get().reset("r.IBL.AssetLight")); // a Console value would outrank reference mode
    set("r.ReferenceMode", "1");
    (void)render(f); // forces the cvars; the ones that rebuild the scene show from the next frame
    const std::vector<uint8_t> reference = render(f).rgba8;
    CHECK(row("EXT_lights_image_based").detail == "reference mode: Sample-Viewer ignores the extension");
    CHECK((render(plain).rgba8 == reference));
    set("r.ReferenceMode", "0");
    REQUIRE(eng::CVarRegistry::get().reset("r.Background")); // open() sets it at a lower source
    done(f);
    done(plain);
}

TEST_CASE("a scene without the extension: r.IBL.AssetLight makes nothing anew, an asset light needs no environment file") {
    const std::filesystem::path hdr = std::filesystem::temp_directory_path() / ("eng_f08t9_" + std::to_string(uint32_t(g_desc.backend)) + "_" +
                                                                                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".hdr");
    std::filesystem::copy_file(u8(ENG_TEST_ASSET_DIR) / "environments" / "Cannon_Exterior.hdr", hdr);
    const std::u8string name = hdr.generic_u8string();
    REQUIRE(eng::CVarRegistry::get().reset("r.IBL.AssetLight"));
    Fixture f = open(sample("Box"));
    const auto set = [&](const char* cvar, const char* value) { REQUIRE(f.r->settings().set(cvar, value, eng::CVarSource::Console)); };
    set("r.IBL.Resolution", "32");
    set("r.IBL.Environment", std::string(name.begin(), name.end()).c_str());
    const std::vector<uint8_t> before = render(f).rgba8;
    std::filesystem::remove(hdr); // whoever makes the environment again fails now
    set("r.IBL.AssetLight", "0");
    CHECK((render(f).rgba8 == before));
    set("r.IBL.AssetLight", "1");
    CHECK((render(f).rgba8 == before));
    set("r.IBL.Environment", "no_such_environment");
    Fixture light = open(sample("EnvironmentTest", "glTF-IBL"));
    (void)render(light);
    done(light);
    set("r.IBL.Environment", "Cannon_Exterior");
    set("r.IBL.Resolution", "256");
    done(f);
}

} // TEST_SUITE
