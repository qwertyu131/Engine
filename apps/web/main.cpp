// The viewer in a web page (plan F10 Task 16): one model in a canvas, with the panels and the camera of the desktop viewer.
// app.js is the other half: it loads the program, puts the files into the memory file system, runs the frame loop and shows
// the messages. One backend per build: WebGPU, or WebGL2 (OpenGL ES).
//
// JavaScript enters the program only through the functions at the end of this file, one at a time: a call that returns a
// promise (JSPI) may be suspended, and until it is settled no other one may be made. app.js has a queue for that.
//
//   camera      left mouse drag or one finger turns, right drag or two fingers move, wheel or pinch zooms, a double tap goes
//               back to the start view. Keys of the canvas: arrows turn, with Shift they move, + and - zoom, F fits, Space
//               plays, N goes to the next panel and Escape leaves it
//   panels      "windows": those of the desktop viewer (Panels.h drawPanels, drawScenePanels, drawAnimationPanel);
//               "docked": the one panel of the Android app beside or below the image (drawTouchPanel)
//
// Files: /app/shaders/<target>.shaderpack, /app/Config/*.ini, /app/assets/environments/*.hdr, /user/Engine.ini.
#include "InstallPaths.h"
#include "InteractPanel.h"
#include "Orbit.h"
#include "Panels.h"
#include "Session.h"
#include "TouchLayout.h"

#include <engine/Renderer.h>
#include <engine/Settings.h>
#include <engine/Window.h>

#include <imgui.h>
#include <nlohmann/json.hpp>

#include <emscripten/em_js.h>
#include <emscripten/emscripten.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;

constexpr int kUsage = eng::rhi::kExitUsage, kDeviceLost = eng::rhi::kExitDeviceLost;

EM_JS(void, eng_viewer_progress, (int stage, int done, int total), { Module["onProgress"]?.(stage, done, total); });
// Lets the page react and draw. Not for a hidden page, whose timers run once per second.
EM_ASYNC_JS(void, eng_viewer_pause, (), {
    if (!document.hidden) await new Promise((resolve) => { setTimeout(resolve); });
});

// RendererDesc::onProgress: the work goes on in slices.
void onProgress(const eng::LoadProgress& p) {
    static std::chrono::steady_clock::time_point last;
    static eng::LoadProgress::Stage stage{};
    const auto now = std::chrono::steady_clock::now();
    if (now - last < std::chrono::milliseconds(12) && p.stage == stage) {
        return;
    }
    stage = p.stage;
    eng_viewer_progress(static_cast<int>(p.stage), static_cast<int>(p.done), static_cast<int>(p.total));
    eng_viewer_pause();
    last = std::chrono::steady_clock::now();
}

eng::Error error(std::string text) { return eng::Error{kUsage, std::move(text)}; }

const char* toString(eng::FeatureState s) {
    switch (s) {
    case eng::FeatureState::On: return "on";
    case eng::FeatureState::Fallback: return "fallback";
    case eng::FeatureState::Off: return "off";
    }
    return "?";
}

const char* name(eng::rhi::Backend b) { return b == eng::rhi::Backend::GLES ? "webgl2" : "webgpu"; }

// What outlives a lost device: the camera and the state of the scene, for the model that is opened again.
struct Kept {
    std::string model;
    eng::viewer::SessionState session;
};

class App {
public:
    explicit App(std::optional<Kept> kept) : kept_(std::move(kept)) {}

    eng::Result<void> init(const char* canvas) {
        static bool settingsLoaded = false;
        eng::Settings settings;
        static const eng::CVar* const validation = settings.registry().registerBool(
            "r.Viewer.Validation", false, "Backend checks of every call; an error ends the viewer. Read at the start.");
        ui_.userDir = "/user";
        if (!settingsLoaded) {
            settingsLoaded = true;
            eng::app::useBuiltinEnvironment(settings, "/app/assets");
            eng::ConfigPaths config;
            config.configDir = "/app/Config";
            config.platform = "Web";
            config.userDir = ui_.userDir;
            if (auto r = settings.loadConfig(config); !r) {
                return std::unexpected(r.error());
            }
        }

        eng::platform::WindowDesc wd;
        wd.canvas = canvas;
        auto window = eng::platform::Window::create(wd);
        if (!window) {
            return std::unexpected(window.error());
        }
        window_ = std::move(*window);
        size_ = window_->size();

        eng::RendererDesc rd;
        rd.backend = backend();
        rd.validation = validation->getBool();
        rd.debugUi = true;
        rd.window = eng::nativeWindowOf(*window_);
        rd.width = size_.width;
        rd.height = size_.height;
        rd.shaderDir = "/app/shaders";
        rd.assetDir = "/app/assets";
        rd.onProgress = onProgress;
        auto renderer = eng::Renderer::create(rd);
        if (!renderer) {
            return std::unexpected(renderer.error());
        }
        renderer_ = std::move(*renderer);
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        ImGui::GetIO().IniFilename = nullptr;
        style_ = ImGui::GetStyle();
        return {};
    }

    static eng::rhi::Backend backend() { return eng::Renderer::compiledBackends().front(); }

    eng::Result<void> open(const fs::path& file) {
        error_.clear();
        dropNext();
        auto asset = renderer_->loadAssetAsync(file);
        if (!asset) {
            return refuse(file.filename().string(), asset.error());
        }
        next_ = {*asset, {}, file.filename().string(), file};
        return {};
    }

    // One frame, when there is something new to draw. Only an error that ends the renderer comes back.
    eng::Result<void> frame(double seconds) {
        const auto dt = static_cast<float>(std::clamp(seconds - lastSeconds_, 0.0, 0.1)); // no leap after a long frame
        lastSeconds_ = seconds;
        window_->pollEvents();
        const std::vector<eng::platform::InputEvent> events = window_->takeEvents();
        if (window_->minimized()) {
            return {};
        }
        if (const auto now = window_->size(); now != size_) {
            size_ = now;
            renderer_->resize(size_.width, size_.height);
            changed_ = kSettleFrames;
        }
        changed_ = events.empty() ? changed_ : kSettleFrames;
        arrange();
        if (!next_.asset && !animated() && changed_ <= 0) {
            return {}; // the picture is on the screen
        }
        if (next_.asset) {
            if (auto r = showNextWhenLoaded(); !r) {
                return r;
            }
        }
        if (std::exchange(ui_.autoDetectRequested, false)) { // draws frames of its own
            autoDetect();
        }
        return draw(events, dt);
    }

    int command(std::string_view what, double value) {
        changed_ = kSettleFrames;
        if (what == "panel") {
            panelOpen_ = value != 0;
            focusPanel_ = panelOpen_ && value > 1;
        } else if (what == "docked") {
            docked_ = value != 0;
        } else if (what == "touch") {
            touch_ = value != 0;
        } else if (what == "fit") {
            fit();
        } else if (what == "play") {
            anim_.play(value != 0);
        } else {
            return kUsage;
        }
        return 0;
    }

    std::optional<Kept> keep() const {
        if (!scene_) {
            return kept_; // the device was lost again before the model was back
        }
        eng::viewer::SessionState s;
        s.camera = orbit_;
        s.time = anim_.clock;
        s.playing = anim_.playing;
        s.graphRuns = interact_.running();
        if (!s.graphRuns) {
            s.layers = anim_.layersAtClock();
        }
        return Kept{shown_.name, eng::viewer::captureSession(*renderer_, scene_, s)};
    }

    void fail(const eng::Error& why) { error_ = why.message; }

    nlohmann::json status() const {
        nlohmann::json j;
        j["backend"] = name(backend());
        j["error"] = error_.empty() ? nlohmann::json() : nlohmann::json(error_);
        if (!renderer_) {
            return j;
        }
        const eng::rhi::DeviceCaps& caps = renderer_->caps();
        j["tier"] = caps.tier;
        j["adapter"] = caps.adapterName;
        const float ms = stats_.averageMs();
        j["fps"] = ms > 0.0f ? 1000.0f / ms : 0.0f;
        j["gpuMs"] = renderer_->frameStats().gpuFrameMs;
        j["frames"] = frames_;
        j["size"] = {size_.width, size_.height};
        j["model"] = scene_ ? nlohmann::json(shown_.name) : nlohmann::json();
        j["loading"] = next_.asset ? nlohmann::json(next_.name) : nlohmann::json();
        j["features"] = features_;
        j["animations"] = animations_;
        j["playing"] = anim_.playing;
        j["panel"] = {{"open", panelOpen_}, {"docked", docked()}, {"section", panel_.section},
                      {"typing", ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput}, {"beside", layout_.beside},
                      {"image", {layout_.imageWidth, layout_.imageHeight}}};
        j["camera"] = {{"yaw", orbit_.yaw}, {"pitch", orbit_.pitch}, {"distance", orbit_.distance}, {"fit", orbit_.fitDistance},
                       {"target", orbit_.target}};
        j["validationMessages"] = renderer_->validationErrorCount();
        return j;
    }

private:
    struct Model {
        eng::AssetHandle asset;
        eng::SceneHandle scene;
        std::string name;
        fs::path file;
    };

    static constexpr int kSettleFrames = 30; // after a change, for effects that use earlier frames

    bool docked() const { return docked_ || touch_; } // the windows are too small for fingers
    bool animated() const { return scene_ && (interact_.running() || (anim_.playing && animations_ > 0)); }
    float aspect() const { return layout_.imageHeight ? float(layout_.imageWidth) / float(layout_.imageHeight) : 1.0f; }

    // The style, and the parts of the canvas for the panel and the image.
    void arrange() {
        const float dpi = window_->dpiScale();
        const std::array now{docked(), touch_};
        if (dpi != panel_.dpiScale || styled_ != std::optional(now)) {
            styled_ = now;
            panel_.dpiScale = dpi;
            if (docked()) {
                eng::viewer::setTouchStyle(dpi);
            } else {
                ImGui::GetStyle() = style_;
            }
            ImGui::GetIO().AddMouseSourceEvent(touch_ ? ImGuiMouseSource_TouchScreen : ImGuiMouseSource_Mouse);
            changed_ = kSettleFrames;
        }
        const eng::viewer::TouchLayout old = std::exchange(
            layout_, eng::viewer::touchLayout(size_.width, size_.height, dpi, {}, docked() && panelOpen_));
        if (old.imageWidth == layout_.imageWidth && old.imageHeight == layout_.imageHeight && old.open == layout_.open) {
            return;
        }
        changed_ = kSettleFrames;
        if (scene_) { // the fit of the new shape, the user's angle and zoom
            keepView(orbit_);
        }
    }

    void keepView(const eng::viewer::Orbit& before) {
        const eng::viewer::Orbit view = before;
        orbit_.reset(renderer_->fitCamera(scene_, aspect()));
        orbit_.yaw = view.yaw;
        orbit_.pitch = view.pitch;
        orbit_.target = view.target;
        orbit_.distance = orbit_.fitDistance * (view.distance / view.fitDistance);
    }

    void fit() {
        if (scene_) {
            orbit_.reset(renderer_->fitCamera(scene_, aspect()));
        }
    }

    // The renderer draws the whole canvas; beside a docked panel the image is the free part of it. So the camera steps back until
    // the free part has the picture's height, and to the side until its middle is the middle of that part.
    eng::Camera camera() const {
        eng::viewer::Orbit view = orbit_;
        const auto w = float(size_.width), h = float(size_.height), iw = float(layout_.imageWidth), ih = float(layout_.imageHeight);
        if (layout_.open && ih > 0.0f) {
            view.distance *= h / ih;
            view.pan((iw - w) * 0.5f, (ih - h) * 0.5f, h);
        }
        return view.camera();
    }

    void dropNext() {
        if (next_.asset) {
            renderer_->releaseAsset(next_.asset);
        }
        next_ = {};
    }

    // The model cannot be shown: the user hears why and keeps the one that is there.
    eng::Result<void> refuse(const std::string& model, const eng::Error& why) {
        error_ = model + ": " + why.message;
        std::printf("viewer: cannot open %s\n", error_.c_str());
        dropNext();
        changed_ = kSettleFrames;
        if (why.exitCode == kDeviceLost) {
            return std::unexpected(why);
        }
        return {};
    }

    // The next model, once it is loaded, takes the place of the one that is shown, with its first frame: the programs of that
    // frame are linked in it, which can fail too.
    eng::Result<void> showNextWhenLoaded() {
        renderer_->pollAssets();
        const eng::AssetStatus status = renderer_->assetStatus(next_.asset);
        if (status.state == eng::AssetState::Loading) {
            return {};
        }
        if (status.state != eng::AssetState::Ready) {
            return refuse(next_.name, status.error.value_or(error("the model cannot be loaded")));
        }
        const bool again = kept_ && kept_->model == next_.name;
        auto scene = again ? eng::viewer::restoreSession(*renderer_, kept_->session, next_.asset) : renderer_->instantiate(next_.asset);
        if (!scene) {
            renderer_->setActiveScene(scene_);
            return refuse(next_.name, scene.error());
        }
        const eng::Camera first = renderer_->fitCamera(*scene, aspect());
        renderer_->setCamera(first);
        renderer_->setTime(again ? kept_->session.time : 0.0);
        if (auto r = renderer_->renderFrame(); !r) {
            renderer_->setActiveScene(scene_);
            return refuse(next_.name, r.error());
        }
        if (shown_.asset) {
            renderer_->releaseAsset(shown_.asset);
        }
        shown_ = std::exchange(next_, {});
        scene_ = *scene;
        interact_ = {};
        anim_.layers.clear(); // indices of the old model
        anim_.clock = 0.0;
        anim_.play(true);
        orbit_.reset(first);
        if (again) {
            anim_.clock = kept_->session.time;
            anim_.play(kept_->session.playing);
            for (const eng::AnimationLayer& l : kept_->session.layers) {
                anim_.layers.push_back({l});
                anim_.layers.back().layer.time -= anim_.clock;
            }
            keepView(kept_->session.camera);
        }
        interact_.setScene(*renderer_, scene_, shown_.file, !again || kept_->session.graphRuns);
        kept_.reset();
        animations_ = renderer_->animations(scene_).size();
        features_ = nlohmann::json::array();
        for (const eng::FeatureStatus& f : renderer_->sceneInfo(scene_).features) {
            features_.push_back({{"name", f.feature}, {"state", toString(f.state)}, {"detail", f.detail}});
        }
        panel_.model = shown_.name;
        stats_ = {};
        std::printf("viewer: loaded %s\n", shown_.name.c_str());
        changed_ = kSettleFrames;
        return {};
    }

    eng::Result<void> draw(const std::vector<eng::platform::InputEvent>& events, float dt) {
        const float dpi = panel_.dpiScale;
        const bool listOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        const ImGuiIO& io = ImGui::GetIO();
        const bool uiMouse = !touch_ && panelOpen_ && io.WantCaptureMouse;
        const bool uiKeys = panelOpen_ && io.WantCaptureKeyboard;
        std::vector<eng::platform::InputEvent> pointer, keys, toUi, toCamera;
        for (const auto& e : events) {
            const bool key = e.type == eng::platform::InputEvent::Type::Key || e.type == eng::platform::InputEvent::Type::Char;
            (key ? keys : pointer).push_back(e);
        }
        if (touch_) {
            eng::viewer::TouchEvents touch = router_.feed(pointer, layout_, listOpen, 5.0f * ImGui::GetStyle().FontSizeBase * dpi);
            toUi = std::move(touch.panel);
            toCamera = std::move(touch.image);
        } else {
            toUi = toCamera = std::move(pointer);
        }
        toUi.insert(toUi.end(), keys.begin(), keys.end());
        turn(toCamera, uiMouse);
        press(keys, uiKeys);

        stats_.push(dt * 1000.0f);
        renderer_->beginUi(dt, dpi, toUi);
        if (scene_) {
            renderer_->setCamera(camera());
        }
        anim_.graphRuns = interact_.running();
        drawPanels();
        if (scene_) {
            anim_.clock += animated() ? dt : 0.0f;
            renderer_->setTime(anim_.clock);
            if (!interact_.running() && (!anim_.layers.empty() || !renderer_->animationLayers(scene_).empty())) {
                if (auto r = renderer_->setAnimationLayers(scene_, anim_.layersAtClock()); !r) {
                    std::printf("viewer: layers: %s\n", r.error().message.c_str());
                    anim_.layers.clear();
                }
            }
            interact_.tick(*renderer_, scene_, anim_.clock, size_, uiMouse);
        }
        if (auto r = renderer_->renderFrame(); !r) {
            return r;
        }
        --changed_;
        ++frames_;
        return {};
    }

    void drawPanels() {
        if (docked()) {
            eng::viewer::drawTouchPanel(*renderer_, shown_.asset, scene_, stats_, ui_, interact_, anim_, layout_, panel_);
        } else if (panelOpen_) {
            eng::viewer::drawPanels(*renderer_, scene_, stats_, ui_, interact_);
            eng::viewer::drawScenePanels(*renderer_, shown_.asset, scene_, float(size_.width));
            eng::viewer::drawAnimationPanel(*renderer_, scene_, anim_, float(size_.width), float(size_.height));
        }
        // A window takes the keyboard when it appears; the keys belong to the camera until the user goes to the panel.
        const std::array now{docked(), panelOpen_, animations_ > 0};
        if (now != drawn_) {
            drawn_ = now;
            unfocus_ = 2;
        }
        if (unfocus_ > 0 && !focusPanel_) {
            --unfocus_;
            ImGui::SetWindowFocus(nullptr);
        }
        if (std::exchange(focusPanel_, false)) {
            unfocus_ = 0;
            if (docked()) {
                ImGui::SetWindowFocus("Panel");
            } else {
                const std::array<const char*, 6> windows{"Asset", "Lights", "Animation", "Device", "Frame time", "CVars"};
                const size_t count = windows.size();
                if (animations_ == 0 && focused_ % count == 2) {
                    ++focused_;
                }
                ImGui::SetWindowFocus(windows[focused_++ % count]);
            }
        }
    }

    // What the mouse or the fingers do on the image.
    void turn(const std::vector<eng::platform::InputEvent>& events, bool uiMouse) {
        using T = eng::platform::InputEvent::Type;
        for (const eng::platform::InputEvent& e : events) {
            if (e.type == T::MouseMove) {
                const auto drag = interact_.mouseMove(e.x, e.y);
                if (right_) {
                    orbit_.pan(e.x - x_, e.y - y_, float(layout_.imageHeight));
                } else if (scene_ && (drag.dx != 0.0f || drag.dy != 0.0f)) {
                    orbit_.rotate(drag.dx / panel_.dpiScale, drag.dy / panel_.dpiScale);
                    moved_ = true;
                }
                x_ = e.x;
                y_ = e.y;
            } else if (e.type == T::MouseLeave) {
                interact_.mouseLeave();
            } else if (e.type == T::MouseButton && e.button == 0) {
                interact_.leftButton(e.down, uiMouse);
                if (!e.down && !moved_ && !uiMouse) {
                    if (lastSeconds_ - lastTap_ < 0.4) { // the second one goes back to the start view
                        fit();
                    }
                    lastTap_ = lastSeconds_;
                }
                moved_ = false;
            } else if (e.type == T::MouseButton && e.button == 1) {
                right_ = e.down && !uiMouse;
                interact_.setPanning(right_);
            } else if (e.type == T::MouseWheel && !uiMouse) {
                orbit_.zoom(e.y);
            }
        }
    }

    void press(const std::vector<eng::platform::InputEvent>& events, bool uiKeys) {
        using T = eng::platform::InputEvent::Type;
        using eng::platform::Key;
        for (const eng::platform::InputEvent& e : events) {
            if (e.type == T::Key && e.key == Key::Shift) {
                shift_ = e.down;
            }
            if (e.type == T::Char && (e.ch == 'n' || e.ch == 'N') && !ImGui::GetIO().WantTextInput) {
                panelOpen_ = focusPanel_ = true;
            }
            if (e.type == T::Key && e.down && e.key == Key::Escape && uiKeys && !ImGui::GetIO().WantTextInput) {
                ImGui::SetWindowFocus(nullptr);
            }
            if (uiKeys) {
                continue;
            }
            if (e.type == T::Char) {
                switch (e.ch) {
                case '+': case '=': orbit_.zoom(1.0f); break;
                case '-': orbit_.zoom(-1.0f); break;
                case 'f': case 'F': fit(); break;
                case ' ': anim_.play(!anim_.playing); break;
                default: break;
                }
            }
            if (e.type != T::Key || !e.down) {
                continue;
            }
            const float x = e.key == Key::Left ? -1.0f : e.key == Key::Right ? 1.0f : 0.0f;
            const float y = e.key == Key::Up ? -1.0f : e.key == Key::Down ? 1.0f : 0.0f;
            if (shift_) {
                const float step = float(layout_.imageHeight) * 0.03f;
                orbit_.pan(x * step, y * step, float(layout_.imageHeight));
            } else {
                orbit_.rotate(x * 12.0f, y * 12.0f);
            }
            if (e.key == Key::PageUp || e.key == Key::PageDown) {
                orbit_.zoom(e.key == Key::PageUp ? 1.0f : -1.0f);
            }
        }
    }

    void autoDetect() { // the button in the section Scalability
        const auto found = renderer_->autoDetectScalability();
        if (!found) {
            ui_.lastAutoDetect = found.error().message;
            return;
        }
        renderer_->settings().setAllScalability(found->level, eng::CVarSource::Console);
        ui_.lastAutoDetect = "level " + std::to_string(found->level) + ": " + found->reason;
    }

    std::unique_ptr<eng::platform::Window> window_;
    std::unique_ptr<eng::Renderer> renderer_; // destroyed before the window
    std::optional<Kept> kept_;
    Model shown_, next_;
    eng::SceneHandle scene_;
    eng::viewer::Orbit orbit_;
    eng::platform::Window::Size size_;
    ImGuiStyle style_;
    eng::viewer::TouchLayout layout_;
    eng::viewer::TouchPanel panel_;
    eng::viewer::TouchRouter router_;
    eng::viewer::DebugUi ui_;
    eng::viewer::Interact interact_;
    eng::viewer::AnimationState anim_;
    eng::viewer::FrameStats stats_;
    nlohmann::json features_ = nlohmann::json::array();
    size_t animations_ = 0, focused_ = 0;
    std::string error_; // why the last model could not be shown
    std::optional<std::array<bool, 2>> styled_;
    std::array<bool, 3> drawn_{};
    int unfocus_ = 0;
    bool docked_ = false, touch_ = false, panelOpen_ = false, focusPanel_ = false;
    bool right_ = false, moved_ = false, shift_ = false;
    float x_ = 0.0f, y_ = 0.0f;
    double lastSeconds_ = 0.0, lastTap_ = -1.0;
    int changed_ = kSettleFrames;
    uint64_t frames_ = 0;
};

std::unique_ptr<App> app;

// 0, or the exit code of the error, whose text webStatusJson() then has.
template <class F>
int guarded(F&& work) {
    try {
        const eng::Result<void> r = app ? work() : eng::Result<void>(std::unexpected(error("webInit was not called")));
        if (r) {
            return 0;
        }
        if (app) {
            app->fail(r.error());
        }
        return r.error().exitCode ? r.error().exitCode : 1;
    } catch (const std::exception& e) {
        if (app) {
            app->fail(error(e.what()));
        }
        return 1;
    }
}

} // namespace

extern "C" {

// Starts the viewer on a canvas ("#canvas"), or starts it again on a new one after the device was lost. `backend`: "webgpu",
// "webgl2", or "auto" for the one of this build.
EMSCRIPTEN_KEEPALIVE int webInit(const char* canvasSelector, const char* backend) {
    std::optional<Kept> kept = app ? app->keep() : std::nullopt;
    app.reset();
    app = std::make_unique<App>(std::move(kept));
    return guarded([&]() -> eng::Result<void> {
        const std::string_view wanted = backend;
        if (wanted != "auto" && wanted != name(App::backend())) {
            return std::unexpected(eng::Error{3, "this program has the backend " + std::string(name(App::backend())) + ", not " + backend});
        }
        return app->init(canvasSelector);
    });
}

// Starts to load a .glb or .gltf file of the memory file system. The frames that follow go on with it and show it; until then
// the old model stays. The files must stay until webStatusJson() names no model in "loading".
EMSCRIPTEN_KEEPALIVE int webOpen(const char* path) {
    return guarded([&] { return app->open(path); });
}

// One turn of the loop, with the time of requestAnimationFrame. 0 = keep going; else the renderer has ended (5: lost device).
EMSCRIPTEN_KEEPALIVE int webFrame(double timeMs) {
    return guarded([&] { return app->frame(timeMs / 1000.0); });
}

// Not a promise: "panel" 0 closed, 1 open, 2 open with the keyboard in it; "docked" 0 | 1; "touch" 1: the
// events of the next frame come from fingers; "fit"; "play" 0 | 1.
EMSCRIPTEN_KEEPALIVE int webCommand(const char* what, double value) {
    int code = 0;
    const int failed = guarded([&]() -> eng::Result<void> {
        code = app->command(what, value);
        return {};
    });
    return failed ? failed : code;
}

// Not a promise. The text is valid until the next call.
EMSCRIPTEN_KEEPALIVE const char* webStatusJson() {
    static std::string text;
    text = app ? app->status().dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) : "{}";
    return text.c_str();
}

} // extern "C"
