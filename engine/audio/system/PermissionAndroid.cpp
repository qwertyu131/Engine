// The microphone permission of Android (plan F17 Task 14) through JNI. It is a question of the app's Activity: a program without one (adb shell) has
// no state to read, so openCapture tries and AAudio answers.
#include "audio/system/PermissionAndroid.h"

#include "core/Log.h"

#include <engine/audio/Android.h>

#include <jni.h>

namespace eng::audio {
namespace {

constexpr const char* kPermission = "android.permission.RECORD_AUDIO";
constexpr jint kRequestCode = 0xA0D; // EngineActivity and others tell the answers apart by the name of the permission

// The calling thread as a Java thread, and room for the local references of one call.
class Env {
public:
    explicit Env(JavaVM* vm) : vm_(vm) {
        if (vm->GetEnv(reinterpret_cast<void**>(&env_), JNI_VERSION_1_6) == JNI_EDETACHED) {
            attached_ = vm->AttachCurrentThread(&env_, nullptr) == JNI_OK;
            env_ = attached_ ? env_ : nullptr;
        }
        if (env_ && env_->PushLocalFrame(8) != JNI_OK) {
            failed();
            leave();
        }
    }
    ~Env() {
        if (env_) {
            env_->PopLocalFrame(nullptr);
            leave();
        }
    }
    Env(const Env&) = delete;
    Env& operator=(const Env&) = delete;
    explicit operator bool() const { return env_ != nullptr; }
    JNIEnv* operator->() const { return env_; }

    bool failed() { // after a call; the exception goes to Android's log
        if (!env_->ExceptionCheck()) {
            return false;
        }
        env_->ExceptionDescribe();
        env_->ExceptionClear();
        return true;
    }

private:
    void leave() {
        if (attached_) {
            vm_->DetachCurrentThread();
        }
        env_ = nullptr;
    }
    JavaVM* vm_;
    JNIEnv* env_ = nullptr;
    bool attached_ = false;
};

class JavaActivity final : public AndroidSystem {
public:
    explicit JavaActivity(const AndroidContext& context) : vm_(static_cast<JavaVM*>(context.javaVm)) {
        if (Env env(vm_); env) {
            activity_ = env->NewGlobalRef(static_cast<jobject>(context.activity));
        }
    }
    ~JavaActivity() override {
        if (Env env(vm_); env && activity_) {
            env->DeleteGlobalRef(activity_);
        }
    }
    JavaActivity(const JavaActivity&) = delete;
    JavaActivity& operator=(const JavaActivity&) = delete;

    bool granted() override {
        Env env(vm_);
        const jmethodID method = find(env, "checkSelfPermission", "(Ljava/lang/String;)I");
        const jstring name = method ? env->NewStringUTF(kPermission) : nullptr;
        if (!name) {
            return false;
        }
        const jint answer = env->CallIntMethod(activity_, method, name);
        return !env.failed() && answer == 0; // PackageManager.PERMISSION_GRANTED
    }
    bool refusedBefore() override {
        Env env(vm_);
        const jmethodID method = find(env, "shouldShowRequestPermissionRationale", "(Ljava/lang/String;)Z");
        const jstring name = method ? env->NewStringUTF(kPermission) : nullptr;
        if (!name) {
            return false;
        }
        const jboolean answer = env->CallBooleanMethod(activity_, method, name);
        return !env.failed() && answer == JNI_TRUE;
    }
    bool ask() override {
        Env env(vm_);
        const jmethodID method = find(env, "requestPermissions", "([Ljava/lang/String;I)V");
        const jclass string = method ? env->FindClass("java/lang/String") : nullptr;
        const jstring name = string ? env->NewStringUTF(kPermission) : nullptr;
        const jobjectArray names = name ? env->NewObjectArray(1, string, name) : nullptr;
        if (!names) {
            ENG_LOG_WARN("microphone: the Activity cannot ask for the permission");
            return false;
        }
        env->CallVoidMethod(activity_, method, names, kRequestCode);
        return !env.failed();
    }

private:
    jmethodID find(Env& env, const char* name, const char* signature) {
        if (!env || !activity_) {
            return nullptr;
        }
        const jmethodID method = env->GetMethodID(env->GetObjectClass(activity_), name, signature);
        return env.failed() ? nullptr : method;
    }

    JavaVM* vm_;
    jobject activity_ = nullptr;
};

class NoActivity final : public MicrophonePermission {
public:
    MicPermission state() override { return MicPermission::Unknown; }
    void request() override {}
};

} // namespace

std::unique_ptr<MicrophonePermission> createMicrophonePermission(const AudioDesc& desc) {
    const auto* context = static_cast<const AndroidContext*>(desc.nativeContext);
    if (!context || !context->javaVm || !context->activity) {
        return std::make_unique<NoActivity>();
    }
    return std::make_unique<AndroidPermission>(std::make_unique<JavaActivity>(*context));
}

} // namespace eng::audio

extern "C" void engAudioPermissionResult(int granted) {
    eng::audio::AndroidPermission::result(granted);
}
