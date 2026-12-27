// The microphone switch of Windows (Settings, Privacy & security, Microphone). It is only read here: Windows shows desktop programs
// no prompt, so there is nothing to request. The host can offer the page ms-settings:privacy-microphone to the user.
#include "audio/system/Permission.h"

#include <objbase.h>
#include <roapi.h>
#include <windows.security.authorization.appcapabilityaccess.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>

#pragma comment(lib, "runtimeobject.lib")

namespace eng::audio {
namespace {

namespace access = ABI::Windows::Security::Authorization::AppCapabilityAccess;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;

class Win32Permission final : public MicrophonePermission {
public:
    Win32Permission() { mta_ = SUCCEEDED(CoIncrementMTAUsage(&cookie_)); } // COM works on the caller's thread, whatever it is
    ~Win32Permission() override {
        capability_.Reset();
        if (mta_) {
            CoDecrementMTAUsage(cookie_);
        }
    }

    MicPermission state() override {
        access::AppCapabilityAccessStatus status{};
        if (!open() || FAILED(capability_->CheckAccess(&status))) {
            return MicPermission::Unknown; // before Windows 10 1903, or not for this program
        }
        switch (status) {
        case access::AppCapabilityAccessStatus_Allowed: return MicPermission::Granted;
        case access::AppCapabilityAccessStatus_DeniedByUser: return MicPermission::Denied;
        case access::AppCapabilityAccessStatus_DeniedBySystem: return MicPermission::Restricted;
        // UserPromptRequired and NotDeclaredByApp speak of packaged programs. NotAsked would be a dead end, since no prompt can
        // follow; with Unknown openCapture tries, and Windows answers.
        default: return MicPermission::Unknown;
        }
    }
    void request() override {}

private:
    bool open() {
        if (!tried_) {
            tried_ = true;
            ComPtr<access::IAppCapabilityStatics> statics;
            const HStringReference name(RuntimeClass_Windows_Security_Authorization_AppCapabilityAccess_AppCapability);
            if (FAILED(RoGetActivationFactory(name.Get(), IID_PPV_ARGS(&statics))) ||
                FAILED(statics->Create(HStringReference(L"microphone").Get(), &capability_))) {
                capability_.Reset();
            }
        }
        return capability_ != nullptr;
    }

    CO_MTA_USAGE_COOKIE cookie_{};
    bool mta_ = false;
    bool tried_ = false;
    ComPtr<access::IAppCapability> capability_;
};

} // namespace

std::unique_ptr<MicrophonePermission> createMicrophonePermission(const AudioDesc&) {
    return std::make_unique<Win32Permission>();
}

} // namespace eng::audio
