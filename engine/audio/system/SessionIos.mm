// The AVAudioSession of iOS (plan F17 Task 12). Only this file touches it, but for what miniaudio reads and for the sample rate and the
// buffer size that it wishes. No iPhone or iPad was used: compiled, not run.
#include "audio/system/Session.h"

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <initializer_list>
#include <mutex>
#include <utility>

namespace eng::audio {
namespace {

ma_result resultOf(NSError* error) {
    switch (error.code) {
    case AVAudioSessionErrorCodeIsBusy:
    case AVAudioSessionErrorCodeCannotInterruptOthers:
    case AVAudioSessionErrorCodeInsufficientPriority: return MA_BUSY; // e.g. a phone call
    default: return MA_ERROR;
    }
}

class IosSession final : public DeviceSession {
public:
    IosSession() {
        @autoreleasepool {
            // The blocks run on threads of the system, perhaps still while this object goes away. They own what they write to.
            const std::shared_ptr<Box> box = box_;
            observe(AVAudioSessionInterruptionNotification, ^(NSNotification* n) {
                const NSUInteger type = [n.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
                box->add({type == AVAudioSessionInterruptionTypeBegan ? Notice::Interrupted : Notice::MayGoOn});
            });
            observe(AVAudioSessionRouteChangeNotification, ^(NSNotification*) {
                box->add({Notice::RouteChanged});
            });
            // Every device of before is dead.
            observe(AVAudioSessionMediaServicesWereResetNotification, ^(NSNotification*) {
                box->add({Notice::Interrupted, Notice::MayGoOn});
            });
            // "There is no guarantee that a begin interruption has a corresponding end interruption" (Apple).
            observe(UIApplicationDidBecomeActiveNotification, ^(NSNotification*) {
                box->add({Notice::MayGoOn});
            });
        }
        setUse(Use::Playback);
    }
    ~IosSession() override {
        @autoreleasepool {
            for (id observer in observers_) {
                [NSNotificationCenter.defaultCenter removeObserver:observer];
            }
        }
    }

    ma_result activate(Use use) override {
        @autoreleasepool {
            NSError* error = nil;
            if (!setCategory(use, &error) || ![AVAudioSession.sharedInstance setActive:YES error:&error]) {
                return resultOf(error);
            }
            return MA_SUCCESS;
        }
    }
    void setUse(Use use) override {
        @autoreleasepool {
            (void)setCategory(use, nullptr); // activate says it when it fails
        }
    }
    void deactivate() override {
        @autoreleasepool {
            [AVAudioSession.sharedInstance setActive:NO
                                         withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation
                                               error:nil];
        }
    }
    std::vector<Notice> take() override {
        const std::lock_guard lock(box_->mutex);
        return std::exchange(box_->notices, {});
    }

private:
    struct Box {
        std::mutex mutex;
        std::vector<Notice> notices;
        void add(std::initializer_list<Notice> list) {
            const std::lock_guard lock(mutex);
            notices.insert(notices.end(), list);
        }
    };

    void observe(NSNotificationName name, void (^call)(NSNotification*)) {
        [observers_ addObject:[NSNotificationCenter.defaultCenter addObserverForName:name object:nil queue:nil usingBlock:call]];
    }
    static bool setCategory(Use use, NSError** error) {
        AVAudioSession* session = AVAudioSession.sharedInstance;
        if (use == Use::Playback) {
            return [session setCategory:AVAudioSessionCategoryPlayback withOptions:0 error:error];
        }
        // Without them the sound would leave headphones without a wire, or go to the earpiece. The microphone of such headphones is
        // left out: the system would switch their sound to the quality of a phone call.
        const AVAudioSessionCategoryOptions options = AVAudioSessionCategoryOptionDefaultToSpeaker |
                                                      AVAudioSessionCategoryOptionAllowBluetoothA2DP |
                                                      AVAudioSessionCategoryOptionAllowAirPlay;
        return [session setCategory:AVAudioSessionCategoryPlayAndRecord withOptions:options error:error];
    }

    const std::shared_ptr<Box> box_ = std::make_shared<Box>();
    NSMutableArray* const observers_ = [NSMutableArray array];
};

} // namespace

std::unique_ptr<DeviceSession> createDeviceSession() {
    return std::make_unique<IosSession>();
}

} // namespace eng::audio
