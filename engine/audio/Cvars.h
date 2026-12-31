#pragma once
// The au.* cvars (plan F17 Task 8, table). Control side only: the registry is not safe for the audio callback.
#include <engine/audio/Capture.h>

#include <cstdint>
#include <string>

// The switches au.Mic.* are there when something can process the microphone: the library itself, or the browser.
#if ENG_AUDIO_VOICE || defined(__EMSCRIPTEN__)
#define ENG_AUDIO_MIC_CVARS 1
#endif

namespace eng {
class CVarRegistry;
}

namespace eng::audio {

struct CvarValues { // the defaults of the cvars
    bool enable = true;
    float masterVolume = 1.0f;
    bool mute = false;
    int32_t maxVoices = 64;
    bool limiter = true;
    float dopplerFactor = 1.0f;
    float speedOfSound = 343.0f;
    float devicePollSeconds = 1.0f;
    std::string outputDevice;
    std::string inputDevice;
    int32_t sampleRate = 48000;
    int32_t channels = 2;
    float bufferMs = 20.0f;
    float streamBufferMs = 500.0f;
    int32_t maxDecodedMB = 512;
#if ENG_AUDIO_HRTF
    bool hrtf = false;
    int32_t hrtfMaxVoices = 16;
#endif
#if ENG_AUDIO_MIC_CVARS
    MicProcessing mic;
#endif

    bool operator==(const CvarValues&) const = default;
};

// Registers them if needed. Audio::update copies them into Impl::cvars once per frame.
CvarValues readCVars();
// The same in a registry of the caller, once per registry: the tests see what an ini does before the registration.
CvarValues readCVars(CVarRegistry&);

} // namespace eng::audio
