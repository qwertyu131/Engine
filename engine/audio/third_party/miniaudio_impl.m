/* miniaudio on iOS (plan F17 Task 12): its Core Audio backend uses the AVAudioSession there, so it is compiled as Objective-C. */
#include "miniaudio_impl.c"

ma_result eng_ma_get_devices(ma_context* context, ma_device_info** outputs, ma_uint32* outputCount, ma_device_info** inputs,
                             ma_uint32* inputCount) {
    @autoreleasepool {
        return ma_context_get_devices(context, outputs, outputCount, inputs, inputCount);
    }
}

void eng_ma_ios_remove_observer(ma_device* device) {
    [(__bridge ma_ios_notification_handler*)device->coreaudio.pNotificationHandler remove_handler];
}
