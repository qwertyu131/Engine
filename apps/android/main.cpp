// The viewer as an Android app (plan F11 Tasks 7 and 8): one model, touched to turn, move and zoom it. EngineActivity.java adds the
// buttons "Open", for a .glb file of the phone, and "Panel".
//
// One finger turns the model, two move it, a pinch zooms, a double tap goes back to the start view, a tap selects (behaviour
// graph). The panel (apps/viewer/Panels.h, drawTouchPanel) lies beside the image in a window of 600 dp and more, else under it.
// The first start sets the scalability groups to Medium, on a tier 0 device to Low; "Save" keeps what the user chose
// (<files>/settings/Engine.ini).
//
// The data (shader pack, Config/, the model) is in the APK, listed by assets/files.txt
// (scripts/build_apk.py), and copied to the app's own storage at the first start of a version.
//
// Log: tag "engine", everything that the engine writes to stdout / stderr. Lines with "viewer: " are read by
// scripts/ci/android_app.py. Options for tests, as `adb shell setprop debug.eng.viewer "<options>"` before the start:
//   validation     the Vulkan validation layer (the APK or the system must have it)
//   vulkan11       use nothing newer than Vulkan 1.1
//   gles           no Vulkan: as on a device whose driver cannot run the engine
//   targets        log what can be tapped in the panel: "viewer: targets <n>", then "viewer: target <x> <y> <w> <h> <name>" each
#include "BackendChoice.h"
#include "InstallPaths.h"
#include "InteractPanel.h"
#include "Orbit.h"
#include "Panels.h"
#include "TouchLayout.h"
#if ENG_VIEWER_AUDIO
#include "AudioSection.h"
#endif

#include <engine/Renderer.h>
#include <engine/Settings.h>
#include <engine/Window.h>

#include <imgui.h>

#include <android/asset_manager.h>
#include <android/log.h>
#include <android/looper.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;

template <class... Args>
void say(std::format_string<Args...> format, Args&&... args) {
    const std::string line = "viewer: " + std::format(format, std::forward<Args>(args)...);
    __android_log_write(ANDROID_LOG_INFO, "engine", line.c_str());
}

// Android drops what a program writes to stdout and stderr; the engine's log goes there. Once per process.
void sendOutputToLog() {
    static bool done = false;
    int ends[2];
    if (done || pipe(ends) != 0) {
        return;
    }
    done = true;
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    dup2(ends[1], STDOUT_FILENO);
    dup2(ends[1], STDERR_FILENO);
    close(ends[1]);
    std::thread([in = fdopen(ends[0], "r")] {
        char line[1024];
        while (in && std::fgets(line, sizeof line, in)) {
            __android_log_write(ANDROID_LOG_INFO, "engine", line);
        }
    }).detach();
}

struct Options {
    bool validation = false;
    bool vulkan11 = false;
    bool gles = false;
    bool targets = false;
};

Options readOptions() {
    char value[PROP_VALUE_MAX] = {};
    __system_property_get("debug.eng.viewer", value);
    const std::string text = value;
    const auto has = [&](const char* word) { return text.find(word) != std::string::npos; };
    return {has("validation"), has("vulkan11"), has("gles"), has("targets")};
}

eng::Error error(std::string text) { return eng::Error{2, std::move(text)}; }

eng::Result<std::string> readAsset(AAssetManager* assets, const std::string& name) {
    AAsset* a = AAssetManager_open(assets, name.c_str(), AASSET_MODE_STREAMING);
    if (!a) {
        return std::unexpected(error("the APK has no assets/" + name));
    }
    std::string data(static_cast<size_t>(AAsset_getLength64(a)), '\0');
    size_t got = 0;
    for (int n = 1; got < data.size() && n > 0; got += static_cast<size_t>(std::max(n, 0))) {
        n = AAsset_read(a, data.data() + got, data.size() - got);
    }
    AAsset_close(a);
    if (got != data.size()) {
        return std::unexpected(error("cannot read assets/" + name));
    }
    return data;
}

eng::Result<void> writeFile(const fs::path& file, const std::string& data) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::FILE* f = std::fopen(file.c_str(), "wb");
    const bool written = f && std::fwrite(data.data(), 1, data.size(), f) == data.size();
    if ((f && std::fclose(f) != 0) || !written) {
        return std::unexpected(error("cannot write " + file.string()));
    }
    return {};
}

struct Data {
    fs::path root;
    std::vector<std::string> files; // relative to root, as in files.txt
};

// files.txt: a line that names the content (it changes with every file), then one path per line. It is written last, so a copy
// that was cut short is made again.
eng::Result<Data> unpackData(android_app* app) {
    AAssetManager* assets = app->activity->assetManager;
    auto list = readAsset(assets, "files.txt");
    if (!list) {
        return std::unexpected(list.error());
    }
    Data data{fs::path(app->activity->internalDataPath) / "data", {}};
    size_t at = list->find('\n');
    while (at != std::string::npos && at + 1 < list->size()) {
        const size_t end = list->find('\n', at + 1);
        data.files.push_back(list->substr(at + 1, end - at - 1));
        at = end;
    }
    std::error_code ec;
    std::string have;
    if (std::FILE* f = std::fopen((data.root / "files.txt").c_str(), "rb")) {
        have.resize(list->size() + 1);
        have.resize(std::fread(have.data(), 1, have.size(), f));
        std::fclose(f);
    }
    if (have == *list) {
        say("data is up to date");
        return data;
    }
    fs::remove_all(data.root, ec);
    for (const std::string& name : data.files) {
        auto content = readAsset(assets, name);
        if (!content) {
            return std::unexpected(content.error());
        }
        if (auto r = writeFile(data.root / name, *content); !r) {
            return std::unexpected(r.error());
        }
    }
    if (auto r = writeFile(data.root / "files.txt", *list); !r) {
        return std::unexpected(r.error());
    }
    say("copied {} files", data.files.size());
    return data;
}

// A file from EngineActivity.opened(), on its way from Java's thread to the app's. Only the newest counts.
struct OpenedFile {
    fs::path path; // a copy in the cache directory; whoever takes it deletes it
    std::string name;
};
std::mutex javaMutex; // guards what follows
std::optional<OpenedFile> openedFile;
eng::viewer::Insets javaInsets;
bool panelToggled = false;
ALooper* javaLooper = nullptr; // of the thread to wake

void wakeApp() { // with javaMutex
    if (javaLooper) {
        ALooper_wake(javaLooper);
    }
}

void removeFile(const fs::path& file) {
    std::error_code ec;
    fs::remove(file, ec);
}

// EngineActivity.message(text): a note that the user sees.
void showMessage(const ANativeActivity* activity, const std::string& text) {
    JNIEnv* env = nullptr;
    if (activity->vm->AttachCurrentThread(&env, nullptr) != JNI_OK) {
        return;
    }
    // NewStringUTF takes no arbitrary bytes; the text can hold a file name.
    const auto size = static_cast<jsize>(text.size());
    jbyteArray bytes = env->NewByteArray(size);
    jclass type = env->GetObjectClass(activity->clazz);
    jclass stringType = env->FindClass("java/lang/String");
    jstring charset = env->NewStringUTF("UTF-8");
    if (bytes && type && stringType && charset) {
        env->SetByteArrayRegion(bytes, 0, size, reinterpret_cast<const jbyte*>(text.data()));
        jobject string = env->NewObject(stringType, env->GetMethodID(stringType, "<init>", "([BLjava/lang/String;)V"), bytes, charset);
        jmethodID message = env->GetMethodID(type, "message", "(Ljava/lang/String;)V");
        if (string && message) {
            env->CallVoidMethod(activity->clazz, message, string);
        }
    }
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
    activity->vm->DetachCurrentThread(); // frees the local references too
}

class App {
public:
    explicit App(android_app* app) : app_(app) {
        const std::lock_guard lock(javaMutex);
        javaLooper = app->looper;
    }
    ~App() {
        const std::lock_guard lock(javaMutex);
        javaLooper = nullptr;
    }

    // Until the activity ends (nothing) or something fails.
    eng::Result<void> run() {
        options_ = readOptions();
        auto data = unpackData(app_);
        if (!data) {
            return std::unexpected(data.error());
        }
#if ENG_VIEWER_AUDIO
        eng::audio::registerCVars(); // before the ini files
#endif
        eng::Settings settings;
        eng::app::useBuiltinEnvironment(settings, data->root / "assets");
        eng::ConfigPaths config;
        config.configDir = data->root / "Config";
        config.platform = "Android";
        config.userDir = fs::path(app_->activity->internalDataPath) / "settings";
        ui_.userDir = config.userDir;
        std::error_code ec;
        const bool firstStart = !fs::exists(config.userDir / "Engine.ini", ec);
        if (auto r = settings.loadConfig(config); !r) {
            return std::unexpected(r.error());
        }

        eng::platform::WindowDesc wd;
        wd.nativeApp = app_;
        wd.onWindowLost = [this] { letGo(); };
        auto window = eng::platform::Window::create(wd);
        if (!window) {
            return std::unexpected(window.error());
        }
        window_ = std::move(*window);

        size_ = window_->size();
        eng::RendererDesc rd;
        rd.validation = options_.validation;
        rd.gpuValidation = false;
        rd.debugUi = true;
        rd.vulkanVersionCap = options_.vulkan11 ? 11 : 0;
        rd.window = eng::nativeWindowOf(*window_);
        rd.width = size_.width;
        rd.height = size_.height;
        rd.shaderDir = data->root / "shaders";
        rd.assetDir = data->root / "assets";
        auto chosen = eng::viewer::chooseBackend<std::unique_ptr<eng::Renderer>>(
            eng::Renderer::compiledBackends(), [&](eng::rhi::Backend b) -> eng::Result<std::unique_ptr<eng::Renderer>> {
                if (b == eng::rhi::Backend::Vulkan && options_.gles) {
                    return std::unexpected(eng::Error{eng::rhi::kExitNoBackend, "left out by the option gles"});
                }
                rd.backend = b;
                return eng::Renderer::create(rd);
            });
        if (!chosen) {
            return std::unexpected(chosen.error());
        }
        renderer_ = std::move(chosen->value);
        ui_.backendError = chosen->notice;
        attached_ = true;
        say("window {}x{}, {}, {}", size_.width, size_.height, eng::rhi::toString(chosen->backend), renderer_->caps().adapterName);
        if (!chosen->notice.empty()) {
            say("backend: {}", chosen->notice);
        }
        if (firstStart) {
            const int level = renderer_->caps().tier == 0 ? 0 : 1;
            settings.setAllScalability(level, eng::CVarSource::UserIni);
            const auto saved = settings.saveUserConfig(config.userDir);
            say("first start: scalability {}{}", level == 0 ? "Low" : "Medium", saved ? "" : ", not saved: " + saved.error().message);
        }

        for (const std::string& name : data->files) {
            if (name.starts_with("models/") && (name.ends_with(".glb") || name.ends_with(".gltf"))) {
                ownModel_ = data->root / name;
                break;
            }
        }
#if ENG_VIEWER_AUDIO
        audio_.init({app_->activity->vm, app_->activity->clazz}, fs::path(app_->activity->internalDataPath).parent_path() / "cache");
        ui_.audioTab = [this](eng::Renderer&, eng::SceneHandle) { audio_.draw(panel_); };
#endif
        if (auto r = loadOwnModel(); !r) {
            return r;
        }
        auto result = loop();
        const eng::Result<void> finished = renderer_->finish();
        say("closed, validation messages: {}", renderer_->validationErrorCount());
        return result ? finished : result;
    }

private:
    using Clock = std::chrono::steady_clock;

    void letGo() {
        if (renderer_ && attached_) {
            (void)renderer_->setWindow({}, 0, 0);
            attached_ = false;
            say("window released, validation messages: {}", renderer_->validationErrorCount());
        }
    }

    // The window that the system gave back, or its new size.
    eng::Result<void> followWindow() {
        const eng::platform::Window::Size now = window_->size();
        if (!attached_) {
            if (auto r = renderer_->setWindow(eng::nativeWindowOf(*window_), now.width, now.height); !r) {
                return r;
            }
            attached_ = true;
            changed_ = kSettleFrames;
            say("window back, {}x{}", now.width, now.height);
        } else if (now != size_) {
            renderer_->resize(now.width, now.height);
            changed_ = kSettleFrames;
            say("window resized to {}x{}", now.width, now.height);
        }
        size_ = now;
        return {};
    }

    // Panel and image for the size of the window, its insets and what the button "Panel" asked for.
    void arrange() {
        const float dpi = window_->dpiScale();
        if (dpi != panel_.dpiScale || !styled_) {
            styled_ = true;
            panel_.dpiScale = dpi;
            eng::viewer::setTouchStyle(dpi);
            changed_ = kSettleFrames;
        }
        {
            const std::lock_guard lock(javaMutex);
            if (std::exchange(panelToggled, false)) {
                panelOpen_ = !panelOpen_;
                changed_ = kSettleFrames;
            }
            if (!(javaInsets == panel_.insets)) {
                panel_.insets = javaInsets;
                changed_ = kSettleFrames;
            }
        }
        const eng::viewer::TouchLayout old = std::exchange(
            layout_, eng::viewer::touchLayout(size_.width, size_.height, dpi, panel_.insets, panelOpen_));
        if (old.imageWidth == layout_.imageWidth && old.imageHeight == layout_.imageHeight && old.open == layout_.open) {
            return;
        }
        renderer_->setImageSize(layout_.imageWidth, layout_.imageHeight);
        changed_ = kSettleFrames;
        say("panel {}, image {}x{} of {}x{}", !layout_.open ? "closed" : layout_.beside ? "beside" : "below", layout_.imageWidth,
            layout_.imageHeight, size_.width, size_.height);
        if (scene_) { // the fit of the new shape, the user's angle and zoom
            const eng::viewer::Orbit before = orbit_;
            orbit_.reset(renderer_->fitCamera(scene_, aspect()));
            orbit_.yaw = before.yaw;
            orbit_.pitch = before.pitch;
            orbit_.target = before.target;
            orbit_.distance = orbit_.fitDistance * (before.distance / before.fitDistance);
        }
    }

    float aspect() const { return layout_.imageHeight ? float(layout_.imageWidth) / float(layout_.imageHeight) : 1.0f; }

    eng::Result<void> loadOwnModel() {
        if (ownModel_.empty()) {
            return std::unexpected(error("the APK has no model"));
        }
        auto asset = renderer_->loadAssetAsync(ownModel_);
        if (!asset) {
            return std::unexpected(asset.error());
        }
        next_ = *asset;
        ui_.loading = nextName_ = ownModel_.filename().string();
        return {};
    }

    // Starts to load a file that the user has chosen; a load that is still running is dropped.
    eng::Result<void> takeOpenedFile() {
        std::optional<OpenedFile> file;
        {
            const std::lock_guard lock(javaMutex);
            file.swap(openedFile);
        }
        if (!file) {
            return {};
        }
        dropNext();
        nextName_ = file->name;
        nextFile_ = file->path;
        auto asset = renderer_->loadAssetAsync(file->path);
        if (!asset) {
            return refuse(asset.error());
        }
        next_ = *asset;
        ui_.loading = nextName_;
        return {};
    }

    void dropNext() {
        if (next_) {
            renderer_->releaseAsset(next_);
            next_ = {};
        }
        ui_.loading.clear();
        if (!nextFile_.empty()) {
            removeFile(nextFile_);
            nextFile_.clear();
        }
    }

    // The file cannot be shown: the user hears why and keeps the model that is there, or gets the APK's.
    eng::Result<void> refuse(const eng::Error& why) {
        say("cannot open {}: {}", nextName_, why.message);
        panel_.notice = "Cannot open " + nextName_ + ": " + why.message;
        showMessage(app_->activity, panel_.notice);
        dropNext();
        changed_ = kSettleFrames;
        return scene_ ? eng::Result<void>{} : loadOwnModel();
    }

    // The next model, once it is loaded, takes the place of the one that is shown. An error: the APK's own model is broken.
    eng::Result<void> showNextWhenLoaded() {
        const eng::AssetStatus status = renderer_->assetStatus(next_);
        if (status.state == eng::AssetState::Loading) {
            return {};
        }
        eng::Result<eng::SceneHandle> scene = std::unexpected(status.error.value_or(error("the model cannot be loaded")));
        if (status.state == eng::AssetState::Ready) {
            scene = renderer_->instantiate(next_); // makes it the active scene
        }
        if (!scene) {
            if (nextFile_.empty()) {
                return std::unexpected(scene.error());
            }
            renderer_->setActiveScene(scene_);
            return refuse(scene.error());
        }
        if (asset_) {
            renderer_->releaseAsset(asset_);
        }
        asset_ = std::exchange(next_, {});
        scene_ = *scene;
        anim_.layers.clear(); // indices of the old model
        anim_.clock = 0.0;
        anim_.play(true);
        interact_.setScene(*renderer_, scene_, nextFile_.empty() ? ownModel_ : nextFile_, true);
        dropNext(); // the file: the asset holds all of it
        panel_.model = nextName_;
        panel_.notice.clear();
        say("loaded {}", nextName_);
        orbit_.reset(renderer_->fitCamera(scene_, aspect()));
        changed_ = kSettleFrames;
        return {};
    }

    // What the fingers do on the image.
    void turn(const std::vector<eng::platform::InputEvent>& events) {
        using T = eng::platform::InputEvent::Type;
        for (const eng::platform::InputEvent& e : events) {
            if (e.type == T::MouseMove) {
                const auto drag = interact_.mouseMove(e.x, e.y);
                if (right_) {
                    orbit_.pan(e.x - x_, e.y - y_, float(layout_.imageHeight));
                } else if (drag.dx != 0.0f || drag.dy != 0.0f) {
                    orbit_.rotate(drag.dx, drag.dy);
                    moved_ = true;
                }
                x_ = e.x;
                y_ = e.y;
            } else if (e.type == T::MouseLeave) {
                interact_.mouseLeave();
            } else if (e.type == T::MouseButton && e.button == 0) {
                interact_.leftButton(e.down, false);
                if (!e.down && !moved_) {
                    const auto now = Clock::now(); // a tap; the second one within 0.4 s goes back to the start view
                    if (now - lastTap_ < std::chrono::milliseconds(400)) {
                        orbit_.reset(renderer_->fitCamera(scene_, aspect()));
                    }
                    lastTap_ = now;
                }
                moved_ = false;
            } else if (e.type == T::MouseButton && e.button == 1) {
                right_ = e.down;
                interact_.setPanning(right_);
            } else if (e.type == T::MouseWheel) {
                orbit_.zoom(e.y);
            }
        }
    }

    // The sound, in every round of the loop: also without a window, when the activity is not in front.
    void hear() {
#if ENG_VIEWER_AUDIO
        const auto now = Clock::now();
        const double seconds = std::chrono::duration<double>(now - heard_).count();
        heard_ = now;
        if (audio_.update(orbit_.camera(), seconds, app_->activityState == APP_CMD_RESUME)) {
            changed_ = kSettleFrames;
        }
#endif
    }

    // A picture that stays as it is.
    bool still() {
#if ENG_VIEWER_AUDIO
        if (audio_.busy()) { // a level on the screen, and a listener that the finger moves
            return false;
        }
#endif
        return scene_ && !next_ && !animated() && changed_ <= 0;
    }

    // The model moves by itself.
    bool animated() { return scene_ && (interact_.running() || (anim_.playing && !renderer_->animations(scene_).empty())); }

    void autoDetect() { // the button in the section Scalability
        const auto found = renderer_->autoDetectScalability();
        if (!found) {
            ui_.lastAutoDetect = found.error().message;
            return;
        }
        renderer_->settings().setAllScalability(found->level, eng::CVarSource::Console);
        ui_.lastAutoDetect = std::format("level {}, {:.3f} ms: {}", found->level, found->gpuMsPerFrame, found->reason);
        say("auto detect: {}", ui_.lastAutoDetect);
    }

    void logTargets() {
        if (options_.targets && panel_.targets != loggedTargets_) {
            loggedTargets_ = panel_.targets;
            say("targets {}", loggedTargets_.size());
            for (const eng::viewer::TouchTarget& t : loggedTargets_) {
                say("target {:.0f} {:.0f} {:.0f} {:.0f} {}", t.x, t.y, t.width, t.height, t.name);
            }
        }
    }

    eng::Result<void> loop() {
        auto last = Clock::now();
        bool first = true;
        for (;;) {
            // Nothing to draw: no window, or a still picture that is on the screen.
            if (!attached_ || still()) {
                window_->waitEvents(1000);
                last = Clock::now();
            } else {
                window_->pollEvents();
            }
            if (window_->shouldClose()) {
                return {};
            }
            hear();
            if (window_->minimized()) {
                continue;
            }
            if (auto r = followWindow(); !r) {
                return r;
            }
            arrange();
            if (auto r = takeOpenedFile(); !r) {
                return r;
            }
            const auto events = window_->takeEvents();
            changed_ = events.empty() ? changed_ : kSettleFrames;
            if (still()) {
                continue;
            }
            const bool listOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
            const eng::viewer::TouchEvents touch =
                router_.feed(events, layout_, listOpen, 5.0f * ImGui::GetStyle().FontSizeBase * panel_.dpiScale);
            if (scene_) {
                turn(touch.image);
            }
            if (std::exchange(ui_.autoDetectRequested, false)) { // draws frames of its own
                autoDetect();
                last = Clock::now();
            }
            const auto now = Clock::now();
            const float dt = std::chrono::duration<float>(now - last).count();
            last = now;
            stats_.push(dt * 1000.0f);
            renderer_->beginUi(dt, panel_.dpiScale, touch.panel);
            if (scene_) {
                renderer_->setCamera(orbit_.camera());
            }
            anim_.graphRuns = interact_.running();
            eng::viewer::drawTouchPanel(*renderer_, asset_, scene_, stats_, ui_, interact_, anim_, layout_, panel_);
#if ENG_VIEWER_AUDIO
            audio_.drawMark(panel_.insets, panel_.dpiScale);
#endif
            logTargets();
            if (scene_) {
                anim_.clock += animated() ? dt : 0.0f;
                renderer_->setTime(anim_.clock);
                if (!interact_.running() && (!anim_.layers.empty() || !renderer_->animationLayers(scene_).empty())) {
                    if (auto r = renderer_->setAnimationLayers(scene_, anim_.layersAtClock()); !r) {
                        say("layers: {}", r.error().message);
                        anim_.layers.clear();
                    }
                }
                interact_.tick(*renderer_, scene_, anim_.clock, {layout_.imageWidth, layout_.imageHeight}, false);
            }
            if (auto r = renderer_->renderFrame(); !r) {
                return r;
            }
            --changed_;
            if (scene_ && first) {
                first = false;
                say("first frame presented, validation messages: {}", renderer_->validationErrorCount());
            }
            if (next_) {
                if (auto r = showNextWhenLoaded(); !r) {
                    return r;
                }
            }
        }
    }

    static constexpr int kSettleFrames = 30; // after a change, for effects that use earlier frames

    android_app* app_;
    std::unique_ptr<eng::platform::Window> window_;
    std::unique_ptr<eng::Renderer> renderer_; // destroyed before the window
    eng::AssetHandle asset_, next_; // shown, and still loading
    fs::path ownModel_; // the one in the APK
    std::string nextName_;
    fs::path nextFile_; // the copy to delete; empty for the APK's model
    eng::SceneHandle scene_;
    eng::viewer::Orbit orbit_;
    eng::platform::Window::Size size_;
    Options options_;
    eng::viewer::TouchLayout layout_;
    eng::viewer::TouchPanel panel_;
    eng::viewer::TouchRouter router_;
    eng::viewer::DebugUi ui_;
    eng::viewer::Interact interact_;
    eng::viewer::AnimationState anim_;
    eng::viewer::FrameStats stats_;
#if ENG_VIEWER_AUDIO
    eng::viewer::AudioSection audio_;
    Clock::time_point heard_ = Clock::now();
#endif
    std::vector<eng::viewer::TouchTarget> loggedTargets_;
    bool attached_ = false, panelOpen_ = false, styled_ = false;
    bool right_ = false, moved_ = false;
    float x_ = 0.0f, y_ = 0.0f;
    int changed_ = 0;
    Clock::time_point lastTap_{};
};

} // namespace

extern "C" JNIEXPORT void JNICALL Java_eng_viewer_EngineActivity_opened(JNIEnv* env, jclass, jstring path, jstring name) {
    const auto text = [env](jstring s) { // Java's modified UTF-8 is enough: a name for the log and a message, a path of our own
        const char* chars = env->GetStringUTFChars(s, nullptr);
        std::string out = chars ? chars : "";
        env->ReleaseStringUTFChars(s, chars);
        return out;
    };
    OpenedFile file{text(path), text(name)};
    const std::lock_guard lock(javaMutex);
    if (openedFile) {
        removeFile(openedFile->path);
    }
    openedFile = std::move(file);
    wakeApp();
}

extern "C" JNIEXPORT void JNICALL Java_eng_viewer_EngineActivity_togglePanel(JNIEnv*, jclass) {
    const std::lock_guard lock(javaMutex);
    panelToggled = !panelToggled;
    wakeApp();
}

extern "C" JNIEXPORT void JNICALL Java_eng_viewer_EngineActivity_insets(JNIEnv*, jclass, jint left, jint top, jint right, jint bottom,
                                                                       jint buttons) {
    const std::lock_guard lock(javaMutex);
    javaInsets = {float(left), float(top), float(right), float(bottom), float(buttons)};
    wakeApp();
}

extern "C" JNIEXPORT void JNICALL Java_eng_viewer_EngineActivity_microphoneAnswer(JNIEnv*, jclass, jint granted) {
#if ENG_VIEWER_AUDIO
    engAudioPermissionResult(granted);
    const std::lock_guard lock(javaMutex);
    wakeApp();
#else
    (void)granted; // nobody asks
#endif
}

void android_main(android_app* app) {
    sendOutputToLog();
    const auto poll = [app](int timeoutMs) {
        android_poll_source* source = nullptr;
        if (ALooper_pollOnce(timeoutMs, nullptr, nullptr, reinterpret_cast<void**>(&source)) >= 0 && source) {
            source->process(app, source);
        }
    };
    // Android can start a new activity in this process before it ends the old one, whose thread still uses the settings and the
    // copied data. The events must go on meanwhile: the system waits for some of them.
    static std::atomic<bool> busy{false};
    while (busy.exchange(true)) {
        if (app->destroyRequested) {
            return;
        }
        poll(20);
    }
    const eng::Result<void> result = App(app).run();
    busy = false;
    if (!result) {
        const std::string line = "viewer: failed (" + std::to_string(result.error().exitCode) + "): " + result.error().message;
        __android_log_write(ANDROID_LOG_ERROR, "engine", line.c_str());
        ANativeActivity_finish(app->activity);
    }
    // The system waits for this thread's answers until the activity is gone.
    while (!app->destroyRequested) {
        poll(-1);
    }
}
