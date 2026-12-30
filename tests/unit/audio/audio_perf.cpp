// The cost of the mixer (plan F17 Task 8 Step 4 and Task 10 G7): run it by hand in Release on a quiet machine. Not a ctest: time is
// no property of the code alone. It links engine_audio_test and renders offline, so it cannot open a device.
//
//   audio_perf [blocks]     default 20000. Exit code 0 = within the budgets, 1 = above, 2 = wrong use
//
// The median is held against the budget (plan D34): other programs of the machine raise the mean, the p99 and the maximum, which
// are printed beside it.
#include <engine/audio/Audio.h>

#if ENG_AUDIO_HRTF
#include "core/CVar.h"
#endif

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <string_view>
#include <utility>
#include <vector>

using namespace eng;
using namespace eng::audio;

namespace {

constexpr uint32_t kBlock = 128;
constexpr double kBlockMs = 1000.0 * kBlock / 48000; // 2.67 ms of sound
constexpr double kRenderBudgetMs = 0.2 * kBlockMs;   // 0.53 ms: the scene with effects and 3D (Task 8)
constexpr double kVoicesBudgetMs = 0.1 * kBlockMs;   // 0.27 ms: 64 voices with pitch and nothing else (Task 2)
constexpr double kUpdateBudgetMs = 0.2;

template <class T>
T must(Result<T> result) {
    if (!result) {
        std::fprintf(stderr, "audio_perf: %s\n", result.error().message.c_str());
        std::exit(2);
    }
    return std::move(*result);
}

struct Times {
    std::vector<double> ms;
    double mean() const {
        double sum = 0;
        for (const double v : ms) {
            sum += v;
        }
        return sum / static_cast<double>(ms.size());
    }
    double part(double p) { // p = 0.5: the median
        const auto at = ms.begin() + static_cast<ptrdiff_t>(p * static_cast<double>(ms.size() - 1));
        std::ranges::nth_element(ms, at);
        return *at;
    }
};

template <class F>
void timed(Times& times, F&& f) {
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    f();
    times.ms.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
}

bool report(const char* what, Times& times, double budget) {
    const double median = times.part(0.5);
    std::printf("  %-28s median %.4f  mean %.4f  p99 %.4f  max %.4f ms, budget %.2f ms: %s\n", what, median, times.mean(),
                times.part(0.99), times.part(1), budget, median <= budget ? "within" : "ABOVE");
    return median <= budget;
}

SoundHandle sine(Audio& audio, uint32_t channels, uint32_t rate) {
    std::vector<float> samples(size_t{rate} * channels);
    for (size_t i = 0; i < samples.size(); ++i) {
        samples[i] = static_cast<float>(0.05 * std::sin(2 * std::numbers::pi * 330 * static_cast<double>(i / channels) / rate));
    }
    return must(audio.createSound({.samples = samples, .channels = channels, .sampleRate = rate}));
}

// 64 real voices, 16 of them 3D and moving, 8 buses, one reverb, three filters, the limiter.
bool scene(uint32_t blocks, const char* name = "scene") {
    auto audio = must(Audio::create({.output = Output::Offline}));
    std::array<BusHandle, 8> buses;
    for (BusHandle& b : buses) {
        b = must(audio->createBus("bus"));
    }
    (void)must(audio->addEffect(buses[0], ReverbDesc{}));
    for (size_t i = 1; i <= 3; ++i) {
        (void)must(audio->addEffect(buses[i], FilterDesc{.type = FilterDesc::Type::LowPass, .hz = 3000}));
    }
    const SoundHandle mono = sine(*audio, 1, 44100), stereo = sine(*audio, 2, 48000);
    std::array<VoiceHandle, 64> voices;
    Times play; // the first one loads the HRTF
    for (size_t i = 0; i < voices.size(); ++i) {
        PlayDesc desc{.bus = buses[i % 8], .pitch = 0.8f + 0.01f * static_cast<float>(i), .loop = true};
        if (i < 16) {
            desc.spatial = Spatial{.occlusion = 0.3f};
        }
        timed(play, [&] { voices[i] = must(audio->play(i % 2 ? stereo : mono, desc)); });
    }
    Times render, update;
    std::vector<float> out(kBlock * 2);
    for (uint32_t block = 0; block < blocks; ++block) {
        for (size_t i = 0; i < 16; ++i) {
            const float angle = 0.01f * static_cast<float>(block) + static_cast<float>(i);
            audio->setSpatial(voices[i], {.position = {3 * std::sin(angle), 0, 3 * std::cos(angle)}, .occlusion = 0.3f});
        }
        timed(update, [&] { audio->update(kBlockMs / 1000); });
        timed(render, [&] { (void)audio->render(out); });
    }
    const double firstPlay = play.ms.front(); // part() moves them
    std::printf("%s: %u real voices, the first play %.1f ms, the median %.3f ms\n", name, audio->stats().realVoices,
                firstPlay, play.part(0.5));
    const bool renderOk = report("one block of 128 frames", render, kRenderBudgetMs);
    return report("Audio::update", update, kUpdateBudgetMs) && renderOk;
}

// The most expensive way to play (plan D12): 64 stereo voices above pitch 1.5, with a new pitch in every block.
bool pitches(uint32_t blocks) {
    auto audio = must(Audio::create({.output = Output::Offline}));
    const SoundHandle stereo = sine(*audio, 2, 48000);
    std::array<VoiceHandle, 64> voices;
    for (VoiceHandle& v : voices) {
        v = must(audio->play(stereo, {.pitch = 1.6f, .loop = true}));
    }
    Times render;
    std::vector<float> out(kBlock * 2);
    for (uint32_t block = 0; block < blocks; ++block) {
        for (size_t i = 0; i < voices.size(); ++i) {
            audio->setPitch(voices[i], 1.6f + 0.01f * static_cast<float>((block + i) % 40));
        }
        audio->update(kBlockMs / 1000);
        timed(render, [&] { (void)audio->render(out); });
    }
    std::printf("pitches: %u real stereo voices, a new pitch in every block\n", audio->stats().realVoices);
    return report("one block of 128 frames", render, kVoicesBudgetMs);
}

} // namespace

int main(int argc, char** argv) {
    uint32_t blocks = 20'000;
    if (argc > 1) {
        const std::string_view text = argv[1];
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), blocks);
        if (argc > 2 || error != std::errc() || end != text.data() + text.size() || blocks < 100) {
            std::fprintf(stderr, "usage: audio_perf [blocks, at least 100]\n");
            return 2;
        }
    }
#ifdef _DEBUG
    std::puts("a Debug build: these times mean nothing");
#endif
    bool sceneOk = scene(blocks);
#if ENG_AUDIO_HRTF
    registerCVars();
    CVarRegistry::get().set("au.Hrtf.Enable", "1", CVarSource::Code);
    sceneOk = scene(blocks, "scene with HRTF") && sceneOk;
    CVarRegistry::get().set("au.Hrtf.Enable", "0", CVarSource::Code);
#endif
    return pitches(blocks) && sceneOk ? 0 : 1;
}
