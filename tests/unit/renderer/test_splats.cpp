// KHR_gaussian_splatting through the facade (plan F6b Task 3; Review Focus 2, 3, 5). Offscreen 384 x 384, magenta
// r.Background=Color. Expected colours come from the README's formulas on the files built here (splats of one colour,
// SH degree 0), never from a render; the golden phase f06b compares whole images with the Python model.
//
//   renderer_splat_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12 [doctest options]  (ctest unit.renderer.splats.<backend>)
//
// Its own process: it sets cvars at Console in the process-wide registry and restores their defaults.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "RendererTestMain.h"
#include "asset/GltfLoader.h"
#include "core/Log.h"
#include "renderer/Passes.h"
#include "renderer/RenderSettings.h"
#include "scene/Scene.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

using namespace facade_test;

int main(int argc, char** argv) {
    // The T0 IBL is computed on the CPU and no splat depends on it: the small built-in environment.
    eng::renderer::renderCVars().environment->set(std::string("builtin"), eng::CVarSource::Code);
    return eng::test::rendererTestMain(argc, argv, "renderer_splat_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12", "metal"}, g_desc);
}

namespace {

using nlohmann::json;

struct Restore { // restores every cvar a case set to its registered default (Console)
    eng::Renderer& r;
    std::vector<std::string> names{};
    void set(const std::string& name, const std::string& value) {
        REQUIRE_MESSAGE(r.settings().set(name, value, eng::CVarSource::Console), name << "=" << value);
        names.push_back(name);
    }
    ~Restore() {
        for (const std::string& n : names) {
            eng::CVar* c = r.settings().find(n);
            (void)c->set(c->defaultValue(), eng::CVarSource::Console);
        }
    }
};

struct LogCapture { // counts the lines with `text`
    std::mutex m;
    std::vector<std::string> lines;
    LogCapture() {
        eng::log::setSink([this](eng::log::Level, std::string_view s) {
            std::lock_guard lock(m);
            lines.emplace_back(s);
        });
    }
    ~LogCapture() { eng::log::setSink({}); }
    size_t count(std::string_view text) {
        std::lock_guard lock(m);
        return static_cast<size_t>(std::count_if(lines.begin(), lines.end(), [&](const std::string& l) {
            return l.find(text) != std::string::npos;
        }));
    }
};

std::string base64(const std::vector<float>& v) {
    static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<uint8_t> b(v.size() * 4);
    std::memcpy(b.data(), v.data(), b.size());
    std::string out;
    for (size_t i = 0; i < b.size(); i += 3) {
        const uint32_t n = uint32_t(b[i]) << 16 | (i + 1 < b.size() ? uint32_t(b[i + 1]) << 8 : 0u) |
                           (i + 2 < b.size() ? uint32_t(b[i + 2]) : 0u);
        out += k[n >> 18];
        out += k[(n >> 12) & 63];
        out += i + 1 < b.size() ? k[(n >> 6) & 63] : '=';
        out += i + 2 < b.size() ? k[n & 63] : '=';
    }
    return out;
}

struct Splat {
    std::array<float, 3> position{0, 0, 0};
    std::array<float, 3> scale{0.2f, 0.2f, 0.2f};
    std::array<float, 3> color{1, 0, 0}; // SH degree 0: (c - 0.5) / 0.28209479
    float opacity = 0.9f;
    std::array<float, 4> rotation{0, 0, 0, 1};
};

// A glTF document with one accessor per float vector; meshes and nodes are added by the case.
struct Doc {
    json d = {{"asset", {{"version", "2.0"}}}, {"scene", 0}, {"scenes", {{{"nodes", json::array()}}}},
              {"nodes", json::array()}, {"meshes", json::array()}, {"accessors", json::array()},
              {"bufferViews", json::array()}, {"buffers", json::array()},
              {"extensionsUsed", {"KHR_gaussian_splatting"}}};
    int accessor(const std::vector<float>& v, const char* type, int width) {
        d["buffers"].push_back({{"byteLength", v.size() * 4}, {"uri", "data:application/octet-stream;base64," + base64(v)}});
        d["bufferViews"].push_back({{"buffer", d["buffers"].size() - 1}, {"byteLength", v.size() * 4}});
        json a = {{"bufferView", d["bufferViews"].size() - 1}, {"componentType", 5126}, {"count", v.size() / size_t(width)},
                  {"type", type}};
        json lo = json::array(), hi = json::array();
        for (int k = 0; k < width; ++k) {
            float mn = v[size_t(k)], mx = mn;
            for (size_t i = size_t(k); i < v.size(); i += size_t(width)) {
                mn = std::min(mn, v[i]);
                mx = std::max(mx, v[i]);
            }
            lo.push_back(mn);
            hi.push_back(mx);
        }
        a["min"] = lo;
        a["max"] = hi;
        d["accessors"].push_back(a);
        return int(d["accessors"].size()) - 1;
    }
    int cloud(const std::vector<Splat>& s, const char* space = "srgb_rec709_display") {
        std::vector<float> p, r, sc, o, sh;
        for (const Splat& x : s) {
            p.insert(p.end(), x.position.begin(), x.position.end());
            r.insert(r.end(), x.rotation.begin(), x.rotation.end());
            sc.insert(sc.end(), x.scale.begin(), x.scale.end());
            o.push_back(x.opacity);
            for (const float c : x.color) {
                sh.push_back((c - 0.5f) / 0.28209479f);
            }
        }
        const json prim = {{"mode", 0},
                           {"attributes",
                            {{"POSITION", accessor(p, "VEC3", 3)},
                             {"KHR_gaussian_splatting:ROTATION", accessor(r, "VEC4", 4)},
                             {"KHR_gaussian_splatting:SCALE", accessor(sc, "VEC3", 3)},
                             {"KHR_gaussian_splatting:OPACITY", accessor(o, "SCALAR", 1)},
                             {"KHR_gaussian_splatting:SH_DEGREE_0_COEF_0", accessor(sh, "VEC3", 3)}}},
                           {"extensions", {{"KHR_gaussian_splatting", {{"kernel", "ellipse"}, {"colorSpace", space}}}}}};
        d["meshes"].push_back({{"primitives", {prim}}});
        return int(d["meshes"].size()) - 1;
    }
    int node(json n) {
        d["nodes"].push_back(std::move(n));
        d["scenes"][0]["nodes"].push_back(d["nodes"].size() - 1);
        return int(d["nodes"].size()) - 1;
    }
    std::filesystem::path save(const std::string& name) const {
        const std::filesystem::path dir = std::filesystem::temp_directory_path() / "eng_test_splats";
        std::filesystem::create_directories(dir);
        // one file per backend process
        const std::filesystem::path p = dir / (name + "_" + std::to_string(int(g_desc.backend)) + "_" +
                                               std::to_string(g_desc.d3d11FeatureLevelCap) + ".gltf");
        std::ofstream(p, std::ios::binary) << d.dump();
        return p;
    }
};

std::filesystem::path f06b(const std::string& file) {
    return u8(ENG_TEST_ASSET_DIR) / "f06b" / file;
}

eng::Camera cameraAt(std::array<float, 3> position, std::array<float, 3> target = {0, 0, 0}) {
    eng::Camera c;
    c.position = position;
    c.target = target;
    c.yfov = 0.8f;
    c.znear = 0.1f;
    c.zfar = 100.0f;
    return c;
}

Fixture openAt(const std::filesystem::path& file, const eng::Camera& c = cameraAt({0, 0, 5})) {
    Fixture f = open(file);
    f.camera = c;
    f.r->setCamera(c);
    return f;
}

constexpr int kMid = int(kSize) / 2;

// alpha of an isotropic splat of scale s at distance d on the axis, `px` pixels from its centre (README + low-pass).
double alphaAt(double opacity, double s, double d, double px) {
    const double f = kSize / 2.0 / std::tan(0.4);
    const double var = (f / d * s) * (f / d * s) + 0.3;
    const double m2 = px * px / var;
    return m2 > 9.0 ? 0.0 : opacity * std::exp(-0.5 * m2);
}

void checkNear(const std::array<int, 3>& got, const std::array<double, 3>& want, int tol = 2) {
    for (int k = 0; k < 3; ++k) {
        CAPTURE(k);
        CAPTURE(got[k]);
        CAPTURE(want[k] * 255.0);
        CHECK(std::abs(got[k] - want[k] * 255.0) <= tol);
    }
}

int maxDifference(const eng::Image& a, const eng::Image& b) {
    REQUIRE(a.rgba8.size() == b.rgba8.size());
    int m = 0;
    for (size_t i = 0; i < a.rgba8.size(); ++i) {
        m = std::max(m, std::abs(int(a.rgba8[i]) - int(b.rgba8[i])));
    }
    return m;
}

// Plan F8 Task 11: a pane of glass in the plane z = 0 that only transmits: no volume, so no refraction. With an index of 1 it
// does not reflect, but then the roughness has no effect either (applyIorToRoughness).
void addGlass(Doc& d, float roughness = 0.0f) {
    for (const char* e : {"KHR_materials_transmission", "KHR_materials_ior"}) {
        d.d["extensionsUsed"].push_back(e);
    }
    d.d["materials"].push_back({{"pbrMetallicRoughness", {{"metallicFactor", 0}, {"roughnessFactor", roughness}}},
                                {"extensions", {{"KHR_materials_transmission", {{"transmissionFactor", 1}}},
                                                {"KHR_materials_ior", {{"ior", roughness > 0 ? 1.5 : 1.0}}}}}});
    const int quad = d.accessor({-3, -3, 0, 3, -3, 0, 3, 3, 0, -3, -3, 0, 3, 3, 0, -3, 3, 0}, "VEC3", 3);
    const int normal = d.accessor({0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1}, "VEC3", 3);
    d.d["meshes"].push_back({{"primitives", {{{"attributes", {{"POSITION", quad}, {"NORMAL", normal}}},
                                              {"material", d.d["materials"].size() - 1}}}}});
    d.node({{"mesh", d.d["meshes"].size() - 1}, {"name", "glass"}});
}
// An unlit rectangle from (x0, -3) to (x1, 3) at depth z; one for each document.
void addUnlit(Doc& d, float x0, float x1, float z, const std::array<float, 4>& color) {
    d.d["extensionsUsed"].push_back("KHR_materials_unlit");
    d.d["materials"].push_back({{"alphaMode", color[3] < 1 ? "BLEND" : "OPAQUE"},
                                {"pbrMetallicRoughness", {{"baseColorFactor", color}}},
                                {"extensions", {{"KHR_materials_unlit", json::object()}}}});
    const int quad = d.accessor({x0, -3, z, x1, -3, z, x1, 3, z, x0, -3, z, x1, 3, z, x0, 3, z}, "VEC3", 3);
    d.d["meshes"].push_back({{"primitives", {{{"attributes", {{"POSITION", quad}}}, {"material", d.d["materials"].size() - 1}}}}});
    d.node({{"mesh", d.d["meshes"].size() - 1}});
}
constexpr std::array<float, 3> kCloudColor{0.7f, 0.3f, 0.15f};
// A cloud with coverage 1 around its centre.
int denseCloud(Doc& d, const char* space = "srgb_rec709_display") {
    std::vector<Splat> s;
    for (int i = 0; i < 6; ++i) {
        s.push_back({{0, 0, 0.02f * float(i)}, {0.3f, 0.3f, 0.3f}, kCloudColor, 1.0f});
    }
    return d.cloud(s, space);
}
int distance(const std::array<int, 3>& a, const std::array<int, 3>& b) {
    return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
}
const std::array<int, 3> kCloudPixel{179, 77, 38}; // kCloudColor x 255

// The file through ModelRenderer alone, camera of openAt(), once into a UNORM and once into an sRGB target.
std::array<eng::rhi::Image, 2> unormAndSrgb(const std::filesystem::path& file) {
    namespace r = eng::rhi;
    r::DeviceDesc dd;
    dd.backend = g_desc.backend;
    dd.warp = g_desc.warp;
    dd.gpuValidation = g_desc.gpuValidation;
    dd.d3d11FeatureLevelCap = g_desc.d3d11FeatureLevelCap;
    auto dev = r::createDevice(dd);
    REQUIRE(dev.has_value());
    std::vector<eng::asset::Diagnostic> diags;
    auto model = eng::asset::loadGltf(file, eng::asset::LoadOptions{}, &diags);
    REQUIRE(model.has_value());
    auto inst = eng::scene::instantiate(*model, -1);
    REQUIRE(inst.has_value());
    std::array<eng::rhi::Image, 2> images;
    for (const int i : {0, 1}) {
        const r::Format format = i == 0 ? r::Format::RGBA8_UNORM : r::Format::RGBA8_SRGB;
        auto mr = eng::renderer::ModelRenderer::create(**dev, u8(ENG_TEST_SHADER_LIB_DIR), format, *model, *inst,
                                                       eng::renderer::EnvironmentDesc{}, diags);
        REQUIRE_MESSAGE(mr.has_value(), (mr ? std::string() : mr.error().message));
        (*mr)->resize(kSize, kSize);
        r::TextureDesc td;
        td.width = td.height = kSize;
        td.format = format;
        td.usage = r::TextureUsage::RenderTarget | r::TextureUsage::CopySrc;
        auto color = (*dev)->createTexture(td);
        REQUIRE(color.has_value());
        r::ICommandList& cmd = (*dev)->beginFrame();
        eng::renderer::FrameParams fp;
        fp.cameraPosition = {0, 0, 5};
        fp.view = eng::scene::lookAt(fp.cameraPosition, {0, 0, 0}, {0, 1, 0});
        fp.znear = 0.1f;
        fp.proj = eng::scene::perspectiveRhZo(0.8f, 1.0f, fp.znear, 100.0f);
        fp.gammaEncode = i == 0;
        REQUIRE((*mr)->update(0.0, true).has_value());
        eng::renderer::TransientPool pool(**dev);
        eng::renderer::FrameGraph graph(**dev, pool);
        r::ResourceState state = r::ResourceState::Undefined;
        auto rec = (*mr)->addPasses(graph, graph.import("color", *color, &state, r::ResourceState::CopySrc), fp);
        if (rec) {
            rec = graph.execute(cmd);
        }
        REQUIRE_MESSAGE(rec.has_value(), (rec ? std::string() : rec.error().message));
        REQUIRE((*dev)->submitAndWait().has_value());
        auto img = (*dev)->readback(*color);
        REQUIRE(img.has_value());
        images[size_t(i)] = std::move(*img);
        (*dev)->destroy(*color);
    }
    REQUIRE((*dev)->submitAndWait().has_value());
    CHECK((*dev)->validationErrorCount() == 0);
    return images;
}

} // namespace

TEST_SUITE("renderer.splats") {

TEST_CASE("one splat: the README's Gaussian over the background, scene info and frame stats") {
    Doc d;
    d.node({{"mesh", d.cloud({Splat{{0, 0, 0}, {0.2f, 0.2f, 0.2f}, {0.2f, 0.8f, 0.4f}, 0.9f}})}});
    Fixture f = openAt(d.save("one"));
    const eng::Image img = render(f);
    const auto want = [](double a) {
        return std::array<double, 3>{0.2 * a + (1 - a), 0.8 * a, 0.4 * a + (1 - a)}; // over magenta, display values
    };
    checkNear(pixel(img, kMid, kMid), want(alphaAt(0.9, 0.2, 5, std::hypot(0.5, 0.5))));
    checkNear(pixel(img, kMid + 20, kMid), want(alphaAt(0.9, 0.2, 5, std::hypot(20.5, 0.5))));
    checkNear(pixel(img, kMid, kMid - 30), want(alphaAt(0.9, 0.2, 5, std::hypot(0.5, 29.5))));
    CHECK(isBackground(pixel(img, kMid + 60, kMid))); // beyond 3 sigma (18.2 px each)
    const eng::SceneInfo info = f.r->sceneInfo(f.scene);
    CHECK(info.splatPrimitives == 1);
    CHECK(info.splatCount == 1);
    const eng::FrameStats st = f.r->frameStats();
    CHECK(st.splatsDrawn == 1);
    CHECK(st.splatCpuMs > 0.0);
    CHECK(st.drawCalls == 2); // the quads and the composite
    CHECK(maxDifference(img, render(f)) == 0);
    done(f);
}

TEST_CASE("Review Focus 2: near plane, a screen-filling splat, a camera inside the cloud, an edge-on disc") {
    {
        Doc d;
        d.node({{"mesh", d.cloud({Splat{{0, 0, 4.95f}, {0.2f, 0.2f, 0.2f}, {0, 1, 0}, 1.0f},
                                  Splat{{0, 0, 7}, {0.2f, 0.2f, 0.2f}, {0, 1, 0}, 1.0f}})}});
        Fixture f = openAt(d.save("near")); // 0.05 in front of the camera (znear 0.1), and behind it
        CHECK(count(render(f), isBackground) == size_t(kSize) * kSize);
        done(f);
    }
    {
        Doc d;
        d.node({{"mesh", d.cloud({Splat{{0, 0, 0}, {5, 5, 5}, {0.2f, 0.6f, 0.4f}, 1.0f}})}});
        Fixture f = openAt(d.save("filling"), cameraAt({0, 0, 1}));
        const eng::Image img = render(f);
        checkNear(pixel(img, kMid, kMid), {0.2, 0.6, 0.4});
        CHECK(count(img, isBackground) == 0);
        done(f);
    }
    {
        Fixture f = openAt(f06b("many_10k.glb"));
        const eng::SceneInfo info = f.r->sceneInfo(f.scene);
        const std::array<float, 3> mid{(info.extentMin[0] + info.extentMax[0]) / 2, (info.extentMin[1] + info.extentMax[1]) / 2,
                                       (info.extentMin[2] + info.extentMax[2]) / 2};
        f.r->setCamera(cameraAt(mid, {mid[0] + 1, mid[1], mid[2]}));
        const eng::Image img = render(f);
        CHECK(count(img, isBackground) < size_t(kSize) * kSize / 2);
        CHECK(maxDifference(img, render(f)) == 0);
        done(f);
    }
    {
        Doc d; // a flat disc in the xz plane, seen exactly edge-on: a line sqrt(0.3) px wide (1 sigma)
        d.node({{"mesh", d.cloud({Splat{{0, 0, 0}, {0.5f, 0, 0.5f}, {0, 1, 0}, 1.0f}})}});
        Fixture f = openAt(d.save("edge"));
        const eng::Image img = render(f);
        const double a = std::exp(-0.5 * 0.25 / 0.3); // the pixel centre is 0.5 px off the axis
        checkNear(pixel(img, kMid, kMid), {1 - a, a, 1 - a}, 3);
        CHECK(isBackground(pixel(img, kMid, kMid + 4)));
        done(f);
    }
}

TEST_CASE("Review Focus 3: interleaved clouds blend per splat, not per node") {
    // Four overlapping splats on the axis, alternating between two nodes; the same splats in one node.
    const Splat red0{{0, 0, -1.5f}, {0.3f, 0.3f, 0.3f}, {1, 0, 0}, 0.6f}, red1{{0, 0, 0.5f}, {0.3f, 0.3f, 0.3f}, {1, 0, 0}, 0.6f};
    const Splat green0{{0, 0, -0.5f}, {0.3f, 0.3f, 0.3f}, {0, 1, 0}, 0.6f}, green1{{0, 0, 1.5f}, {0.3f, 0.3f, 0.3f}, {0, 1, 0}, 0.6f};
    Doc two, one, swapped;
    two.node({{"mesh", two.cloud({red0, red1})}});
    two.node({{"mesh", two.cloud({green0, green1})}});
    swapped.node({{"mesh", swapped.cloud({green0, green1})}});
    swapped.node({{"mesh", swapped.cloud({red0, red1})}});
    one.node({{"mesh", one.cloud({red0, green0, red1, green1})}});
    Fixture a = openAt(two.save("two")), b = openAt(one.save("one_node")), c = openAt(swapped.save("swapped"));
    const eng::Image ia = render(a);
    CHECK(a.r->frameStats().drawCalls == 2); // one run
    CHECK(maxDifference(ia, render(b)) == 0);
    CHECK(maxDifference(ia, render(c)) == 0);
    std::array<double, 3> want{1, 0, 1};
    for (const Splat& s : {red0, green0, red1, green1}) {
        const double al = alphaAt(0.6, 0.3, 5.0 - s.position[2], std::hypot(0.5, 0.5));
        for (int k = 0; k < 3; ++k) {
            want[k] = s.color[k] * al + want[k] * (1 - al);
        }
    }
    checkNear(pixel(ia, kMid, kMid), want);
    done(a);
    done(b);
    done(c);
}

TEST_CASE("Review Focus 3: a glass pane between two clouds covers only the far one; both colour spaces in one scene") {
    {
        Doc d;
        d.d["materials"] = {{{"alphaMode", "BLEND"},
                             {"pbrMetallicRoughness", {{"baseColorFactor", {0, 0, 1, 0.5}}}},
                             {"extensions", {{"KHR_materials_unlit", json::object()}}}}};
        d.d["extensionsUsed"].push_back("KHR_materials_unlit");
        d.node({{"mesh", d.cloud({Splat{{0, 0, -1}, {0.5f, 0.5f, 0.5f}, {1, 0, 0}, 1.0f}})}});
        const int quad = d.accessor({-2, -2, 0, 2, -2, 0, 2, 2, 0, -2, -2, 0, 2, 2, 0, -2, 2, 0}, "VEC3", 3);
        d.d["meshes"].push_back({{"primitives", {{{"attributes", {{"POSITION", quad}}}, {"material", 0}}}}});
        d.node({{"mesh", d.d["meshes"].size() - 1}});
        d.node({{"mesh", d.cloud({Splat{{1, 0, 1}, {0.1f, 0.1f, 0.1f}, {0, 1, 0}, 1.0f}})}});
        Fixture f = openAt(d.save("glass"));
        Restore restore{*f.r};
        restore.set("r.Tonemap", "None"); // the pane's pure blue as authored
        const eng::Image img = render(f);
        CHECK(f.r->frameStats().drawCalls == 5); // two runs of quads + composite, one pane
        const double a = alphaAt(1.0, 0.5, 6, std::hypot(0.5, 0.5));
        checkNear(pixel(img, kMid, kMid), {0.5 * (a + 1 - a), 0, 0.5 + 0.5 * (1 - a)}); // the pane covers the far cloud
        const double px = 384 / 2.0 / std::tan(0.4) / 4.0; // the near cloud's centre: 1 unit right at distance 4
        checkNear(pixel(img, kMid + int(px), kMid), {0, 1, 0}, 6); // and not the near one
        done(f);
    }
    {
        Doc d;
        d.node({{"mesh", d.cloud({Splat{{-1, 0, 0}, {0.3f, 0.3f, 0.3f}, {0.5f, 0.25f, 0.1f}, 1.0f}})}});
        d.node({{"mesh", d.cloud({Splat{{1, 0, 0.5f}, {0.3f, 0.3f, 0.3f}, {0.5f, 0.25f, 0.1f}, 1.0f}},
                                 "lin_rec709_display")}});
        Fixture f = openAt(d.save("spaces"));
        const eng::Image img = render(f);
        CHECK(f.r->frameStats().drawCalls == 4); // one run per colour space
        const double p0 = 384 / 2.0 / std::tan(0.4) / 5.0, p1 = 384 / 2.0 / std::tan(0.4) / 4.5;
        checkNear(pixel(img, kMid - int(std::lround(p0)), kMid), {0.5, 0.25, 0.1}, 3);
        checkNear(pixel(img, kMid + int(std::lround(p1)), kMid),
                  {std::pow(0.5, 1 / 2.2), std::pow(0.25, 1 / 2.2), std::pow(0.1, 1 / 2.2)}, 3);
        done(f);
    }
}

TEST_CASE("Review Focus 5: zero scale draws nothing; mirrored and sheared nodes warn once and stay defined") {
    const std::vector<Splat> cloud{{{0.4f, 0.1f, 0}, {0.3f, 0.1f, 0.1f}, {1, 0, 0}, 0.9f, {0, 0, 0.38268343f, 0.92387953f}},
                                   {{-0.5f, -0.3f, 0.3f}, {0.1f, 0.2f, 0.1f}, {0, 1, 0}, 0.9f}};
    {
        Doc d;
        d.node({{"mesh", d.cloud(cloud)}, {"scale", {1, 0, 1}}});
        Fixture f = openAt(d.save("zero"));
        CHECK(count(render(f), isBackground) == size_t(kSize) * kSize);
        done(f);
    }
    Doc plain, mirrored, sheared;
    plain.node({{"mesh", plain.cloud(cloud)}});
    mirrored.node({{"mesh", mirrored.cloud(cloud)}, {"scale", {-1, 1, 1}}});
    sheared.node({{"mesh", sheared.cloud(cloud)}, {"matrix", {1, 0, 0, 0, 0.5, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}}});
    constexpr const char* kWarning =
        "not a rotation with positive scale: splat rendering undefined by KHR_gaussian_splatting";
    LogCapture log;
    Fixture a = openAt(plain.save("plain"));
    const eng::Image ia = render(a);
    CHECK(log.count(kWarning) == 0);
    Fixture b = openAt(mirrored.save("mirrored"));
    const eng::Image ib = render(b);
    (void)render(b);
    CHECK(log.count(kWarning) == 1);
    int worst = 0;
    for (int y = 0; y < int(kSize); ++y) {
        for (int x = 0; x < int(kSize); ++x) {
            const auto p = pixel(ia, x, y), q = pixel(ib, int(kSize) - 1 - x, y);
            for (int k = 0; k < 3; ++k) {
                worst = std::max(worst, std::abs(p[k] - q[k]));
            }
        }
    }
    CHECK(worst <= 1);
    Fixture c = openAt(sheared.save("sheared"));
    CHECK(count(render(c), isBackground) < size_t(kSize) * kSize);
    CHECK(log.count(kWarning) == 2);
    done(a);
    done(b);
    done(c);
}

TEST_CASE("Review Focus 5: an animated or hidden node is sorted again while the camera stands still") {
    Doc d;
    // Two splats on the axis; the node turns by 180 degrees about y over a second (STEP), so they swap.
    const int mesh = d.cloud({Splat{{0, 0, 1}, {0.3f, 0.3f, 0.3f}, {1, 0, 0}, 0.9f}, Splat{{0, 0, -1}, {0.3f, 0.3f, 0.3f}, {0, 1, 0}, 0.9f}});
    d.node({{"mesh", mesh}});
    const int times = d.accessor({0, 1, 2}, "SCALAR", 1);
    const int turns = d.accessor({0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1}, "VEC4", 4);
    d.d["animations"] = {{{"samplers", {{{"input", times}, {"output", turns}, {"interpolation", "STEP"}}}},
                          {"channels", {{{"sampler", 0}, {"target", {{"node", 0}, {"path", "rotation"}}}}}}}};
    Fixture f = openAt(d.save("turn"));
    f.r->setTime(0.0);
    const eng::Image first = render(f);
    CHECK(pixel(first, kMid, kMid)[0] > 200); // red in front
    f.r->setTime(1.5);
    CHECK(pixel(render(f), kMid, kMid)[1] > 200); // green in front
    f.r->setTime(0.0);
    CHECK(maxDifference(first, render(f)) == 0);
    done(f);

    Fixture h = openAt(f06b("node_anim.gltf")); // "blinking" is hidden for part of the time
    uint32_t least = ~0u, most = 0;
    for (int i = 0; i < 16; ++i) {
        h.r->setTime(i * 0.125);
        (void)render(h);
        least = std::min(least, h.r->frameStats().splatsDrawn);
        most = std::max(most, h.r->frameStats().splatsDrawn);
    }
    CHECK(least == 3);
    CHECK(most == 4);
    done(h);
}

TEST_CASE("fitCamera of the 12 Khronos files equals the Python model's camera") {
    const json want = readJson(u8(ENG_TEST_DATA_DIR) / "f06b_model_values.json").at("cameras");
    REQUIRE(want.size() == 12);
    for (const auto& [name, c] : want.items()) {
        CAPTURE(name);
        Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "gltf-splat-tests" / (name + ".glb"));
        const double zfar = c.at("zfar").get<double>();
        for (int k = 0; k < 3; ++k) {
            CHECK(std::abs(f.camera.position[k] - c.at("position").at(k).get<double>()) <= 1e-5 * zfar);
            CHECK(std::abs(f.camera.target[k] - c.at("target").at(k).get<double>()) <= 1e-5 * zfar);
        }
        CHECK(f.camera.znear == doctest::Approx(c.at("znear").get<double>()).epsilon(1e-4));
        CHECK(f.camera.zfar == doctest::Approx(zfar).epsilon(1e-4));
        CHECK(f.camera.yfov == doctest::Approx(c.at("yfov").get<double>()).epsilon(1e-6));
        (void)render(f); // validation 0 for every Khronos file
        done(f);
    }
}

TEST_CASE("plan F8 Task 11: a cloud behind glass shows with its display colour, and not with r.Transmission.Splats = 0") {
    for (const char* space : {"srgb_rec709_display", "lin_rec709_display"}) {
        CAPTURE(space);
        const bool linear = space[0] == 'l';
        Doc d;
        d.node({{"mesh", denseCloud(d, space)}, {"translation", {0, 0, -1}}});
        addGlass(d);
        Fixture f = openAt(d.save(std::string("through_glass_") + space));
        Restore restore{*f.r};
        std::array<int, 3> want = kCloudPixel;
        if (linear) {
            for (size_t k = 0; k < 3; ++k) {
                want[k] = int(std::lround(255 * std::pow(double(kCloudColor[k]), 1 / 2.2)));
            }
        }
        for (const char* force : {"0", "1"}) { // the direct and the HDR path
            restore.set("r.HDR.Force", force);
            for (const auto& [tonemap, exposure] : {std::pair{"None", "1"}, {"PbrNeutral", "0.5"}, {"Aces", "2"}}) {
                if (linear && tonemap != std::string("None")) { // composite.hlsl: a display colour of its own
                    continue;
                }
                CAPTURE(force);
                CAPTURE(tonemap);
                restore.set("r.Tonemap", tonemap);
                restore.set("r.Exposure", exposure);
                restore.set("r.Transmission.Splats", "1");
                const eng::Image on = render(f);
                const uint32_t draws = f.r->frameStats().drawCalls;
                CAPTURE(pixel(on, kMid, kMid)[0]);
                CAPTURE(pixel(on, kMid, kMid)[1]);
                CAPTURE(pixel(on, kMid, kMid)[2]);
                CHECK(distance(pixel(on, kMid, kMid), want) <= 6);
                restore.set("r.Transmission.Splats", "0");
                const eng::Image off = render(f);
                CHECK(distance(pixel(off, kMid, kMid), pixel(off, 8, 8)) <= 4); // the background alone
                CHECK(draws == f.r->frameStats().drawCalls + 2);                // the run once: its splats, their composite
                CHECK(distance(pixel(on, 8, 8), pixel(off, 8, 8)) <= 1);
            }
        }
        done(f);
    }
}

TEST_CASE("plan F8 Task 11: opaque geometry before the cloud hides it; blend draws and runs keep their order in the copy") {
    {
        Doc d;
        d.node({{"mesh", denseCloud(d)}, {"translation", {0, 0, -1}}});
        addGlass(d);
        addUnlit(d, -3, 0, -0.5f, {0, 1, 0, 1}); // between the cloud and the glass, the left half
        Fixture f = openAt(d.save("behind_wall"));
        Restore restore{*f.r};
        restore.set("r.Tonemap", "None");
        const eng::Image img = render(f);
        CHECK(distance(pixel(img, kMid - 6, kMid), {0, 255, 0}) <= 3);
        CHECK(distance(pixel(img, kMid + 6, kMid), kCloudPixel) <= 6);
        done(f);
    }
    // Far cloud, a BLEND pane, a near cloud, then the glass: through the glass the same as without it. Linear cloud colours,
    // no operator: the copy blends linear colours, the direct path display colours, so the HDR path is the one to compare.
    eng::Image images[2];
    for (const int i : {0, 1}) {
        Doc d;
        d.node({{"mesh", denseCloud(d)}, {"translation", {0, 0, -2}}});
        d.node({{"mesh", denseCloud(d)}, {"translation", {0.9f, 0, -1}}});
        addUnlit(d, -3, 3, -1.5f, {0, 0, 1, 0.5f});
        if (i == 1) {
            addGlass(d);
        }
        Fixture f = openAt(d.save("order_" + std::to_string(i)));
        Restore restore{*f.r};
        restore.set("r.Tonemap", "None");
        restore.set("r.HDR.Force", "1");
        images[i] = render(f);
        done(f);
    }
    const int nearX = kMid + int(kSize / 2.0 / std::tan(0.4) * 0.9 / 6);
    for (const int x : {kMid, nearX, 40}) {
        CAPTURE(x);
        for (int k = 0; k < 3; ++k) {
            CAPTURE(k);
            CAPTURE(pixel(images[0], x, kMid)[size_t(k)]);
            CAPTURE(pixel(images[1], x, kMid)[size_t(k)]);
        }
        CHECK(distance(pixel(images[0], x, kMid), pixel(images[1], x, kMid)) <= 6);
    }
    CHECK(distance(pixel(images[1], nearX, kMid), kCloudPixel) <= 6);  // not under the BLEND pane
    CHECK(distance(pixel(images[1], kMid, kMid), kCloudPixel) >= 40); // under it
}

TEST_CASE("plan F8 Task 11: a cloud before the glass is drawn once into the copy and keeps its colour") {
    Doc d;
    addGlass(d);
    d.node({{"mesh", denseCloud(d)}, {"translation", {0, 0, 1}}});
    Fixture f = openAt(d.save("before_glass"));
    Restore restore{*f.r};
    restore.set("r.Tonemap", "None");
    const eng::Image on = render(f);
    const uint32_t draws = f.r->frameStats().drawCalls;
    CHECK(distance(pixel(on, kMid, kMid), kCloudPixel) <= 2);
    restore.set("r.Transmission.Splats", "0");
    const eng::Image off = render(f);
    CHECK(distance(pixel(off, kMid, kMid), kCloudPixel) <= 2);
    CHECK(draws == f.r->frameStats().drawCalls + 2);
    done(f);
}

TEST_CASE("plan F8 Task 11: a rough pane blurs the cloud behind it") {
    // Outside the cloud: beyond 3 sigma, so nothing of it shows through smooth glass.
    const int outside = kMid + int(std::ceil(kSize / 2.0 / std::tan(0.4) * 0.95 / 6)) + 4;
    for (const float roughness : {0.0f, 0.8f}) {
        CAPTURE(roughness);
        Doc d;
        d.node({{"mesh", denseCloud(d)}, {"translation", {0, 0, -1}}});
        addGlass(d, roughness);
        Fixture f = openAt(d.save("rough_" + std::to_string(int(roughness * 10))));
        Restore restore{*f.r};
        restore.set("r.Tonemap", "None");
        const eng::Image on = render(f);
        restore.set("r.Transmission.Splats", "0");
        const eng::Image off = render(f);
        const int change = pixel(off, outside, kMid)[2] - pixel(on, outside, kMid)[2]; // the cloud has little blue
        CAPTURE(change);
        CHECK((roughness > 0 ? change >= 4 : std::abs(change) <= 1));
        if (roughness == 0) {
            CHECK(pixel(off, kMid, kMid)[2] - pixel(on, kMid, kMid)[2] > 60);
        }
        done(f);
    }
}

TEST_CASE("plan F8 Task 11: r.Transmission.Splats changes nothing without glass; the CPU and the GPU path agree") {
    {
        Fixture f = openAt(f06b("cloud_glass_cloud.gltf")); // its pane is BLEND
        Restore restore{*f.r};
        const eng::Image on = render(f);
        const eng::FrameStats a = f.r->frameStats();
        restore.set("r.Transmission.Splats", "0");
        CHECK(maxDifference(on, render(f)) == 0);
        const eng::FrameStats b = f.r->frameStats();
        CHECK(a.transmissionMs == 0.0);
        CHECK(a.drawCalls == b.drawCalls);
        CHECK(a.graphPasses == b.graphPasses);
        CHECK(a.graphBarriers == b.graphBarriers);
        CHECK(a.graphTransients == b.graphTransients);
        done(f);
    }
    Doc d;
    std::vector<Splat> s;
    for (int i = 0; i < 400; ++i) {
        const float t = float(i) * 0.61803f, u = float(i) / 400;
        s.push_back({{1.4f * std::cos(6.2832f * t) * std::sqrt(u), 1.4f * std::sin(6.2832f * t) * std::sqrt(u), -1.0f - u},
                     {0.12f, 0.03f, 0.05f},
                     {0.2f + 0.6f * u, 0.8f - 0.6f * u, 0.3f},
                     0.6f});
    }
    d.node({{"mesh", d.cloud(s)}});
    addGlass(d);
    Fixture f = openAt(d.save("paths"));
    Restore restore{*f.r};
    const eng::Image gpu = render(f);
    restore.set("r.Splat.ForceCpu", "1");
    const eng::Image cpu = render(f);
    CHECK(maxDifference(gpu, cpu) <= 2);
    CHECK(maxDifference(cpu, render(f)) == 0); // the views of the frame before are kept
    restore.set("r.Transmission.Quality", "1"); // a copy of another size: they are not
    const eng::Image cpuSmall = render(f);
    restore.set("r.Splat.ForceCpu", "0");
    CHECK(maxDifference(render(f), cpuSmall) <= 2);
    done(f);
}

TEST_CASE("an sRGB target gives the UNORM result where the coverage is 1 (engine internals)") {
    Doc d;
    std::vector<Splat> stack; // eight opaque splats: coverage 1 around the centre
    for (int i = 0; i < 8; ++i) {
        stack.push_back({{0, 0, i * 0.1f}, {0.6f, 0.6f, 0.6f}, {0.2f + 0.05f * float(i), 0.7f, 0.4f}, 1.0f});
    }
    d.node({{"mesh", d.cloud(stack)}});
    const std::array<eng::rhi::Image, 2> images = unormAndSrgb(d.save("srgb"));
    for (const auto& [x, y] : {std::pair{kMid, kMid}, {kMid - 8, kMid + 5}, {kMid + 12, kMid - 3}, {kMid, kMid + 15}}) {
        const size_t at = (size_t(y) * kSize + size_t(x)) * 4;
        CAPTURE(x);
        CAPTURE(y);
        for (size_t k = 0; k < 3; ++k) {
            CHECK(images[0].rgba8[at + k] > 20);
            CHECK(std::abs(int(images[0].rgba8[at + k]) - int(images[1].rgba8[at + k])) <= 2);
        }
    }
}

TEST_CASE("plan F8 Task 11: a cloud behind glass keeps its display colour on an sRGB target too (engine internals)") {
    // Dark red: there the curves of the two targets, gamma 2.2 and sRGB, are furthest apart. All three values fall next to a
    // step of the copy, which holds linear colour in 8 bits.
    constexpr std::array<float, 3> kColor{0.15f, 0.7f, 0.4f};
    Doc d;
    std::vector<Splat> stack;
    for (int i = 0; i < 6; ++i) {
        stack.push_back({{0, 0, 0.02f * float(i)}, {0.3f, 0.3f, 0.3f}, kColor, 1.0f});
    }
    d.node({{"mesh", d.cloud(stack)}, {"translation", {0, 0, -1}}});
    addGlass(d);
    const std::array<eng::rhi::Image, 2> images = unormAndSrgb(d.save("srgb_glass"));
    for (const eng::rhi::Image& image : images) {
        const size_t at = (size_t(kMid) * kSize + size_t(kMid)) * 4;
        CAPTURE(&image - images.data());
        for (size_t k = 0; k < 3; ++k) {
            CAPTURE(k);
            CHECK(std::abs(double(image.rgba8[at + k]) - 255.0 * double(kColor[k])) <= 2.0);
        }
    }
}

TEST_CASE("a mesh-only scene records no splat work") {
    Fixture f = open(sample("Box"));
    (void)render(f);
    const eng::FrameStats st = f.r->frameStats();
    CHECK(st.drawCalls == 1); // as F6
    CHECK(st.splatsDrawn == 0);
    CHECK(st.splatCpuMs == 0.0);
    CHECK(f.r->sceneInfo(f.scene).splatPrimitives == 0);
    done(f);
}

TEST_CASE("r.Splat.Enable = 0 equals the point cloud of the same file without the extension") {
    json stripped = readJson(f06b("sh1.gltf"));
    stripped.erase("extensionsUsed");
    for (json& prim : stripped["meshes"][0]["primitives"]) {
        prim.erase("extensions");
        json kept = json::object();
        for (const auto& [name, accessor] : prim["attributes"].items()) {
            if (name.rfind("KHR_gaussian_splatting:", 0) != 0) {
                kept[name] = accessor;
            }
        }
        prim["attributes"] = kept;
    }
    Doc d;
    d.d = stripped;
    Fixture points = open(d.save("points"));
    Fixture f = open(f06b("sh1.gltf"));
    const eng::Image splats = render(f);
    CHECK(f.r->frameStats().splatsDrawn == 25);
    Restore restore{*f.r};
    restore.set("r.Splat.Enable", "0");
    const eng::Image off = render(f);
    CHECK(f.r->frameStats().splatsDrawn == 0);
    CHECK(f.r->frameStats().sceneRebuilds == 1);
    CHECK(maxDifference(off, render(points)) == 0);
    CHECK(maxDifference(off, splats) > 0);
    CHECK(f.r->sceneInfo(f.scene).splatPrimitives == 1);
    restore.set("r.Splat.Enable", "1");
    CHECK(maxDifference(splats, render(f)) == 0);
    done(points);
    done(f);
}

TEST_CASE("the budget: r.Splat.MaxSplats, and r.Splat.T0MaxSplats on T0") {
    Fixture f = openAt(f06b("many_10k.glb"));
    const bool t0 = f.r->caps().tier == 0;
    (void)render(f);
    CHECK(f.r->frameStats().splatsDrawn == 10000);
    Restore restore{*f.r};
    restore.set("r.Splat.T0MaxSplats", "2000");
    (void)render(f);
    CHECK(f.r->frameStats().splatsDrawn == (t0 ? 2000 : 10000));
    restore.set("r.Splat.MaxSplats", "1000");
    (void)render(f);
    CHECK(f.r->frameStats().splatsDrawn == 1000);
    bool found = false;
    for (const eng::FeatureStatus& s : f.r->sceneInfo(f.scene).features) {
        if (s.feature == "KHR_gaussian_splatting") {
            found = true;
            CHECK(s.state == eng::FeatureState::Fallback);
            CHECK(s.detail.find("1000 of 10000 splats") != std::string::npos);
        }
    }
    CHECK(found);
    CHECK(f.r->frameStats().sceneRebuilds == 0);
    done(f);
}

TEST_CASE("r.Splat.ForceCpu: the CPU and the GPU path draw the same picture") {
    for (const char* file : {"sh3.gltf", "many_10k.glb", "cloud_glass_cloud.gltf", "srgb_and_lin.gltf", "instanced.gltf"}) {
        CAPTURE(file);
        Fixture f = openAt(f06b(file));
        const eng::Image gpu = render(f);
        Restore restore{*f.r};
        restore.set("r.Splat.ForceCpu", "1");
        const eng::Image cpu = render(f);
        CHECK(maxDifference(gpu, cpu) <= 2);
        restore.set("r.Splat.ForceCpu", "0");
        CHECK(maxDifference(gpu, render(f)) == 0);
        done(f);
    }
}

TEST_CASE("Review Focus 4: 2 nodes x 65,536 instances of 3 splats with a budget of 1000") {
    Doc d;
    d.d["extensionsUsed"].push_back("EXT_mesh_gpu_instancing");
    std::vector<float> at;
    for (int i = 0; i < 65536; ++i) {
        at.insert(at.end(), {float(i % 256) / 64.0f - 2.0f, float(i / 256) / 64.0f - 2.0f, 0.0f});
    }
    const int translation = d.accessor(at, "VEC3", 3);
    const int mesh = d.cloud({Splat{{0, 0, 0}, {0.01f, 0.01f, 0.01f}}, Splat{{0.01f, 0, 0}, {0.01f, 0.01f, 0.01f}, {0, 1, 0}},
                              Splat{{0, 0.01f, 0}, {0.01f, 0.01f, 0.01f}, {0, 0, 1}}});
    for (const float z : {0.0f, 0.5f}) {
        d.node({{"mesh", mesh}, {"translation", {0, 0, z}},
                {"extensions", {{"EXT_mesh_gpu_instancing", {{"attributes", {{"TRANSLATION", translation}}}}}}}});
    }
    Fixture f = open(d.save("many_instances"));
    f.r->setCamera(cameraAt({0, 0, 5}));
    CHECK(f.r->sceneInfo(f.scene).splatCount == 393216);
    Restore restore{*f.r};
    restore.set("r.Splat.MaxSplats", "1000");
    (void)render(f);
    CHECK(f.r->frameStats().splatsDrawn == 1000);
    CHECK(f.r->frameStats().drawCalls == 2);
    done(f);
}

TEST_CASE("Review Focus 4: budget and SH degree change every frame for 30 frames without a scene rebuild") {
    for (const char* file : {"many_10k.glb", "sh3.gltf"}) { // many_10k has degree 0 only, sh3 degree 3
        CAPTURE(file);
        Fixture f = openAt(f06b(file));
        const eng::Image first = render(f);
        const int count = int(f.r->sceneInfo(f.scene).splatCount);
        Restore restore{*f.r};
        for (int i = 0; i < 30; ++i) {
            CAPTURE(i);
            const int budget = 1 + (i * 7919) % (count + count / 5);
            restore.set("r.Splat.MaxSplats", std::to_string(budget));
            restore.set("r.Splat.SHDegree", std::to_string(i % 4));
            (void)render(f);
            CHECK(f.r->frameStats().splatsDrawn == uint32_t(std::min(budget, count)));
            CHECK(f.r->frameStats().sceneRebuilds == 0);
        }
        restore.set("r.Splat.MaxSplats", "4194304");
        restore.set("r.Splat.SHDegree", "3");
        CHECK(maxDifference(first, render(f)) == 0);
        if (count == 25) {
            restore.set("r.Splat.SHDegree", "0");
            CHECK(maxDifference(first, render(f)) > 50);
        }
        done(f);
    }
}

TEST_CASE("reference mode forces the splat budget and SH degree 3") { // applied by Renderer::create, CVarSource::Code
    eng::CVarRegistry& r = eng::CVarRegistry::get();
    for (const char* name : {"r.Splat.MaxSplats", "r.Splat.SHDegree", "r.Transmission.Splats", "r.ReferenceMode"}) {
        REQUIRE(r.reset(name)); // the cases above set them from the console
    }
    REQUIRE(r.set("r.Splat.MaxSplats", "1000", eng::CVarSource::ProjectIni));
    REQUIRE(r.set("r.Splat.SHDegree", "0", eng::CVarSource::ProjectIni));
    REQUIRE(r.set("r.ReferenceMode", "1", eng::CVarSource::ProjectIni));
    {
        Fixture f = openAt(f06b("many_10k.glb"));
        CHECK(r.find("r.Splat.MaxSplats")->getInt() == 4194304);
        CHECK(r.find("r.Splat.SHDegree")->getInt() == 3);
        CHECK_FALSE(r.find("r.Transmission.Splats")->getBool()); // plan F8 Task 11
        (void)render(f);
        CHECK(f.r->frameStats().splatsDrawn == 10000);
        done(f);
    }
    std::vector<std::string> forced;
    r.forEach([&](const eng::CVar& c) {
        if (c.source() == eng::CVarSource::Code) {
            forced.emplace_back(c.name());
        }
    });
    for (const std::string& name : forced) {
        REQUIRE(r.reset(name));
    }
    REQUIRE(r.reset("r.ReferenceMode"));
}

} // TEST_SUITE
