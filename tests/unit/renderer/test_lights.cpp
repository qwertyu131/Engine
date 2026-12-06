// Punctual lights and shadows through the facade (plan F3 Task 7). Same binary / backend configurations as
// test_facade.cpp (renderer_unit_tests --backend=vulkan|d3d11|d3d11-fl10_0).
//
// Scenes: tests/assets/f03/lights/{directional,spot,point}.gltf (scripts/make_f03_assets.py): a wall (z = 0, facing
// the fit camera) and a box in front of it; one light from -x / +z puts the box's shadow on the wall around
// (0.75, 0, 0) while the mirror point (-0.75, 0, 0) is lit. Probes are projected with the tests' own camera model.
// Shadowed = R+G+B at the shadow point <= 0.6 x R+G+B at the lit point (plan: >= 40 % darker); "no shadow" = the two
// points within 15 % of each other. r.IBL.Intensity 0.3 so the environment does not hide the shadow.
//
// Cvars changed here are set at CVarSource::Scalability (the sg.* table's own source) and restored, so the
// process-wide registry stays usable by the other cases (a Code / CommandLine value would outrank sg.* afterwards).
#include "FacadeTestUtil.h"

using namespace facade_test;

namespace {

std::filesystem::path lightsScene(const char* kind) {
    return u8(ENG_TEST_ASSET_DIR) / "f03" / "lights" / (std::string(kind) + ".gltf");
}

// Sets `name` at Scalability (or at its current source when that is higher, e.g. the T0 PlatformIni default of
// r.Lighting.MaxLights, plan F4 Task 1) for the lifetime of the object, then restores the previous value there.
struct ScopedCVar {
    eng::Settings& s;
    std::string name, previous;
    eng::CVarSource source = eng::CVarSource::Scalability;
    ScopedCVar(eng::Settings& settings, std::string n, const std::string& value) : s(settings), name(std::move(n)) {
        eng::CVar* c = s.find(name);
        REQUIRE_MESSAGE(c != nullptr, name);
        source = std::max(eng::CVarSource::Scalability, c->source());
        const eng::CVarValue& v = c->value();
        if (const bool* b = std::get_if<bool>(&v)) {
            previous = *b ? "1" : "0";
        } else if (const int32_t* i = std::get_if<int32_t>(&v)) {
            previous = std::to_string(*i);
        } else if (const float* f = std::get_if<float>(&v)) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.9g", *f);
            previous = buf;
        } else {
            previous = std::get<std::string>(v);
        }
        REQUIRE_MESSAGE(s.set(name, value, source), name << "=" << value);
    }
    ~ScopedCVar() { (void)s.set(name, previous, source); }
};

struct Probes {
    std::array<int, 3> shadow, lit;
    double ratio() const {
        const double l = lit[0] + lit[1] + lit[2];
        return l > 0.0 ? (shadow[0] + shadow[1] + shadow[2]) / l : 1.0;
    }
};

Probes probe(const Fixture& f, const eng::Image& img) {
    const M4 vp = viewProj(f.camera, 1.0);
    const auto s = project(vp, {0.75, 0.0, 0.0}), l = project(vp, {-0.75, 0.0, 0.0});
    return {pixel(img, s[0], s[1]), pixel(img, l[0], l[1])};
}

std::string str(const std::array<int, 3>& p) {
    return std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]);
}

} // namespace

TEST_SUITE("renderer.lights") {

TEST_CASE("each punctual light type shadows the wall in normal mode (directional CSM, spot, point cube)") {
    for (const char* kind : {"directional", "spot", "point"}) {
        const std::string kindName = kind;
        CAPTURE(kindName);
        Fixture f = open(lightsScene(kind));
        ScopedCVar ibl(f.r->settings(), "r.IBL.Intensity", "0.3");
        const eng::Image img = render(f);
        const Probes p = probe(f, img);
        MESSAGE(kindName << ": shadow " << str(p.shadow) << " lit " << str(p.lit) << " ratio " << p.ratio());
        CHECK_FALSE(isBackground(p.shadow));
        CHECK_FALSE(isBackground(p.lit));
        CHECK(p.ratio() <= 0.6);
        done(f);
    }
}

TEST_CASE("the facade lists the asset's lights, toggles them and adds one") {
    Fixture f = open(lightsScene("point"));
    ScopedCVar ibl(f.r->settings(), "r.IBL.Intensity", "0.3");
    std::vector<eng::LightInfo> lights = f.r->lights(f.scene);
    REQUIRE(lights.size() == 1);
    CHECK(lights[0].name == "bulb");
    CHECK(lights[0].type == eng::LightType::Point);
    CHECK(lights[0].enabled);
    CHECK(lights[0].fromAsset);
    CHECK(std::abs(lights[0].position[0] + 1.2f) < 1e-5f);
    CHECK(std::abs(lights[0].position[2] - 3.0f) < 1e-5f);
    CHECK(lights[0].intensity == 40.0f);
    const Probes on = probe(f, render(f));

    REQUIRE(f.r->setLightEnabled(f.scene, 0, false));
    CHECK_FALSE(f.r->lights(f.scene)[0].enabled);
    CHECK_FALSE(f.r->setLightEnabled(f.scene, 1, false)); // no such light
    const Probes off = probe(f, render(f));
    MESSAGE("on: lit " << str(on.lit) << " / off: lit " << str(off.lit) << " shadow " << str(off.shadow));
    CHECK(off.lit[0] + off.lit[1] + off.lit[2] < on.lit[0] + on.lit[1] + on.lit[2]); // the bulb lit it
    CHECK(off.ratio() > 0.85);                                                     // no light, no shadow

    // An added directional light (world space, pointing down -Z towards the wall) lights both points the same.
    eng::LightInfo sun;
    sun.name = "added sun";
    sun.type = eng::LightType::Directional;
    sun.intensity = 3.0f;
    sun.direction = {0.0f, 0.0f, -1.0f};
    auto idx = f.r->addLight(f.scene, sun);
    REQUIRE_MESSAGE(idx.has_value(), (idx ? std::string() : idx.error().message));
    CHECK(*idx == 1);
    lights = f.r->lights(f.scene);
    REQUIRE(lights.size() == 2);
    CHECK_FALSE(lights[1].fromAsset);
    CHECK(lights[1].enabled);
    const Probes added = probe(f, render(f));
    MESSAGE("added sun: lit " << str(added.lit) << " shadow " << str(added.shadow));
    CHECK(added.lit[0] + added.lit[1] + added.lit[2] > off.lit[0] + off.lit[1] + off.lit[2] + 30);
    CHECK(added.ratio() > 0.85); // straight-on light: the box's shadow is behind the box, not at the probes
    done(f);
}

TEST_CASE("sg.ShadowQuality 0 and 3 render differently; 0 has no shadow") {
    Fixture f = open(lightsScene("directional"));
    ScopedCVar ibl(f.r->settings(), "r.IBL.Intensity", "0.3");
    eng::Image q3, q0;
    {
        ScopedCVar sg(f.r->settings(), "sg.ShadowQuality", "3");
        q3 = render(f);
    }
    {
        ScopedCVar sg(f.r->settings(), "sg.ShadowQuality", "0");
        CHECK_FALSE(f.r->settings().find("r.Shadow.Enable")->getBool());
        q0 = render(f);
    }
    size_t differing = 0;
    for (size_t i = 0; i < q3.rgba8.size(); ++i) {
        differing += q3.rgba8[i] != q0.rgba8[i] ? 1 : 0;
    }
    CHECK(differing > 100);
    const Probes p3 = probe(f, q3), p0 = probe(f, q0);
    MESSAGE("sg 3: ratio " << p3.ratio() << ", sg 0: ratio " << p0.ratio());
    CHECK(p3.ratio() <= 0.6);
    CHECK(p0.ratio() > 0.85);
    done(f);
}

TEST_CASE("r.Shadow.PointLights=0 removes the point light's shadow, not the light") {
    Fixture f = open(lightsScene("point"));
    ScopedCVar ibl(f.r->settings(), "r.IBL.Intensity", "0.3");
    const Probes with = probe(f, render(f));
    Probes without;
    {
        ScopedCVar pl(f.r->settings(), "r.Shadow.PointLights", "0");
        without = probe(f, render(f));
    }
    MESSAGE("point shadows on: ratio " << with.ratio() << ", off: ratio " << without.ratio());
    CHECK(with.ratio() <= 0.6);
    CHECK(without.ratio() > 0.85);
    CHECK(std::abs((without.lit[0] + without.lit[1] + without.lit[2]) - (with.lit[0] + with.lit[1] + with.lit[2])) <=
          6); // the lit point keeps the light
    done(f);
}

TEST_CASE("r.Shadow.MaxPointLights=2: only the two brightest point lights at the camera cast; 0 casts none") {
    // Plan F5 Task 5. point.gltf with its bulb off and four added point lights at the same distance from the camera
    // (0, 0, 6.83): each throws the box's shadow on the wall at its mirror point. Intensities 4 / 1 / 3 / 2, so
    // intensity / distance^2 ranks lights 0 and 2 first. Shadow probes: light 0 at (-1.2, 0, 3) -> (0.75, 0, 0),
    // light 1 at (1.2, 0, 3) -> (-0.75, 0, 0), light 2 at (0, 1.2, 3) -> (0, -0.75, 0), light 3 at (0, -1.2, 3) ->
    // (0, 0.75, 0). A casting light darkens its probe against the render without point shadows; a light without a
    // shadow leaves its probe unchanged (the other lights' shadows do not reach it).
    Fixture f = open(lightsScene("point"));
    ScopedCVar ibl(f.r->settings(), "r.IBL.Intensity", "0.3");
    REQUIRE(f.r->setLightEnabled(f.scene, 0, false));
    const std::array<std::array<float, 3>, 4> pos{{{-1.2f, 0.0f, 3.0f}, {1.2f, 0.0f, 3.0f}, {0.0f, 1.2f, 3.0f},
                                                   {0.0f, -1.2f, 3.0f}}};
    const std::array<float, 4> intensity{4.0f, 1.0f, 3.0f, 2.0f}; // sum 10: the probes stay below saturation
    const std::array<V3, 4> probes{{{0.75, 0.0, 0.0}, {-0.75, 0.0, 0.0}, {0.0, -0.75, 0.0}, {0.0, 0.75, 0.0}}};
    for (size_t i = 0; i < 4; ++i) {
        eng::LightInfo l;
        l.type = eng::LightType::Point;
        l.position = pos[i];
        l.intensity = intensity[i];
        REQUIRE(f.r->addLight(f.scene, l).has_value());
    }
    const M4 vp = viewProj(f.camera, 1.0);
    const auto sums = [&](const eng::Image& img) {
        std::array<int, 4> s{};
        for (size_t i = 0; i < 4; ++i) {
            const auto px = project(vp, probes[i]);
            const auto p = pixel(img, px[0], px[1]);
            s[i] = p[0] + p[1] + p[2];
        }
        return s;
    };
    eng::Image none, two, zero, all;
    uint32_t tilesTwo = 0, tilesZero = 0, tilesAll = 0;
    {
        ScopedCVar pl(f.r->settings(), "r.Shadow.PointLights", "0");
        none = render(f);
    }
    {
        ScopedCVar mp(f.r->settings(), "r.Shadow.MaxPointLights", "2");
        two = render(f);
        tilesTwo = f.r->frameStats().shadowTiles;
    }
    {
        ScopedCVar mp(f.r->settings(), "r.Shadow.MaxPointLights", "0");
        zero = render(f);
        tilesZero = f.r->frameStats().shadowTiles;
    }
    {
        ScopedCVar mp(f.r->settings(), "r.Shadow.MaxPointLights", "4");
        all = render(f);
        tilesAll = f.r->frameStats().shadowTiles;
    }
    const auto sNone = sums(none), sTwo = sums(two), sAll = sums(all);
    for (size_t i = 0; i < 4; ++i) {
        MESSAGE("light " << i << " probe: no point shadows " << sNone[i] << ", MaxPointLights 2: " << sTwo[i]
                         << ", 4: " << sAll[i]);
        CHECK_FALSE(isBackground(pixel(two, project(vp, probes[i])[0], project(vp, probes[i])[1])));
        CHECK(sAll[i] < sNone[i]); // every light can cast here (sanity: each probe is in its light's shadow)
    }
    CHECK(sTwo[0] + 15 <= sNone[0]); // brightest: casts
    CHECK(sTwo[2] + 15 <= sNone[2]); // second: casts
    CHECK(std::abs(sTwo[1] - sNone[1]) <= 3); // lights without a shadow
    CHECK(std::abs(sTwo[3] - sNone[3]) <= 3);
    CHECK(tilesTwo == 12);
    CHECK(tilesAll == 24);
    CHECK(tilesZero == 0);
    CHECK(zero.rgba8 == none.rgba8); // 0 = no point shadow at all
    done(f);
}

TEST_CASE("r.Lighting.MaxLights=0 and r.Lighting.Punctual=0 drop the punctual light; r.Lighting.Specular=0 dims it") {
    Fixture f = open(lightsScene("spot"));
    ScopedCVar ibl(f.r->settings(), "r.IBL.Intensity", "0.3");
    const Probes on = probe(f, render(f));
    Probes none, noPunctual, noSpecular;
    {
        ScopedCVar m(f.r->settings(), "r.Lighting.MaxLights", "0");
        none = probe(f, render(f));
    }
    {
        ScopedCVar m(f.r->settings(), "r.Lighting.Punctual", "0");
        noPunctual = probe(f, render(f));
    }
    {
        ScopedCVar m(f.r->settings(), "r.Lighting.Specular", "0");
        noSpecular = probe(f, render(f));
    }
    const auto sum = [](const std::array<int, 3>& p) { return p[0] + p[1] + p[2]; };
    MESSAGE("lit: on " << str(on.lit) << ", MaxLights 0 " << str(none.lit) << ", Punctual 0 " << str(noPunctual.lit)
                       << ", Specular 0 " << str(noSpecular.lit));
    CHECK(sum(none.lit) + 30 < sum(on.lit));
    CHECK(sum(noPunctual.lit) == sum(none.lit));
    CHECK(sum(noSpecular.lit) <= sum(on.lit));
    CHECK(sum(noSpecular.lit) > sum(none.lit) + 30);
    done(f);
}

TEST_CASE("reference mode draws punctual lights only with r.ReferenceMode.Punctual=1, and never shadows") {
    Fixture f = open(lightsScene("spot"));
    Probes off, on;
    {
        ScopedCVar rm(f.r->settings(), "r.ReferenceMode", "1");
        off = probe(f, render(f));
        {
            ScopedCVar rp(f.r->settings(), "r.ReferenceMode.Punctual", "1");
            on = probe(f, render(f));
        }
    }
    MESSAGE("reference mode: punctual off lit " << str(off.lit) << " shadow " << str(off.shadow) << ", on lit "
                                                << str(on.lit) << " shadow " << str(on.shadow));
    CHECK(off.lit[0] + off.lit[1] + off.lit[2] + 30 < on.lit[0] + on.lit[1] + on.lit[2]);
    CHECK(on.ratio() > 0.6); // the light reaches the shadow point too: no shadow in reference mode
    done(f);
}

TEST_CASE("skinned and morphed casters render through the shadow pipelines (SKIN / MORPH permutations)") {
    // f03/rest quads displaced +2 in x by a skin joint / a morph target (test_facade.cpp); a spot light from the front
    // makes every caster go through the shadow pass's SKIN1 / MORPH1 depth pipelines (T0: the Skin cbuffer and the
    // morph vertex stream). The quad stays at its displaced place, nothing at the origin, validation 0.
    for (const char* name : {"skin_quad", "morph_quad"}) {
        const std::string quad = name;
        CAPTURE(quad);
        Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f03" / "rest" / (quad + ".gltf"));
        eng::LightInfo spot;
        spot.type = eng::LightType::Spot;
        spot.position = {2.0f, 0.0f, 3.0f};
        spot.direction = {0.0f, 0.0f, -1.0f};
        spot.outerConeAngle = 0.8f;
        spot.intensity = 20.0f;
        REQUIRE(f.r->addLight(f.scene, spot).has_value());
        eng::LightInfo point;
        point.type = eng::LightType::Point;
        point.position = {2.0f, 1.0f, 2.0f};
        point.intensity = 5.0f;
        REQUIRE(f.r->addLight(f.scene, point).has_value());
        // The fit camera frames the undeformed quad; this camera sees the origin and x = 2 (as test_facade.cpp).
        f.camera.position = {1.0f, 0.0f, 6.0f};
        f.camera.target = {1.0f, 0.0f, 0.0f};
        f.camera.yfov = 0.785398163f;
        f.camera.znear = 0.1f;
        f.camera.zfar = 100.0f;
        f.r->setCamera(f.camera);
        const eng::Image img = render(f);
        const M4 vp = viewProj(f.camera, 1.0);
        const auto moved = project(vp, {2.0, 0.0, 0.0}), origin = project(vp, {0.0, 0.0, 0.0});
        CHECK_FALSE(isBackground(pixel(img, moved[0], moved[1])));
        CHECK(isBackground(pixel(img, origin[0], origin[1])));
        done(f);
    }
}

TEST_CASE("the asset info lists each extension used as loaded or ignored with the reason") {
    Fixture f = open(sample("LightsPunctualLamp", "glTF-Binary"));
    const eng::AssetInfo* info = f.r->assetInfo(f.asset);
    REQUIRE(info != nullptr);
    REQUIRE(info->extensions.size() == info->extensionsUsed.size());
    bool lights = false, transmission = false;
    for (const eng::ExtensionStatus& e : info->extensions) {
        MESSAGE(e.name << ": " << std::string(e.loaded ? "loaded" : "ignored") << " (" << e.note << ")");
        if (e.name == "KHR_lights_punctual") {
            lights = e.loaded;
        }
        if (e.name == "KHR_materials_transmission") {
            // Plan F6 Task 7: Supported (the transmission pass).
            transmission = e.loaded && e.note.find("Task 7") != std::string::npos;
        }
    }
    CHECK(lights);
    CHECK(transmission);
    done(f);
}

TEST_CASE("T0 renderers default r.Lighting.MaxLights to 8 at PlatformIni; T1 / T2 keep 64") {
    // Plan F4 Task 1 carry-over 4. Nothing sets the cvar here: Renderer::create on a T0 device sets 8 at
    // CVarSource::PlatformIni (a user / command-line value outranks it: headless.cli.maxlights_t0_cmdline).
    Fixture f = open(lightsScene("spot"));
    const eng::CVar* c = f.r->settings().find("r.Lighting.MaxLights");
    REQUIRE(c != nullptr);
    MESSAGE("tier " << f.r->caps().tier << ": r.Lighting.MaxLights " << c->getInt() << " ("
                    << std::string(eng::cvarSourceName(c->source())) << ")");
    if (f.r->caps().tier == 0) {
        CHECK(c->getInt() == 8);
        CHECK(c->source() == eng::CVarSource::PlatformIni);
    } else {
        CHECK(c->getInt() == 64);
        CHECK(c->source() < eng::CVarSource::PlatformIni);
    }
    done(f);
}

TEST_CASE("r.Lighting.Specular=0 darkens the box's highlight by >= 30 (R+G+B)") {
    // Plan F4 Task 1 carry-over 5 (strict): the asset's point light is off; an added point light sits on the mirror
    // direction of the camera about the box's front face (z = 1.1, roughness 0.6), so the specular peak is at the
    // face centre H = (0, 0, 1.1), the probe.
    Fixture f = open(lightsScene("point"));
    ScopedCVar ibl(f.r->settings(), "r.IBL.Intensity", "0.3");
    REQUIRE(f.r->setLightEnabled(f.scene, 0, false));
    const V3 h{0.0, 0.0, 1.1};
    const V3 toCam = norm(sub({f.camera.position[0], f.camera.position[1], f.camera.position[2]}, h));
    eng::LightInfo l;
    l.type = eng::LightType::Point;
    l.intensity = 8.0f;
    l.position = {float(h[0] - 2.0 * toCam[0]), float(h[1] - 2.0 * toCam[1]), float(h[2] + 2.0 * toCam[2])};
    REQUIRE(f.r->addLight(f.scene, l).has_value());
    const M4 vp = viewProj(f.camera, 1.0);
    const auto px = project(vp, h);
    const std::array<int, 3> on = pixel(render(f), px[0], px[1]);
    std::array<int, 3> off;
    {
        ScopedCVar sp(f.r->settings(), "r.Lighting.Specular", "0");
        off = pixel(render(f), px[0], px[1]);
    }
    const int sOn = on[0] + on[1] + on[2], sOff = off[0] + off[1] + off[2];
    MESSAGE("highlight probe (" << px[0] << ", " << px[1] << "): specular on " << str(on) << " (sum " << sOn
                                << "), off " << str(off) << " (sum " << sOff << "), margin " << sOn - sOff);
    CHECK_FALSE(isBackground(on));
    CHECK(sOff + 30 <= sOn);
    done(f);
}

TEST_CASE("r.Shadow.Filter Hard vs PCF: the penumbra pixel at the shadow edge differs by >= 10 (R+G+B)") {
    // Plan F4 Task 1 carry-over 8 (render pair). spot.gltf, r.Shadow.MapResolution 256 so the 3 x 3 PCF penumbra spans
    // several pixels; the penumbra probe is the pixel of the Hard render's largest step along the row of the shadow
    // point (wall x 0.45 .. 1.6, right of the box's silhouette).
    Fixture f = open(lightsScene("spot"));
    ScopedCVar ibl(f.r->settings(), "r.IBL.Intensity", "0.3");
    ScopedCVar res(f.r->settings(), "r.Shadow.MapResolution", "256");
    eng::Image hard, pcf;
    {
        ScopedCVar flt(f.r->settings(), "r.Shadow.Filter", "Hard");
        hard = render(f);
    }
    {
        ScopedCVar flt(f.r->settings(), "r.Shadow.Filter", "PCF");
        pcf = render(f);
    }
    const M4 vp = viewProj(f.camera, 1.0);
    const auto a = project(vp, {0.45, 0.0, 0.0}), b = project(vp, {1.6, 0.0, 0.0});
    const auto sum = [](const std::array<int, 3>& p) { return p[0] + p[1] + p[2]; };
    int edge = a[0], step = -1;
    for (int x = a[0]; x < b[0]; ++x) {
        const int d = std::abs(sum(pixel(hard, x + 1, a[1])) - sum(pixel(hard, x, a[1])));
        if (d > step) {
            step = d;
            edge = x;
        }
    }
    int best = 0, bestX = edge;
    for (int x = edge - 1; x <= edge + 2; ++x) {
        const int d = std::abs(sum(pixel(hard, x, a[1])) - sum(pixel(pcf, x, a[1])));
        if (d > best) {
            best = d;
            bestX = x;
        }
    }
    MESSAGE("Hard edge at x " << edge << " (step " << step << "), penumbra probe (" << bestX << ", " << a[1]
                              << "): Hard " << str(pixel(hard, bestX, a[1])) << ", PCF " << str(pixel(pcf, bestX, a[1]))
                              << ", |diff| " << best);
    CHECK(step >= 30); // the Hard render has a shadow edge on that row
    CHECK(best >= 10);
    done(f);
}

} // TEST_SUITE
