// The smallest host of the installed audio library (plan F17 Task 9): renders one second of each sound file into memory, once
// decoded at loading and once while it plays. Output::Offline only: it uses no device, and the test sets ENG_AUDIO_NO_HARDWARE=1.
//   audio_consumer <sound file>...        exit 0 and "audio consumer: ok", else 1
#include <engine/audio/Audio.h>
#include <engine/audio/SceneAudio.h>
#include <engine/audio/Version.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <string>
#include <vector>

using namespace eng::audio;

namespace {

int fail(const std::string& what) {
    std::printf("audio consumer: %s\n", what.c_str());
    return 1;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        return fail("usage: audio_consumer <sound file>...");
    }
    const std::string headers = std::format("{}.{}.{}", ENG_AUDIO_VERSION_MAJOR, ENG_AUDIO_VERSION_MINOR, ENG_AUDIO_VERSION_PATCH);
    if (versionString() != headers) {
        return fail("the library does not belong to the headers");
    }
    auto created = Audio::create({.output = Output::Offline});
    if (!created) {
        return fail(created.error().message);
    }
    Audio& audio = **created;
    SceneAudio scene(audio);
    scene.listenerFromCamera({});

    std::vector<float> second(size_t{audio.sampleRate()} * audio.channels());
    for (int i = 1; i < argc; ++i) {
        for (const bool stream : {false, true}) {
            const auto sound = audio.loadSound(argv[i], stream);
            if (!sound) {
                return fail(sound.error().message);
            }
            if (const auto voice = audio.play(*sound); !voice) {
                return fail(voice.error().message);
            }
            if (const auto rendered = audio.render(second); !rendered) {
                return fail(rendered.error().message);
            }
            audio.update(1.0);
            float peak = 0;
            for (const float v : second) {
                peak = std::max(peak, std::abs(v));
            }
            std::printf("%s%s: peak %.3f\n", audio.soundInfo(*sound)->format.c_str(), stream ? ", streamed" : "", peak);
            if (!(peak > 0.1f && peak <= 1.0f)) { // also when it is no number
                return fail("the sound is not in the output");
            }
            audio.releaseSound(*sound);
        }
    }
    std::printf("audio consumer: ok, %llu frames\n", static_cast<unsigned long long>(audio.clock()));
    return 0;
}
