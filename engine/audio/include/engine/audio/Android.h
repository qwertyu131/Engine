#pragma once
// What an app on Android gives the library (plan F17 Task 14; docs/audio.md, "Permission for the microphone"). Other platforms do
// not need this header.

namespace eng::audio {

// AudioDesc::nativeContext points to one. It is read in Audio::create only; the library then keeps a reference of its own to the
// Activity until the Audio is gone. Without it the sound works, and the permission is MicPermission::Unknown.
struct AndroidContext {
    void* javaVm = nullptr;   // JavaVM*
    void* activity = nullptr; // jobject, the Activity: a global reference, or a local one of the calling thread
};

} // namespace eng::audio

// The Activity's onRequestPermissionsResult hands the answer for RECORD_AUDIO over, on any thread: 1 = allowed, 0 = not allowed,
// -1 = no answer (its arrays are empty: the system dropped the question). Only a library for Android has this function.
extern "C" void engAudioPermissionResult(int granted);
