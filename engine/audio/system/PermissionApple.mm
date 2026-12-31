// The microphone permission of macOS and iOS (plan F17 Task 12). AVAudioApplication needs macOS 14 or iOS 17, so this asks AVCaptureDevice, which opens
// nothing here. The system ends a program that asks for the microphone, or opens it, without NSMicrophoneUsageDescription in its
// Info.plist. So this looks for the text first, and without it neither happens: `request` does nothing, and openCapture refuses.
#include "audio/system/Permission.h"

#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

namespace eng::audio {
namespace {

// In a program without a bundle, the section __TEXT,__info_plist of the program is its Info.plist.
bool hasUsageDescription() {
    id text = [NSBundle.mainBundle objectForInfoDictionaryKey:@"NSMicrophoneUsageDescription"];
    return [text isKindOfClass:NSString.class] && [text length] > 0;
}

class ApplePermission final : public MicrophonePermission {
public:
    MicPermission state() override {
        if (!described_) {
            return MicPermission::UsageDescriptionMissing;
        }
        @autoreleasepool { // the host's thread may have none
            switch ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio]) {
            case AVAuthorizationStatusNotDetermined: return MicPermission::NotAsked;
            case AVAuthorizationStatusRestricted: return MicPermission::Restricted;
            case AVAuthorizationStatusDenied: return MicPermission::Denied;
            case AVAuthorizationStatusAuthorized: return MicPermission::Granted;
            }
        }
        return MicPermission::Unknown;
    }
    void request() override {
        if (!described_) {
            return;
        }
        @autoreleasepool {
            // The answer comes on a thread of the system, perhaps after this object is gone. `state` tells it.
            [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio
                                     completionHandler:^(BOOL granted) {
                                         (void)granted;
                                     }];
        }
    }

private:
    static bool described() {
        @autoreleasepool {
            return hasUsageDescription();
        }
    }
    const bool described_ = described(); // the Info.plist of a running program does not change
};

} // namespace

std::unique_ptr<MicrophonePermission> createMicrophonePermission(const AudioDesc&) {
    return std::make_unique<ApplePermission>();
}

} // namespace eng::audio
