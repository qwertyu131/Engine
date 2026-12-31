// platform::Window over the android_app of the NDK's native_app_glue (plan F11 Task 7). The glue runs android_main on a thread of
// its own; every call here comes from that thread. The program that has android_main compiles the glue's source file.
#include <engine/Window.h>

#include "platform/android/TouchInput.h"

#include <android/configuration.h>
#include <android/input.h>
#include <android/looper.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <jni.h>

#include <algorithm>
#include <utility>

namespace eng::platform {

namespace {

// activity.getResources().getConfiguration().densityDpi, 0 when Java does not tell.
int32_t javaDensity(const ANativeActivity* activity) {
    JNIEnv* env = nullptr;
    const bool attached = activity->vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK;
    if (!attached && activity->vm->AttachCurrentThread(&env, nullptr) != JNI_OK) {
        return 0;
    }
    int32_t dpi = 0;
    if (env->PushLocalFrame(8) == JNI_OK) {
        const auto get = [env](jobject from, const char* method, const char* signature) -> jobject {
            const jmethodID id = from ? env->GetMethodID(env->GetObjectClass(from), method, signature) : nullptr;
            return id ? env->CallObjectMethod(from, id) : nullptr;
        };
        const jobject resources = get(activity->clazz, "getResources", "()Landroid/content/res/Resources;");
        const jobject config = get(resources, "getConfiguration", "()Landroid/content/res/Configuration;");
        if (const jfieldID field = config ? env->GetFieldID(env->GetObjectClass(config), "densityDpi", "I") : nullptr) {
            dpi = env->GetIntField(config, field);
        }
        env->PopLocalFrame(nullptr);
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }
    if (!attached) {
        activity->vm->DetachCurrentThread();
    }
    return dpi;
}

// android_app::config comes from the asset manager that the activity had at its start. After a change of the density the system
// can give the activity another one, and that configuration keeps the old density; so Java is asked first.
float densityScale(const android_app* app) {
    int32_t dpi = javaDensity(app->activity);
    if (dpi <= 0 && app->config) {
        dpi = AConfiguration_getDensity(app->config);
    }
    return dpi > 0 && dpi < ACONFIGURATION_DENSITY_ANY ? float(dpi) / float(ACONFIGURATION_DENSITY_MEDIUM) : 1.0f;
}

constexpr float kSlopDp = 8.0f; // of the system

class AndroidWindow final : public Window {
public:
    AndroidWindow(android_app* app, std::function<void()> onLost)
        : app_(app), onLost_(std::move(onLost)), dpiScale_(densityScale(app)), touch_(kSlopDp * dpiScale_) {
        app_->userData = this;
        app_->onAppCmd = [](android_app* a, int32_t cmd) { static_cast<AndroidWindow*>(a->userData)->command(cmd); };
        app_->onInputEvent = [](android_app* a, AInputEvent* e) { return static_cast<AndroidWindow*>(a->userData)->input(e); };
    }
    ~AndroidWindow() override {
        app_->onAppCmd = nullptr;
        app_->onInputEvent = nullptr;
        app_->userData = nullptr;
    }

    void* nativeHandle() const override { return losing_ ? nullptr : app_->window; }
    void pollEvents() override { process(0); }
    void waitEvents(uint32_t timeoutMs) override { process(static_cast<int>(std::min(timeoutMs, 3600000u))); }
    Size size() const override {
        auto* w = static_cast<ANativeWindow*>(nativeHandle());
        if (!w) {
            return {};
        }
        return {static_cast<uint32_t>(std::max(0, ANativeWindow_getWidth(w))),
                static_cast<uint32_t>(std::max(0, ANativeWindow_getHeight(w)))};
    }
    Position position() const override { return {}; }
    bool minimized() const override { return nativeHandle() == nullptr; }
    bool shouldClose() const override { return app_->destroyRequested != 0; }
    float dpiScale() const override { return dpiScale_; }
    std::vector<InputEvent> takeEvents() override { return std::exchange(events_, {}); }
    std::vector<std::string> takeDroppedFiles() override { return {}; }

    // The system decides about the window.
    void setClientSize(uint32_t, uint32_t) override {}
    void minimize() override {}
    void restore() override {}

    rhi::WindowSystem windowSystem() const override { return rhi::WindowSystem::AndroidNative; }
    void* nativeDisplay() const override { return nullptr; }

    // Waits at most timeoutMs (-1: for ever) for the first event, then handles all that are there.
    void process(int timeoutMs) {
        for (;;) {
            android_poll_source* source = nullptr;
            const int ident = ALooper_pollOnce(timeoutMs, nullptr, nullptr, reinterpret_cast<void**>(&source));
            if (ident < 0 && ident != ALOOPER_POLL_CALLBACK) {
                return; // timeout, wake or error
            }
            if (source) {
                source->process(app_, source);
            }
            timeoutMs = 0;
        }
    }

private:
    void command(int32_t cmd) {
        switch (cmd) {
        case APP_CMD_INIT_WINDOW: losing_ = false; break;
        case APP_CMD_TERM_WINDOW: // the system waits for the end of this call before it takes the window
            losing_ = true;
            append(touch_.cancel());
            if (onLost_) {
                onLost_();
            }
            break;
        case APP_CMD_CONFIG_CHANGED: // another screen, or the user's choice of the size of all things
            if (const float scale = densityScale(app_); scale != dpiScale_) {
                append(touch_.cancel());
                dpiScale_ = scale;
                touch_ = TouchInput(kSlopDp * scale);
            }
            break;
        case APP_CMD_GAINED_FOCUS: focus(true); break;
        case APP_CMD_LOST_FOCUS:
            append(touch_.cancel());
            focus(false);
            break;
        default: break;
        }
    }

    int32_t input(const AInputEvent* event) {
        if (AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION || (AInputEvent_getSource(event) & AINPUT_SOURCE_CLASS_POINTER) == 0) {
            return 0; // the back key: the system's own behaviour
        }
        const int32_t action = AMotionEvent_getAction(event), what = action & AMOTION_EVENT_ACTION_MASK;
        if (what == AMOTION_EVENT_ACTION_CANCEL) {
            append(touch_.cancel());
            return 1;
        }
        if (what != AMOTION_EVENT_ACTION_DOWN && what != AMOTION_EVENT_ACTION_POINTER_DOWN && what != AMOTION_EVENT_ACTION_MOVE &&
            what != AMOTION_EVENT_ACTION_POINTER_UP && what != AMOTION_EVENT_ACTION_UP) {
            return 0;
        }
        const auto changed = static_cast<size_t>((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
        const bool up = what == AMOTION_EVENT_ACTION_UP || what == AMOTION_EVENT_ACTION_POINTER_UP;
        std::vector<Touch> touches;
        for (size_t i = 0; i < AMotionEvent_getPointerCount(event); ++i) {
            if (!up || i != changed) { // the event still lists the finger that has gone
                touches.push_back({AMotionEvent_getPointerId(event, i), AMotionEvent_getX(event, i), AMotionEvent_getY(event, i)});
            }
        }
        append(touch_.feed(touches, double(AMotionEvent_getEventTime(event)) * 1e-9));
        return 1;
    }

    void focus(bool gained) {
        InputEvent e;
        e.type = InputEvent::Type::Focus;
        e.down = gained;
        events_.push_back(e);
    }
    void append(std::vector<InputEvent> more) { events_.insert(events_.end(), more.begin(), more.end()); }

    android_app* app_;
    std::function<void()> onLost_;
    float dpiScale_;
    TouchInput touch_;
    std::vector<InputEvent> events_;
    bool losing_ = false; // from TERM_WINDOW on; the glue clears android_app::window only after the command
};

} // namespace

rhi::Result<std::unique_ptr<Window>> Window::create(const WindowDesc& desc) {
    const rhi::WindowSystem system = desc.system.value_or(rhi::WindowSystem::Default);
    if (system != rhi::WindowSystem::Default && system != rhi::WindowSystem::AndroidNative) {
        return std::unexpected(
            rhi::Error{2, std::string("window: the window system must be android on Android, got ") + rhi::toString(system)});
    }
    auto* app = static_cast<android_app*>(desc.nativeApp);
    if (!app) {
        return std::unexpected(rhi::Error{2, "window: WindowDesc::nativeApp must be the android_app"});
    }
    auto window = std::make_unique<AndroidWindow>(app, desc.onWindowLost);
    while (!window->nativeHandle()) {
        if (window->shouldClose()) {
            return std::unexpected(rhi::Error{2, "window: the activity ended before it had a window"});
        }
        window->process(-1);
    }
    return window;
}

} // namespace eng::platform
