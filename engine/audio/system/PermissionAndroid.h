#pragma once
// The microphone permission of Android (plan F17 Task 14) without Java: what an answer and its absence mean. PermissionAndroid.cpp
// has the calls of the system; the tests script them, so this runs on every platform.
//
// Android tells only whether the permission is there. "Never asked" and "refused" look the same, so the answer is kept for as long as
// the process lives; of a refusal in an earlier run the system remembers the first one (shouldShowRequestPermissionRationale). After
// a second refusal it shows no question any more and answers at once.
#include "audio/system/Permission.h"

#include <atomic>
#include <memory>
#include <utility>

namespace eng::audio {

class AndroidSystem {
public:
    virtual ~AndroidSystem() = default;
    virtual bool granted() = 0;       // Context.checkSelfPermission
    virtual bool refusedBefore() = 0; // Activity.shouldShowRequestPermissionRationale
    virtual bool ask() = 0;           // Activity.requestPermissions; false = the call failed, no answer will come
};

class AndroidPermission final : public MicrophonePermission {
public:
    explicit AndroidPermission(std::unique_ptr<AndroidSystem> system) : system_(std::move(system)) {
        // A question of an Activity that is gone gets no answer.
        Answer asked = Answer::Asked;
        answer_.compare_exchange_strong(asked, Answer::None);
    }

    MicPermission state() override {
        if (system_->granted()) { // first: the user can also allow it in the settings
            return MicPermission::Granted;
        }
        switch (answer_.load()) {
        case Answer::Asked: return MicPermission::NotAsked; // the user has the question on the screen
        case Answer::Refused: return MicPermission::Denied;
        case Answer::None: break;
        }
        return system_->refusedBefore() ? MicPermission::Denied : MicPermission::NotAsked;
    }
    // Also after a refusal: the system decides whether it asks the user once more.
    void request() override {
        if (answer_ == Answer::Asked || system_->granted()) {
            return;
        }
        answer_ = Answer::Asked; // before the call: the answer may come on another thread
        if (!system_->ask()) {
            answer_ = Answer::Refused;
        }
    }

    static void result(int granted) noexcept { // any thread
        answer_ = granted == 0 ? Answer::Refused : Answer::None;
    }

private:
    enum class Answer { None, Asked, Refused };
    static inline std::atomic<Answer> answer_{Answer::None}; // the Activity knows no Audio
    std::unique_ptr<AndroidSystem> system_;
};

} // namespace eng::audio
