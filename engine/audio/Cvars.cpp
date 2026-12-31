#include "audio/Cvars.h"

#include "core/CVar.h"

#include <engine/audio/Types.h>

namespace eng::audio {
namespace {

struct Registered {
    CVar* enable;
    CVar* masterVolume;
    CVar* mute;
    CVar* maxVoices;
    CVar* limiter;
    CVar* dopplerFactor;
    CVar* speedOfSound;
    CVar* devicePollSeconds;
    CVar* outputDevice;
    CVar* inputDevice;
    CVar* sampleRate;
    CVar* channels;
    CVar* bufferMs;
    CVar* streamBufferMs;
    CVar* maxDecodedMB;
#if ENG_AUDIO_HRTF
    CVar* hrtf;
    CVar* hrtfMaxVoices;
#endif
#if ENG_AUDIO_MIC_CVARS
    CVar* micEcho;
    CVar* micNoise;
    CVar* micGain;
#endif
};

Registered registerIn(CVarRegistry& r) {
    const CvarValues d;
    const auto none = CVarFlags::None;
    return {
        r.registerBool("au.Enable", d.enable, "0: Audio::create gives an output without a device"),
        r.registerFloat("au.MasterVolume", d.masterVolume, "volume of everything", none, 0.0f, 4.0f),
        r.registerBool("au.Mute", d.mute, "1: silence; the sounds go on"),
        r.registerInt("au.MaxVoices", d.maxVoices, "most voices that are mixed, at most AudioDesc::voicePool", none, 1, 256),
        r.registerBool("au.Limiter", d.limiter, "limiter at the end of the master bus; it delays the output by 5 ms"),
        r.registerFloat("au.DopplerFactor", d.dopplerFactor, "strength of the Doppler effect", none, 0.0f, 10.0f),
        r.registerFloat("au.SpeedOfSound", d.speedOfSound, "metres per second", none, 1.0f, 10000.0f),
        r.registerFloat("au.DevicePollSeconds", d.devicePollSeconds, "how often the device list is read; 0 = never", none, 0.0f,
                        60.0f),
        r.registerString("au.OutputDevice", d.outputDevice, "device id of the output; empty = the system default"),
        r.registerString("au.InputDevice", d.inputDevice,
                         "device id of the microphone for the next openCapture; empty = the system default"),
        r.registerInt("au.SampleRate", d.sampleRate, "engine sample rate of the next create", none, 8000, 192000),
        r.registerInt("au.Channels", d.channels, "output channels of the next create: 1, 2, 6 or 8", none, 1, 8),
        r.registerFloat("au.BufferMs", d.bufferMs, "wanted device period of the next create", none, 1.0f, 1000.0f),
        r.registerFloat("au.Stream.BufferMs", d.streamBufferMs, "how far a streamed sound is decoded ahead", none, 50.0f,
                        5000.0f),
        r.registerInt("au.Asset.MaxDecodedMB", d.maxDecodedMB, "largest sound in memory; stream longer ones", none, 1, 4096),
#if ENG_AUDIO_HRTF
        r.registerBool("au.Hrtf.Enable", d.hrtf, "1: 3D sounds for headphones, also from behind and above; stereo output only"),
        r.registerInt("au.Hrtf.MaxVoices", d.hrtfMaxVoices, "most voices with HRTF, the loudest ones; the others are panned", none,
                      1, 256),
#endif
#if ENG_AUDIO_MIC_CVARS
        r.registerBool("au.Mic.EchoCancellation", d.mic.echoCancellation, "1: takes what the engine plays out of the microphone"),
        r.registerBool("au.Mic.NoiseSuppression", d.mic.noiseSuppression, "1: less steady noise in the microphone"),
        r.registerBool("au.Mic.AutoGain", d.mic.autoGain, "1: a quiet voice gets louder, a loud one quieter"),
#endif
    };
}

const Registered& cvars() { // a cvar lives until the process ends
    static const Registered registered = registerIn(CVarRegistry::get());
    return registered;
}

CvarValues valuesOf(const Registered& r) {
    return {
        .enable = r.enable->getBool(),
        .masterVolume = r.masterVolume->getFloat(),
        .mute = r.mute->getBool(),
        .maxVoices = r.maxVoices->getInt(),
        .limiter = r.limiter->getBool(),
        .dopplerFactor = r.dopplerFactor->getFloat(),
        .speedOfSound = r.speedOfSound->getFloat(),
        .devicePollSeconds = r.devicePollSeconds->getFloat(),
        .outputDevice = r.outputDevice->getString(),
        .inputDevice = r.inputDevice->getString(),
        .sampleRate = r.sampleRate->getInt(),
        .channels = r.channels->getInt(),
        .bufferMs = r.bufferMs->getFloat(),
        .streamBufferMs = r.streamBufferMs->getFloat(),
        .maxDecodedMB = r.maxDecodedMB->getInt(),
#if ENG_AUDIO_HRTF
        .hrtf = r.hrtf->getBool(),
        .hrtfMaxVoices = r.hrtfMaxVoices->getInt(),
#endif
#if ENG_AUDIO_MIC_CVARS
        .mic = {r.micEcho->getBool(), r.micNoise->getBool(), r.micGain->getBool()},
#endif
    };
}

} // namespace

void registerCVars() {
    (void)cvars();
}

CvarValues readCVars() {
    return valuesOf(cvars());
}

CvarValues readCVars(CVarRegistry& registry) {
    return valuesOf(registerIn(registry));
}

AudioDesc descFromCVars() {
    const CvarValues v = readCVars();
    AudioDesc desc;
    desc.outputDevice = v.outputDevice;
    desc.sampleRate = static_cast<uint32_t>(v.sampleRate);
    desc.channels = static_cast<uint32_t>(v.channels);
    desc.bufferMs = v.bufferMs;
    return desc;
}

} // namespace eng::audio
