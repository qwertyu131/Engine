// The viewer's panel for touch screens (plan F11 Task 8) in a real window, with the touches of a finger made up here: the
// contents of the window's own events are not used. The Android app draws the same code (scripts/ci/android_app.py).
//   touch_panel_tests --pictures=<dir> [doctest options]     every picture is written to <dir>
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "InteractPanel.h"
#include "Panels.h"
#include "TouchLayout.h"

#include "Image.h"
#include "Utf8.h"
#include "platform/android/TouchInput.h"

#include <engine/Renderer.h>
#include <engine/Window.h>

#include <imgui.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using namespace eng::viewer;
namespace fs = std::filesystem;

namespace {

fs::path g_out;

struct Screen {
    std::unique_ptr<eng::platform::Window> window;
    std::unique_ptr<eng::Renderer> renderer;
    eng::AssetHandle asset;
    eng::SceneHandle scene;
    uint32_t width, height;
    TouchPanel panel;
    TouchLayout layout;
    TouchRouter router;
    DebugUi ui;
    Interact interact;
    AnimationState anim;
    eng::viewer::FrameStats stats;
    size_t imageEvents = 0;

    Screen(uint32_t w, uint32_t h, float scale, const char* model) {
        eng::platform::WindowDesc wd;
        wd.width = w;
        wd.height = h;
        wd.title = "touch_panel_tests";
        auto made = eng::platform::Window::create(wd);
        REQUIRE_MESSAGE(made.has_value(), (made ? std::string() : made.error().message));
        window = std::move(*made);
        width = window->size().width;
        height = window->size().height;
        eng::RendererDesc rd;
        rd.window = eng::nativeWindowOf(*window);
        rd.width = width;
        rd.height = height;
        rd.debugUi = true;
        rd.shaderDir = eng::golden::fromUtf8(ENG_TEST_SHADER_DIR);
        rd.assetDir = eng::golden::fromUtf8(ENG_TEST_ASSET_DIR);
        auto r = eng::Renderer::create(rd);
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        renderer = std::move(*r);
        REQUIRE(renderer->settings().set("r.IBL.Environment", "builtin"));
        const fs::path file = eng::golden::fromUtf8(std::string(ENG_TEST_ASSET_DIR) + "/" + model);
        auto a = renderer->loadAsset(file);
        REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
        asset = *a;
        auto s = renderer->instantiate(asset);
        REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
        scene = *s;
        interact.setScene(*renderer, scene, file, true); // as the app does
        panel.dpiScale = scale;
        panel.model = model;
        panel.insets = {0.0f, 24.0f * scale, 0.0f, 16.0f * scale, 56.0f * scale};
        setTouchStyle(scale);
    }
    ~Screen() {
        CHECK(renderer->finish().has_value());
        CHECK(renderer->validationErrorCount() == 0);
    }

    void open(bool on) {
        layout = touchLayout(width, height, panel.dpiScale, panel.insets, on);
        renderer->setImageSize(layout.imageWidth, layout.imageHeight);
        renderer->setCamera(renderer->fitCamera(scene, float(layout.imageWidth) / float(layout.imageHeight)));
    }

    void frames(int n, std::vector<eng::platform::InputEvent> events = {}) {
        for (int i = 0; i < n; ++i) {
            window->pollEvents();
            (void)window->takeEvents();
            const bool list = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
            const TouchEvents touch = router.feed(events, layout, list, 5.0f * ImGui::GetStyle().FontSizeBase * panel.dpiScale);
            events.clear();
            imageEvents += touch.image.size();
            renderer->beginUi(1.0f / 60.0f, panel.dpiScale, touch.panel);
            drawTouchPanel(*renderer, asset, scene, stats, ui, interact, anim, layout, panel);
            const auto drawn = renderer->renderFrame();
            REQUIRE_MESSAGE(drawn.has_value(), (drawn ? std::string() : drawn.error().message));
        }
    }

    eng::golden::Image picture(const std::string& name) {
        renderer->requestCapture();
        frames(1);
        auto image = renderer->readback();
        REQUIRE(image.has_value());
        eng::golden::Image out;
        out.width = int(image->width);
        out.height = int(image->height);
        out.channels = 4;
        out.rgba8 = std::move(image->rgba8);
        if (!g_out.empty()) {
            fs::create_directories(g_out);
            CHECK(eng::golden::savePng(g_out / (name + ".png"), out));
        }
        return out;
    }

    void finger(std::initializer_list<std::pair<float, float>> points) {
        eng::platform::TouchInput input(8.0f * panel.dpiScale);
        double t = 0.0;
        std::vector<eng::platform::InputEvent> events;
        const auto add = [&](const std::vector<eng::platform::InputEvent>& more) { events.insert(events.end(), more.begin(), more.end()); };
        for (const auto& [x, y] : points) {
            const eng::platform::Touch touch{1, x, y};
            add(input.feed({&touch, 1}, t));
            t += 0.02;
        }
        add(input.feed({}, t));
        frames(12, events); // ImGui spreads the events over frames
    }

    const TouchTarget& target(const std::string& name) {
        const auto it = std::find_if(panel.targets.begin(), panel.targets.end(), [&](const TouchTarget& t) { return t.name == name; });
        REQUIRE_MESSAGE(it != panel.targets.end(), name);
        return *it;
    }
    void tap(const std::string& name) {
        const TouchTarget t = target(name);
        finger({{t.x + t.width / 2, t.y + t.height / 2}});
    }
    void choose(const std::string& section) {
        if (panel.section != section) {
            tap("section");
            tap(section);
        }
        REQUIRE(panel.section == section);
    }
};

size_t colours(const eng::golden::Image& image, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
    std::map<uint32_t, size_t> seen;
    for (uint32_t y = y0; y < y1; ++y) {
        for (uint32_t x = x0; x < x1; ++x) {
            const uint8_t* p = &image.rgba8[(size_t(y) * size_t(image.width) + x) * 4];
            ++seen[uint32_t(p[0] >> 4) << 8 | uint32_t(p[1] >> 4) << 4 | uint32_t(p[2] >> 4)];
        }
    }
    return seen.size();
}

} // namespace

TEST_CASE("every section, beside and under the image: all that can be tapped has 48 dp") {
    struct Model {
        const char* name;
        const char* file;
        std::vector<std::string> sections; // to draw
        std::vector<std::string> targets;  // what each of them has to tap, next to anything else
    };
    const Model models[] = {
        {"", "glTF-Sample-Assets/Models/BoxAnimated/glTF/BoxAnimated.gltf",
         {"Asset", "Scalability", "Lights", "Animation", "Material", "Frame", "Capabilities", "Device"}, {}},
        {"splat-", "f06b/sh3.gltf", {"Splats"}, {"r.Splat.Enable", "r.Splat.SHDegree", "r.Splat.MaxSplats"}},
        {"graph-", "f16/click.gltf", {"Interact"}, {"Start", "Stop", "Restart"}},
    };
    for (const Model& m : models) {
        for (const auto& [place, w, h, scale] : {std::tuple{"beside", 1000u, 700u, 1.25f}, std::tuple{"below", 480u, 720u, 1.5f}}) {
            const std::string name = std::string(m.name) + place;
            CAPTURE(name);
            Screen s(w, h, scale, m.file);
            s.open(false);
            s.frames(3);
            const auto closed = s.picture(name + "-closed");
            CHECK(s.panel.targets.empty());
            s.open(true);
            CHECK(s.layout.beside == (std::string(place) == "beside"));
            s.frames(3);
            for (const std::string& section : m.sections) {
                CAPTURE(section);
                s.choose(section);
                const auto picture = s.picture(name + "-" + section);
                const uint32_t iw = s.layout.imageWidth, ih = s.layout.imageHeight;
                CHECK(colours(picture, 0, 0, iw, ih) >= 8); // the model before the sky
                CHECK(colours(picture, uint32_t(s.layout.panel.x), uint32_t(s.layout.panel.y), s.width, uint32_t(s.layout.panel.y + 100)) >= 3);
                CHECK(s.panel.targets.size() >= 1);
                for (const TouchTarget& t : s.panel.targets) {
                    CAPTURE(t.name);
                    CHECK(t.height >= 47.9f * scale);
                    CHECK(t.width >= 47.9f * scale);
                    CHECK(t.x >= s.layout.panel.x);
                    CHECK(t.x + t.width <= s.layout.panel.x + s.layout.panel.width + 0.5f);
                }
                for (const std::string& wanted : m.targets) {
                    CAPTURE(wanted);
                    CHECK(std::any_of(s.panel.targets.begin(), s.panel.targets.end(), [&](const TouchTarget& t) { return t.name == wanted; }));
                }
            }
            CHECK(s.imageEvents == 0);
        }
    }
}

TEST_CASE("a finger moves a slider, sets a check box and scrolls") {
    Screen s(1000, 700, 1.25f, "glTF-Sample-Assets/Models/BoxAnimated/glTF/BoxAnimated.gltf");
    s.open(true);
    s.frames(3);
    s.choose("Scalability");
    REQUIRE(s.renderer->settings().setScalability(eng::ScalabilityGroup::Shadow, 0, eng::CVarSource::UserIni));
    s.frames(2);
    const TouchTarget slider = s.target("ShadowQuality");
    const float y = slider.y + slider.height / 2;
    s.finger({{slider.x + 5, y}, {slider.x + slider.width / 2, y + 2}, {slider.x + slider.width - 3, y + 5}});
    CHECK(s.renderer->settings().find("sg.ShadowQuality")->getInt() == 4);
    // The same slider under a finger that scrolls: the value stays, the contents move with the finger.
    s.finger({{slider.x + 5, y}, {slider.x + 8, y - 40}, {slider.x + 8, y - 60}});
    CHECK(s.renderer->settings().find("sg.ShadowQuality")->getInt() == 4);
    CHECK(s.target("ShadowQuality").y == doctest::Approx(slider.y - 60).epsilon(0.02));
    s.renderer->settings().setScalability(eng::ScalabilityGroup::Shadow, 3, eng::CVarSource::UserIni);

    s.choose("Lights");
    const eng::CVar* mode = s.renderer->settings().find("r.ReferenceMode");
    REQUIRE(mode);
    const bool before = mode->getBool();
    s.tap("r.ReferenceMode");
    CHECK(mode->getBool() != before);
    s.tap("r.ReferenceMode");
    CHECK(mode->getBool() == before);

    s.choose("Animation");
    const bool playing = s.anim.playing;
    s.tap(playing ? "Pause" : "Play");
    CHECK(s.anim.playing != playing);
}

TEST_CASE("a finger opens the upscaler section and chooses FSR1") { // merge of F9 and F11
    Screen s(1000, 700, 1.25f, "glTF-Sample-Assets/Models/BoxAnimated/glTF/BoxAnimated.gltf");
    s.open(true);
    s.frames(3);
    s.choose("Frame");
    s.tap("upscaler");
    const auto picture = s.picture("upscaler");
    const TouchTarget mode = s.target("r.Upscaler.Mode");
    CHECK(mode.height >= 47.9f * 1.25f);
    CHECK(s.target("r.Upscaler.Quality").height >= 47.9f * 1.25f);
    s.tap("r.Upscaler.Mode");
    s.tap("FSR1");
    const eng::CVar* cvar = s.renderer->settings().find("r.Upscaler.Mode");
    REQUIRE(cvar);
    CHECK(cvar->getString() == "FSR1");
    s.frames(2);
    CHECK(s.renderer->frameStats().renderWidth == (s.layout.imageWidth * 10 + 14) / 15); // the quality Quality: 1.5 per axis
}

TEST_CASE("a finger switches the splats off, and stops and starts the behaviour graph") {
    {
        Screen s(1000, 700, 1.25f, "f06b/sh3.gltf");
        s.open(true);
        s.frames(3);
        s.choose("Splats");
        const eng::CVar* enable = s.renderer->settings().find("r.Splat.Enable");
        REQUIRE(enable);
        REQUIRE(enable->getBool());
        s.tap("r.Splat.Enable");
        CHECK_FALSE(enable->getBool());
        s.tap("r.Splat.Enable");
        CHECK(enable->getBool());
    }
    Screen s(480, 720, 1.5f, "f16/click.gltf");
    s.open(true);
    s.frames(3);
    s.choose("Interact");
    REQUIRE(s.interact.running());
    s.tap("Stop");
    CHECK_FALSE(s.interact.running());
    s.tap("Start");
    CHECK(s.interact.running());
}

int main(int argc, char** argv) {
    doctest::Context context(argc, argv);
    for (int i = 1; i < argc; ++i) {
        if (const std::string a = argv[i]; a.starts_with("--pictures=")) {
            g_out = eng::golden::fromUtf8(a.substr(11));
        }
    }
    return context.run();
}
