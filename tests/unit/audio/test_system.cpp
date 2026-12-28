// The whole library at once (plan F17 Task 8): every part through the public interface and the finished mixer.
#include <doctest/doctest.h>

#include "AudioTestUtil.h"
#include "FakeBackend.h"

#include "core/CVar.h"

#include <engine/audio/SceneAudio.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <limits>
#include <numbers>
#include <random>
#include <string>

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

namespace {

const std::filesystem::path kAssets = std::filesystem::path(ENG_TEST_F17_ASSETS);
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

std::vector<float> sine(float hz, size_t frames, float amplitude, float decayFrames = 0) {
    std::vector<float> out(frames);
    for (size_t i = 0; i < frames; ++i) {
        const double x = static_cast<double>(i);
        const double fall = decayFrames > 0 ? std::exp(-x / decayFrames) : 1;
        out[i] = static_cast<float>(amplitude * fall * std::sin(2 * std::numbers::pi * hz * x / 48000));
    }
    return out;
}

struct Range {
    float peak = 0;
    bool finite = true;
};
Range rangeOf(const std::vector<float>& samples) {
    Range r;
    for (const float v : samples) {
        r.finite = r.finite && std::isfinite(v);
        r.peak = std::max(r.peak, std::fabs(v));
    }
    return r;
}

BusHandle bus(Audio& audio, const char* name, BusHandle parent = {}) {
    const auto b = audio.createBus(name, parent);
    REQUIRE(b);
    return *b;
}

SoundHandle load(Audio& audio, const char* name, bool stream) {
    const auto sound = audio.loadSound(kAssets / name, stream);
    REQUIRE_MESSAGE(sound, name);
    return *sound;
}

} // namespace

TEST_SUITE_BEGIN("audio.e2e.system");

TEST_CASE("stress: no allocation, lock or log") {
    // Locks have no counter: test_audio_isolation.py searches the sources of the callback for them.
    auto [audio, fake] = make({.threadedWorker = true}); // the streams are decoded on their thread meanwhile
    REQUIRE(audio);
    const std::array<EffectDesc, 5> kinds{FilterDesc{.type = FilterDesc::Type::LowPass, .hz = 4000}, DelayDesc{}, ReverbDesc{},
                                          CompressorDesc{}, LimiterDesc{}};
    std::array<BusHandle, 8> buses;
    std::array<EffectHandle, 8> effects;
    for (size_t i = 0; i < buses.size(); ++i) {
        buses[i] = bus(*audio, "bus", i % 2 ? buses[i - 1] : BusHandle{});
        const auto effect = audio->addEffect(buses[i], kinds[i % kinds.size()]);
        REQUIRE(effect);
        effects[i] = *effect;
    }
    const std::array files{"tone.wav", "tone.flac", "tone.mp3", "tone.ogg"};
    std::array<SoundHandle, 4> streams;
    for (size_t i = 0; i < files.size(); ++i) {
        streams[i] = load(*audio, files[i], true);
    }
    const SoundHandle memory = makePcm(*audio, sine(330, 9000, 0.1f), 1, 44100);
    const auto start = [&](size_t i) {
        PlayDesc desc{.bus = buses[i % buses.size()], .volume = 0.2f, .pitch = 0.5f + 0.05f * static_cast<float>(i % 30), .loop = true};
        if (i % 4 == 1) {
            desc.spatial = Spatial{.position = {static_cast<float>(i) - 32, 0, -3}, .velocity = {5, 0, 0}, .occlusion = 0.5f};
        }
        const auto voice = audio->play(i % 4 == 0 ? streams[i / 4 % streams.size()] : memory, desc);
        REQUIRE(voice);
        return *voice;
    };
    std::array<VoiceHandle, 64> voices;
    for (size_t i = 0; i < voices.size(); ++i) {
        voices[i] = start(i);
    }
    (void)audio->takeEvents();

    std::mt19937 random(17);
    float peak = 0;
    bool finite = true;
    uint32_t leastReal = 64;
    for (uint32_t block = 0; block < 1000; ++block) {
        const size_t i = random() % voices.size(), b = random() % buses.size();
        const float x = static_cast<float>(random() % 1000) / 1000;
        const VoiceHandle voice = voices[i];
        switch (block % 16) {
        case 0: CHECK(audio->setVolume(voice, x * 0.3f)); break;
        case 1: CHECK(audio->setPitch(voice, 0.5f + 2 * x)); break;
        case 2: (void)audio->setPan(voices[i / 4 * 4 + 2], 2 * x - 1); break;
        case 3: CHECK(audio->setSpatial(voices[i / 4 * 4 + 1], {.position = {4 * x - 2, 1, -1}, .occlusion = x})); break;
        case 4: CHECK(audio->seek(voice, static_cast<uint64_t>(x * 8000))); break;
        case 5: CHECK(audio->fadeTo(voice, x * 0.3f, 0.05f, Fade::EqualPower)); break;
        case 6: audio->setListener({.position = {x, 0, 0}, .velocity = {0, 0, 30 * x}}); break;
        case 7: CHECK(audio->setBusVolume(buses[b], x, 0.02f)); break;
        case 8: CHECK(audio->setBusMuted(buses[b], x < 0.2f)); break;
        case 9: (void)audio->setSend(buses[b], buses[random() % buses.size()], x); break; // false for a cycle
        case 10: CHECK(audio->setDuck(buses[b], DuckDesc{.trigger = buses[(b + 1) % buses.size()]})); break;
        case 11: CHECK(audio->setEffect(effects[b], kinds[b % kinds.size()])); break;
        case 12: {
            audio->removeEffect(effects[b]);
            const auto effect = audio->addEffect(buses[b], kinds[b % kinds.size()]);
            REQUIRE(effect);
            effects[b] = *effect;
            break;
        }
        case 13:
            audio->stop(voice, 0.005f);
            voices[i] = start(i);
            break;
        case 14: CHECK(audio->setPaused(voice, true)); break;
        default: CHECK(audio->setPaused(voice, true)); CHECK(audio->setPaused(voice, false)); break;
        }
        if (block % 16 == 15) { // so that all of them sound again
            for (const VoiceHandle v : voices) {
                CHECK(audio->setPaused(v, false));
            }
        }
        audio->update(128.0 / 48000);
        const std::vector<float> out = fake->pull(128);
        REQUIRE(out.size() == 256);
        const Range r = rangeOf(out);
        peak = std::max(peak, r.peak);
        finite = finite && r.finite;
        leastReal = std::min(leastReal, audio->stats().realVoices);
    }
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
    CHECK(finite);
    CHECK(peak > 0.05f);
    CHECK(leastReal >= 60); // up to the limit of 64, which a voice that fades out may share
    CHECK(audio->stats().droppedEvents == 0);
}

namespace {

// 10 s of a game: music from a file, 40 effects, a source that circles around the camera, a duck and a reverb.
std::vector<float> renderScene(size_t& ended) {
    auto created = Audio::create({.output = Output::Offline});
    REQUIRE(created);
    Audio& a = **created;
    const BusHandle music = bus(a, "music"), effects = bus(a, "effects"), room = bus(a, "room");
    REQUIRE(a.addEffect(room, ReverbDesc{.rt60 = 1.2f, .wet = 1, .dry = 0}));
    REQUIRE(a.setSend(effects, room, 0.4f));
    REQUIRE(a.setDuck(music, DuckDesc{.trigger = effects}));
    REQUIRE(a.play(load(a, "tone.ogg", true), {.bus = music, .volume = 1.5f, .loop = true}));

    std::mt19937 random(40);
    for (uint32_t i = 0; i < 40; ++i) {
        const float hz = 200 + static_cast<float>(random() % 1000);
        const SoundHandle sound = makePcm(a, sine(hz, 12'000, 0.9f, 3000), 1, i % 2 ? 44100 : 48000);
        REQUIRE(a.play(sound, {.bus = effects,
                               .pitch = 0.75f + static_cast<float>(random() % 100) / 200,
                               .pan = static_cast<float>(random() % 201) / 100 - 1,
                               .atClock = 4800 + uint64_t{i} * 11'000}));
    }
    const auto drone = a.play(makePcm(a, sine(110, 4800, 0.8f)), {.loop = true, .spatial = Spatial{}});
    REQUIRE(drone);
    SceneAudio scene(a);
    scene.attach(*drone, {1}, 7);
    scene.listenerFromCamera({.position = {0, 0, 5}, .target = {0, 0, 0}});

    std::vector<float> out;
    for (int frame = 0; frame < 600; ++frame) { // 60 per second
        const float angle = static_cast<float>(frame) * 0.02f;
        scene.update(1.0 / 60, [angle](SceneHandle, uint32_t) {
            return std::optional(Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 4 * std::sin(angle), 0, 5 - 4 * std::cos(angle), 1});
        });
        a.update(1.0 / 60);
        const std::vector<float> part = renderFrames(a, 800);
        out.insert(out.end(), part.begin(), part.end());
    }
    a.update(0);
    ended = countEvents(a.takeEvents(), EventType::VoiceEnded);
    CHECK(a.stats().streamStarved == 0);
    return out;
}

} // namespace

TEST_CASE("the whole system renders the same bytes twice, below the ceiling of the limiter") {
    size_t ended = 0;
    const std::vector<float> first = renderScene(ended);
    CHECK(first.size() == 2 * 480'000);
    CHECK(ended == 40);
    const std::vector<float> second = renderScene(ended);
    REQUIRE(first.size() == second.size());
    CHECK(std::memcmp(first.data(), second.data(), first.size() * sizeof(float)) == 0);
    const Range r = rangeOf(first);
    CHECK(r.finite);
    CHECK(r.peak <= 0.8913f); // -1 dB
    CHECK(r.peak > 0.85f);    // the limiter had to work
}

TEST_CASE("a position that is not a number is refused and changes nothing") { // decision D12
    makeExact();
    const auto render = [](bool withNan) {
        auto a = Audio::create({.output = Output::Offline});
        REQUIRE(a);
        const SoundHandle sound = makePcm(**a, std::vector<float>(480, 0.5f));
        const Spatial good{.position = {1, 0, -2}};
        const auto voice = (*a)->play(sound, {.loop = true, .spatial = good});
        REQUIRE(voice);
        SceneAudio scene(**a);
        std::vector<float> out = renderFrames(**a, 1280);
        if (withNan) {
            for (const float bad : {kNan, std::numeric_limits<float>::infinity()}) {
                const auto refused = (*a)->play(sound, {.spatial = Spatial{.position = {0, bad, 0}}});
                REQUIRE_FALSE(refused);
                CHECK(refused.error().exitCode == 2);
                CHECK(refused.error().message == "audio: the values of `spatial` must be numbers");
                CHECK_FALSE((*a)->setSpatial(*voice, {.position = {bad, 0, 0}}));
                (*a)->setListener({.position = {0, 0, bad}});
                CHECK_FALSE((*a)->setVolume(*voice, bad));
                CHECK_FALSE((*a)->setPitch(*voice, bad));
            }
            scene.attach(*voice, {1}, 0, good); // a node with a broken matrix: the sound stays where it is
            scene.update(0.1, [](SceneHandle, uint32_t) { return std::optional(Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, kNan, 0, 0, 1}); });
        }
        (*a)->update(0);
        const std::vector<float> after = renderFrames(**a, 1280);
        out.insert(out.end(), after.begin(), after.end());
        CHECK((*a)->stats().realVoices == 1);
        return out;
    };
    const std::vector<float> clean = render(false);
    CHECK(rangeOf(clean).finite);
    CHECK(rangeOf(clean).peak > 0.1f);
    CHECK(render(true) == clean);
}

TEST_SUITE_END();
