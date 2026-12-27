// Voices, buses, pitch, limits (plan F17 Task 2). Sounds come from makePcm, so no decoder is needed. Exact values need makeExact:
// without it the master limiter delays the output.
#include <doctest/doctest.h>

#include "FakeBackend.h"

#include "audio/rt/Spatial.h"
#include "audio/rt/fx/Effect.h"
#include "core/CVar.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

TEST_SUITE_BEGIN("audio.mix");

namespace {

constexpr float kStep = 1.0f / 480; // of a 10 ms ramp at 48 kHz

std::unique_ptr<Audio> offline(AudioDesc desc = {}) {
    makeExact();
    desc.output = Output::Offline;
    auto audio = Audio::create(desc);
    REQUIRE(audio);
    return std::move(*audio);
}

VoiceHandle start(Audio& a, SoundHandle sound, const PlayDesc& desc = {}) {
    const auto voice = a.play(sound, desc);
    REQUIRE_MESSAGE(voice, voice.error().message);
    return *voice;
}

BusHandle bus(Audio& a, std::string_view name, BusHandle parent = {}) {
    const auto created = a.createBus(name, parent);
    REQUIRE_MESSAGE(created, created.error().message);
    return *created;
}

std::vector<float> channel(const std::vector<float>& interleaved, size_t index = 0, size_t channels = 2) {
    std::vector<float> out;
    for (size_t i = index; i < interleaved.size(); i += channels) {
        out.push_back(interleaved[i]);
    }
    return out;
}

// The left channel of the next frames.
std::vector<float> left(Audio& a, size_t frames) {
    return channel(renderFrames(a, frames), 0, a.channels());
}

std::vector<float> constant(size_t frames, float value = 1.0f) {
    return std::vector<float>(frames, value);
}

std::vector<float> ramp(size_t frames) { // k / 128, exact
    std::vector<float> out(frames);
    for (size_t k = 0; k < frames; ++k) {
        out[k] = static_cast<float>(k) / 128;
    }
    return out;
}

std::vector<float> sine(double hz, double rate, size_t frames, double amplitude = 0.5) {
    std::vector<float> out(frames);
    for (size_t k = 0; k < frames; ++k) {
        out[k] = static_cast<float>(amplitude * std::sin(2 * std::numbers::pi * hz * static_cast<double>(k) / rate));
    }
    return out;
}

double frequency(const std::vector<float>& s, double rate = 48000) { // by rising zero crossings
    double first = -1, last = 0;
    int count = 0;
    for (size_t k = 1; k < s.size(); ++k) {
        if (s[k - 1] < 0 && s[k] >= 0) {
            last = static_cast<double>(k - 1) + s[k - 1] / (s[k - 1] - s[k]);
            first = first < 0 ? last : first;
            ++count;
        }
    }
    return count < 2 ? 0 : (count - 1) * rate / (last - first);
}

float peak(const std::vector<float>& s) {
    float p = 0;
    for (float v : s) {
        p = std::max(p, std::fabs(v));
    }
    return p;
}

size_t framesUntilSilence(const std::vector<float>& s) {
    size_t n = s.size();
    while (n > 0 && s[n - 1] == 0.0f) {
        --n;
    }
    return n;
}

float largestStep(const std::vector<float>& s) {
    float step = 0;
    for (size_t k = 1; k < s.size(); ++k) {
        step = std::max(step, std::fabs(s[k] - s[k - 1]));
    }
    return step;
}

bool all(const std::vector<float>& s, float value) {
    return !s.empty() && std::ranges::all_of(s, [value](float v) { return v == value; });
}

std::vector<VoiceHandle> endedVoices(Audio& a) {
    a.update(0);
    std::vector<VoiceHandle> out;
    for (const Event& e : a.takeEvents()) {
        if (e.type == EventType::VoiceEnded) {
            out.push_back(e.voice);
        }
    }
    return out;
}

void setCvar(const char* name, const char* value) {
    CVarRegistry::get().set(name, value, CVarSource::Code);
}

struct Counting final : rt::ISourceStream { // k / 128, `have` frames there now
    uint64_t have = 0, length = ~uint64_t{0}, at = 0;
    uint32_t starved = 0;
    uint32_t read(float* out, uint32_t frames) noexcept override {
        const auto n = static_cast<uint32_t>(std::min<uint64_t>(frames, have - at));
        for (uint32_t i = 0; i < n; ++i) {
            out[i] = static_cast<float>((at + i) % 1024) / 128;
        }
        at += n;
        starved += n < frames && !finished();
        return n;
    }
    bool finished() const noexcept override { return at == length; }
};

SoundHandle streamSound(Audio& a, const std::shared_ptr<Counting>& stream, uint32_t sampleRate = 48000) {
    SoundEntry entry;
    entry.info = {.channels = 1, .sampleRate = sampleRate, .streamed = true, .format = "pcm"};
    entry.open = [stream, sampleRate](const PlayDesc&) -> Result<VoiceSource> {
        VoiceSource s;
        s.stream = stream.get();
        s.channels = 1;
        s.sampleRate = sampleRate;
        s.owner = stream;
        s.seek = [stream](uint64_t frame) { stream->at = frame; };
        return s;
    };
    return implOf(a).addSound(std::move(entry));
}

} // namespace

// ------------------------------------------------------------------------------------------------ voices

TEST_CASE("exact copy") {
    const auto a = offline();
    const VoiceHandle voice = start(*a, makePcm(*a, {0.25f, 0.5f, -0.75f}));
    CHECK(a->voiceState(voice) == VoiceState::Playing);
    CHECK(a->position(voice) == 0u);
    const auto out = renderFrames(*a, 256);
    std::vector<float> want(512, 0.0f);
    want[0] = want[1] = 0.25f;
    want[2] = want[3] = 0.5f;
    want[4] = want[5] = -0.75f;
    CHECK(out == want);
    CHECK(endedVoices(*a) == std::vector{voice});
    CHECK(a->voiceState(voice) == VoiceState::Ended);
    CHECK_FALSE(a->setVolume(voice, 1));
    CHECK_FALSE(a->position(voice));
    renderFrames(*a, 256);
    CHECK(endedVoices(*a).empty()); // once

    std::vector<float> stereo(2 * 300);
    for (size_t i = 0; i < stereo.size(); ++i) {
        stereo[i] = static_cast<float>(i % 97) / 128 - 0.25f;
    }
    start(*a, makePcm(*a, stereo, 2));
    CHECK(renderFrames(*a, 300) == stereo);
}

TEST_CASE("play reaches a device without an update") {
    makeExact();
    auto [audio, fake] = make();
    REQUIRE(audio);
    start(*audio, makePcm(*audio, constant(1000, 0.5f)));
    CHECK(all(fake->pull(128), 0.5f));
}

TEST_CASE("any split gives the same samples") {
    const auto run = [](const std::vector<size_t>& parts) {
        const auto a = offline();
        const VoiceHandle voice = start(*a, makePcm(*a, sine(440, 48000, 700)), {.pitch = 1.5f, .loop = true, .loopStart = 100});
        const VoiceHandle slow = start(*a, makePcm(*a, sine(300, 44100, 900), 1, 44100), {.atClock = 77});
        a->fadeTo(voice, 0.1f, 0.03f);
        a->fadeTo(slow, 0.25f, 0.02f, Fade::EqualPower);
        std::vector<float> out;
        for (size_t part : parts) {
            const auto piece = renderFrames(*a, part);
            out.insert(out.end(), piece.begin(), piece.end());
        }
        return out;
    };
    const auto whole = run({3000});
    CHECK(whole.size() == 6000);
    CHECK(peak(whole) > 0.3f);
    CHECK(run({7, 64, 929, 2000}) == whole);
    CHECK(run(std::vector<size_t>(3000, 1)) == whole);
}

TEST_CASE("any split gives the same samples: 1-frame loop, 0 frames, seek to the end, 44100 Hz stream") { // Review Focus 5
    std::vector<uint64_t> positions;
    const auto run = [&](const std::vector<size_t>& parts) { // all commands before the first render: they enter at one block
        const auto a = offline();
        const auto stream = std::make_shared<Counting>();
        stream->have = stream->length = 2000;
        const VoiceHandle single = start(*a, makePcm(*a, {0.5f}), {.pitch = 1.25f, .loop = true});
        start(*a, makePcm(*a, {}), {.atClock = 130});
        const VoiceHandle seeking = start(*a, makePcm(*a, ramp(1000)));
        REQUIRE(a->seek(seeking, 1000));
        const VoiceHandle nearly = start(*a, makePcm(*a, ramp(1000)));
        REQUIRE(a->seek(nearly, 995));
        const VoiceHandle streamed = start(*a, streamSound(*a, stream, 44100));
        a->fadeTo(single, 0, 0.05f);
        std::vector<float> out;
        for (size_t part : parts) {
            const auto piece = renderFrames(*a, part);
            out.insert(out.end(), piece.begin(), piece.end());
        }
        positions.push_back(a->position(single).value_or(77));
        CHECK(endedVoices(*a).size() == 4); // all but the loop: the stream has 2177 output frames
        CHECK(a->voiceState(streamed) == VoiceState::Ended);
        CHECK(stream->starved == 0);
        return out;
    };
    const auto whole = run({3000});
    CHECK(peak(whole) > 5.0f); // 0.5, the end of the ramp and the stream
    CHECK(run({7, 64, 929, 2000}) == whole);
    CHECK(run(std::vector<size_t>(3000, 1)) == whole);
    CHECK(positions == std::vector<uint64_t>{0, 0, 0});
}

TEST_CASE("loop") {
    const auto a = offline();
    SUBCASE("whole") {
        start(*a, makePcm(*a, ramp(100)), {.loop = true});
        const auto out = left(*a, 1000);
        CHECK(out[249] == 49.0f / 128);
        for (size_t k = 0; k < out.size(); ++k) {
            REQUIRE(out[k] == static_cast<float>(k % 100) / 128);
        }
    }
    SUBCASE("range") {
        const VoiceHandle voice = start(*a, makePcm(*a, ramp(100)), {.loop = true, .loopStart = 10, .loopEnd = 20});
        const auto out = left(*a, 300);
        CHECK(out[9] == 9.0f / 128);
        CHECK(out[19] == 19.0f / 128);
        CHECK(out[20] == 10.0f / 128);
        CHECK(out[25] == 15.0f / 128);
        CHECK(a->position(voice) == 10u);
    }
    SUBCASE("the interpolation goes over the seam") {
        start(*a, makePcm(*a, {0.0f, 1.0f}), {.pitch = 0.5f, .loop = true});
        CHECK(left(*a, 8) == std::vector<float>{0, 0.5f, 1, 0.5f, 0, 0.5f, 1, 0.5f});
    }
    SUBCASE("a bad range") {
        const SoundHandle sound = makePcm(*a, ramp(100));
        CHECK(a->play(sound, {.loop = true, .loopStart = 20, .loopEnd = 20}).error().exitCode == 2);
        CHECK(a->play(sound, {.loop = true, .loopStart = 100}).error().exitCode == 2);
        start(*a, sound, {.loop = true, .loopEnd = 5000}); // cut to the sound
        CHECK(left(*a, 200)[199] == 99.0f / 128);
    }
}

TEST_CASE("1-frame loop, 0-frame sound") {
    const auto a = offline();
    SUBCASE("1 frame") {
        start(*a, makePcm(*a, {0.5f}), {.loop = true});
        CHECK(all(renderFrames(*a, 1000), 0.5f));
    }
    SUBCASE("0 frames") {
        const VoiceHandle voice = start(*a, makePcm(*a, {}));
        const VoiceHandle looped = start(*a, makePcm(*a, {}), {.pitch = 2, .loop = true});
        CHECK(all(renderFrames(*a, 128), 0.0f));
        CHECK(endedVoices(*a) == std::vector{voice, looped});
    }
}

TEST_CASE("pitch 2") {
    const auto a = offline();
    start(*a, makePcm(*a, sine(440, 48000, 48000)), {.pitch = 2});
    const auto out = left(*a, 30000);
    CHECK(framesUntilSilence(out) == doctest::Approx(24000).epsilon(64.0 / 24000));
    CHECK(frequency({out.begin(), out.begin() + 23900}) == doctest::Approx(880).epsilon(1.0 / 880));
    CHECK(peak(out) == doctest::Approx(0.5).epsilon(0.01));
    CHECK(endedVoices(*a).size() == 1);
}

TEST_CASE("pitch above 1 is filtered, so nothing folds back") {
    const auto a = offline();
    start(*a, makePcm(*a, sine(18000, 48000, 24000)), {.pitch = 2}); // would fold to 12 kHz
    const auto out = left(*a, 11000);
    CHECK(peak({out.begin() + 100, out.end()}) < 0.5f * 0.0316f); // 30 dB down
    const auto b = offline();
    start(*b, makePcm(*b, constant(1000)), {.pitch = 1.7f}); // no loss and no swing at the start
    for (float v : left(*b, 500)) {
        REQUIRE(v == doctest::Approx(1).epsilon(1e-5));
    }
}

TEST_CASE("sample rate") {
    const auto a = offline();
    start(*a, makePcm(*a, sine(1000, 44100, 44100), 1, 44100));
    const auto out = left(*a, 50000);
    CHECK(framesUntilSilence(out) == doctest::Approx(48000).epsilon(64.0 / 48000));
    CHECK(frequency({out.begin(), out.begin() + 47900}) == doctest::Approx(1000).epsilon(1.0 / 1000));
    CHECK(peak(out) == doctest::Approx(0.5).epsilon(0.01));
}

TEST_CASE("the largest ratio: 192 kHz into 8 kHz at pitch 8") {
    const auto a = offline({.sampleRate = 8000});
    start(*a, makePcm(*a, sine(50, 192000, 2 * 192000), 1, 192000), {.pitch = 8}); // 2 s in 0.25 s
    const auto out = left(*a, 2200);
    CHECK(framesUntilSilence(out) == doctest::Approx(2000).epsilon(0.01));
    CHECK(frequency({out.begin(), out.begin() + 1990}, 8000) == doctest::Approx(400).epsilon(0.005));
}

TEST_CASE("setPitch ramps over 10 ms") {
    const auto a = offline();
    const VoiceHandle voice = start(*a, makePcm(*a, sine(440, 48000, 48000)));
    left(*a, 1280);
    CHECK(a->setPitch(voice, 2));
    const auto out = left(*a, 9600);
    CHECK(frequency({out.begin() + 600, out.end()}) == doctest::Approx(880).epsilon(0.002));
    CHECK(largestStep(out) < 0.06f); // 0.5 * 2 pi * 880 / 48000 = 0.0576: no jump
    // 1280 + the mean of 1 and 2 over 480 frames + 2 per frame
    CHECK(*a->position(voice) == doctest::Approx(1280 + 720 + 2 * 9120).epsilon(0.0002));
}

TEST_CASE("fade") {
    const auto a = offline();
    const VoiceHandle voice = start(*a, makePcm(*a, constant(5000)));
    REQUIRE(a->fadeTo(voice, 0, 0.01f));
    const auto out = left(*a, 1000);
    for (size_t k = 0; k <= 480; ++k) {
        REQUIRE(std::fabs(out[k] - (1 - static_cast<float>(k) / 480)) <= 1e-6f);
    }
    CHECK(out[240] == 0.5f);
    CHECK(all({out.begin() + 480, out.end()}, 0.0f));
    CHECK(a->voiceState(voice) == VoiceState::Playing); // silent, not ended
}

TEST_CASE("equal-power fade") {
    const auto a = offline();
    const VoiceHandle voice = start(*a, makePcm(*a, constant(5000)));
    REQUIRE(a->fadeTo(voice, 0, 0.01f, Fade::EqualPower));
    CHECK(left(*a, 480)[240] == doctest::Approx(0.70711).epsilon(1e-3));
    CHECK(left(*a, 1)[0] == 0.0f);
    REQUIRE(a->fadeTo(voice, 1, 0.01f, Fade::EqualPower)); // enters at frame 512
    left(*a, 31);
    const auto in = left(*a, 481);
    CHECK(in[240] == doctest::Approx(0.70711).epsilon(1e-3));
    CHECK(in[480] == 1.0f);
}

TEST_CASE("fade-in of a new voice") {
    const auto a = offline();
    const VoiceHandle voice = start(*a, makePcm(*a, constant(5000)), {.volume = 0.5f, .fadeInSeconds = 0.01f});
    const auto out = left(*a, 481);
    CHECK(out[0] == 0.0f);
    CHECK(out[240] == 0.25f);
    CHECK(out[480] == 0.5f);
    CHECK(a->position(voice) == 481u);
}

TEST_CASE("stop") {
    const auto a = offline();
    const VoiceHandle voice = start(*a, makePcm(*a, constant(5000)));
    SUBCASE("with a fade") {
        a->stop(voice, 0.01f);
        const auto out = left(*a, 480);
        CHECK(largestStep(out) <= kStep + 1e-6f);
        CHECK(out[479] > 0.0f);
        CHECK(endedVoices(*a) == std::vector{voice});
        CHECK(all(left(*a, 500), 0.0f));
        CHECK(endedVoices(*a).empty());
    }
    SUBCASE("with a fade: not ended before frame 480") {
        a->stop(voice, 0.01f);
        left(*a, 384); // three whole blocks
        CHECK(endedVoices(*a).empty());
        CHECK(a->voiceState(voice) == VoiceState::Playing);
    }
    SUBCASE("at once") {
        a->stop(voice);
        CHECK(all(left(*a, 128), 0.0f));
        CHECK(endedVoices(*a) == std::vector{voice});
    }
    SUBCASE("a second stop can only be faster") {
        a->stop(voice, 0.01f);
        a->stop(voice, 10.0f);
        left(*a, 512);
        CHECK(endedVoices(*a).size() == 1);
    }
    SUBCASE("paused, or waiting for its time: nothing to fade") {
        const VoiceHandle paused = start(*a, makePcm(*a, constant(5000)), {.paused = true});
        const VoiceHandle waiting = start(*a, makePcm(*a, constant(5000)), {.atClock = 100000});
        a->stop(paused, 1);
        a->stop(waiting, 1);
        left(*a, 128);
        CHECK(endedVoices(*a) == std::vector{paused, waiting});
    }
}

TEST_CASE("volume ramp") {
    const auto a = offline();
    const VoiceHandle voice = start(*a, makePcm(*a, constant(5000)));
    REQUIRE(a->setVolume(voice, 0.5f));
    const auto out = left(*a, 1000);
    CHECK(out[0] == 1.0f);
    CHECK(out[240] == 0.75f);
    CHECK(out[479] > 0.5f);
    CHECK(largestStep(out) <= kStep / 2 + 1e-6f);
    CHECK(all({out.begin() + 480, out.end()}, 0.5f));
    a->setVolume(voice, 1); // from where a ramp is, without a step
    left(*a, 24 + 128);
    a->setVolume(voice, 0);
    CHECK(largestStep(left(*a, 1000)) <= 2 * kStep);
}

TEST_CASE("seek") {
    const auto a = offline();
    const VoiceHandle voice = start(*a, makePcm(*a, ramp(100)));
    REQUIRE(a->seek(voice, 90));
    CHECK(a->position(voice) == 90u); // before the engine did it
    const auto out = left(*a, 128);
    CHECK(out[0] == 90.0f / 128);
    CHECK(out[9] == 99.0f / 128);
    CHECK(out[10] == 0.0f);
    CHECK(endedVoices(*a).size() == 1);
    const VoiceHandle other = start(*a, makePcm(*a, constant(100000)));
    left(*a, 128);
    REQUIRE(a->seek(other, 200000));
    CHECK(all(left(*a, 128), 0.0f));
    CHECK(endedVoices(*a) == std::vector{other});
    start(*a, makePcm(*a, ramp(100)), {.startFrame = 40});
    CHECK(left(*a, 128)[1] == 41.0f / 128);
}

TEST_CASE("start at clock") {
    const auto a = offline();
    left(*a, 100);
    const VoiceHandle voice = start(*a, makePcm(*a, ramp(2000)), {.startFrame = 1, .atClock = 1000});
    start(*a, makePcm(*a, constant(1, 0.5f)), {.atClock = 5}); // the past = now, the next block
    const auto out = left(*a, 1000);                           // from frame 100
    CHECK(out[28] == 0.5f);
    CHECK(all({out.begin() + 29, out.begin() + 900}, 0.0f));
    CHECK(out[900] == 1.0f / 128);
    CHECK(out[901] == 2.0f / 128);
    CHECK(a->position(voice) == 101u);
}

TEST_CASE("pause") {
    const auto a = offline();
    const VoiceHandle voice = start(*a, makePcm(*a, constant(20000)));
    left(*a, 128);
    REQUIRE(a->setPaused(voice, true));
    CHECK(a->voiceState(voice) == VoiceState::Paused);
    const auto down = left(*a, 480);
    CHECK(down[240] == 0.5f);
    const auto frozen = a->position(voice);
    CHECK(frozen == 128u + 480);
    CHECK(all(left(*a, 4320), 0.0f));
    CHECK(a->position(voice) == frozen);
    REQUIRE(a->setPaused(voice, false));
    CHECK(a->voiceState(voice) == VoiceState::Playing);
    const auto up = left(*a, 1000);
    CHECK(largestStep(up) <= kStep + 1e-6f);
    CHECK(up.back() == 1.0f);
    CHECK(a->position(voice) > *frozen + 800);

    const VoiceHandle late = start(*a, makePcm(*a, ramp(100)), {.volume = 0, .paused = true});
    left(*a, 1000);
    CHECK(a->voiceState(late) == VoiceState::Paused);
    CHECK(a->position(late) == 0u);
}

TEST_CASE("a voice that was made paused starts with its first sample, at once") {
    const auto a = offline();
    const VoiceHandle voice = start(*a, makePcm(*a, constant(1000)), {.paused = true});
    CHECK(all(left(*a, 128), 0.0f));
    a->setPaused(voice, false);
    CHECK(all(left(*a, 128), 1.0f));
}

TEST_CASE("release while playing") {
    const auto a = offline();
    const SoundHandle sound = makePcm(*a, ramp(1000));
    start(*a, sound);
    const auto first = left(*a, 100);
    a->releaseSound(sound);
    CHECK_FALSE(a->soundInfo(sound));
    a->update(0);
    const auto rest = left(*a, 1000);
    CHECK(first[99] == 99.0f / 128);
    CHECK(rest[0] == 100.0f / 128);
    CHECK(rest[899] == 999.0f / 128);
    CHECK(rest[900] == 0.0f);
    CHECK(endedVoices(*a).size() == 1);
}

TEST_CASE("bad values") {
    const auto a = offline();
    const SoundHandle sound = makePcm(*a, constant(10000));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    CHECK(a->play(sound, {.volume = nan}).error().exitCode == 2);
    CHECK(a->play(sound, {.pitch = inf}).error().exitCode == 2);
    CHECK(a->play(sound, {.pan = nan}).error().exitCode == 2);
    CHECK(a->play(sound, {.fadeInSeconds = nan}).error().exitCode == 2);
    CHECK(a->play(sound, {.bus = BusHandle{999}}).error().message == "audio: unknown bus");
    CHECK(a->play(makePcm(*a, constant(18), 9)).error().exitCode == 2); // 9 channels
    const VoiceHandle voice = start(*a, sound, {.volume = -1, .pitch = 100});
    CHECK_FALSE(a->setVolume(voice, nan));
    CHECK_FALSE(a->setPitch(voice, inf));
    CHECK_FALSE(a->setPan(voice, nan));
    CHECK_FALSE(a->fadeTo(voice, 1, nan));
    CHECK(all(left(*a, 100), 0.0f));
    CHECK(a->position(voice) == 800u); // pitch 8
}

TEST_CASE("bad values: a Spatial or a Listener that is not finite changes nothing") { // plan D12
    const auto a = offline();
    const SoundHandle sound = makePcm(*a, constant(10000));
    const VoiceHandle voice = start(*a, sound);
    a->update(0);
    REQUIRE(implOf(*a).commands.waiting() == 0);
    for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        std::vector<Spatial> places;
        for (Vec3 Spatial::*vector : {&Spatial::position, &Spatial::velocity, &Spatial::direction}) {
            for (size_t i = 0; i < 3; ++i) {
                (places.emplace_back().*vector)[i] = bad;
            }
        }
        for (float Spatial::*value : {&Spatial::refDistance, &Spatial::maxDistance, &Spatial::rolloff, &Spatial::innerConeAngle,
                                      &Spatial::outerConeAngle, &Spatial::outerConeGain, &Spatial::dopplerFactor,
                                      &Spatial::occlusion}) {
            places.emplace_back().*value = bad;
        }
        for (const Spatial& place : places) {
            CHECK_FALSE(a->setSpatial(voice, place));
            const auto refused = a->play(sound, {.spatial = place});
            REQUIRE_FALSE(refused);
            CHECK(refused.error().exitCode == 2);
        }
        for (Vec3 Listener::*vector : {&Listener::position, &Listener::velocity, &Listener::forward, &Listener::up}) {
            for (size_t i = 0; i < 3; ++i) {
                Listener listener;
                (listener.*vector)[i] = bad;
                a->setListener(listener);
            }
        }
    }
    CHECK(implOf(*a).commands.waiting() == 0);
    CHECK(a->stats().realVoices == 1);
    CHECK(a->setPan(voice, 0)); // still no 3D voice
    a->setListener({});
    CHECK(a->setSpatial(voice, {}));
    CHECK(implOf(*a).commands.waiting() == 3);
}

// ------------------------------------------------------------------------------------------ channels, pan

TEST_CASE("pan of a mono sound") {
    const auto a = offline();
    const SoundHandle sound = makePcm(*a, constant(5000));
    const auto gains = [&](float pan) {
        const VoiceHandle voice = start(*a, sound, {.pan = pan});
        const auto out = renderFrames(*a, 128);
        a->stop(voice);
        return std::pair{out[254], out[255]};
    };
    CHECK(gains(0) == std::pair{1.0f, 1.0f});
    CHECK(gains(-1).first == doctest::Approx(1.4142).epsilon(1e-4));
    CHECK(std::fabs(gains(-1).second) < 1e-6f);
    CHECK(std::fabs(gains(1).first) < 1e-6f);
    CHECK(gains(1).second == doctest::Approx(1.4142).epsilon(1e-4));
    for (float pan : {-0.7f, -0.2f, 0.4f, 0.9f}) {
        const auto [l, r] = gains(pan);
        CHECK(l * l + r * r == doctest::Approx(2).epsilon(1e-5));
        CHECK((l > r) == (pan < 0));
    }
    const VoiceHandle voice = start(*a, sound);
    a->setPan(voice, 1);
    const auto out = renderFrames(*a, 600);
    CHECK(out[0] == 1.0f);
    CHECK(largestStep(channel(out, 0)) <= kStep + 1e-6f);
    CHECK(std::fabs(out[2 * 480]) < 1e-6f);
    CHECK(out[2 * 480 + 1] == doctest::Approx(1.4142).epsilon(1e-4));
}

TEST_CASE("sounds with other channel counts than the output") {
    SUBCASE("mono to 5.1: all at 1") {
        const auto a = offline({.channels = 6});
        start(*a, makePcm(*a, constant(200, 0.5f)));
        CHECK(all(renderFrames(*a, 128), 0.5f));
    }
    SUBCASE("stereo to 7.1: front only") {
        const auto a = offline({.channels = 8});
        start(*a, makePcm(*a, {0.25f, 0.5f}, 2), {.loop = true});
        CHECK(renderFrames(*a, 1) == std::vector<float>{0.25f, 0.5f, 0, 0, 0, 0, 0, 0});
    }
    SUBCASE("5.1 to 7.1: the surrounds go to the sides") {
        const auto a = offline({.channels = 8});
        start(*a, makePcm(*a, {1, 2, 3, 4, 5, 6}, 6), {.loop = true});
        CHECK(renderFrames(*a, 1) == std::vector<float>{1, 2, 3, 4, 0, 0, 5, 6});
    }
    SUBCASE("stereo to mono: the average") {
        const auto a = offline({.channels = 1});
        start(*a, makePcm(*a, {0.25f, 0.5f}, 2), {.pan = 0.5f, .loop = true});
        CHECK(renderFrames(*a, 1)[0] == 0.375f);
    }
    SUBCASE("5.1 to stereo: centre and surrounds at -3 dB, no LFE") {
        const auto a = offline();
        start(*a, makePcm(*a, {1, 0, 0, 9, 0, 0}, 6), {.loop = true});
        CHECK(renderFrames(*a, 1) == std::vector<float>{1, 0});
        const auto b = offline();
        start(*b, makePcm(*b, {0, 0, 1, 9, 0, 1}, 6), {.loop = true});
        const auto out = renderFrames(*b, 1);
        CHECK(out[0] == doctest::Approx(0.70711).epsilon(1e-4));
        CHECK(out[1] == doctest::Approx(1.41421).epsilon(1e-4));
    }
    SUBCASE("a stereo sound: pan lowers the far side only") {
        const auto a = offline();
        start(*a, makePcm(*a, {0.5f, 0.5f}, 2), {.pan = 1, .loop = true});
        const auto out = renderFrames(*a, 1);
        CHECK(std::fabs(out[0]) < 1e-6f);
        CHECK(out[1] == 0.5f);
    }
}

// ------------------------------------------------------------------------------------------------ limits

TEST_CASE("limit") {
    setCvar("au.MaxVoices", "2");
    const auto a = offline();
    const VoiceHandle low = start(*a, makePcm(*a, constant(100000, 0.125f)), {.priority = 10});
    const VoiceHandle high = start(*a, makePcm(*a, constant(4800, 0.25f)), {.priority = 50});
    const VoiceHandle middle = start(*a, makePcm(*a, constant(100000, 0.5f)), {.priority = 30});
    CHECK(a->voiceState(low) == VoiceState::Virtual);
    CHECK(a->voiceState(high) == VoiceState::Playing);
    CHECK(a->voiceState(middle) == VoiceState::Playing);
    CHECK(a->stats().realVoices == 2);
    CHECK(a->stats().virtualVoices == 1);
    CHECK(all(left(*a, 4800), 0.75f));
    CHECK(a->position(low) == 4800u);
    CHECK(endedVoices(*a) == std::vector{high});
    CHECK(a->voiceState(low) == VoiceState::Playing);
    const auto out = left(*a, 1000); // fades in over 10 ms; the block at 4864 is the first one that knows
    CHECK(largestStep(out) <= kStep / 8 + 1e-6f);
    CHECK(out.back() == 0.625f);
    CHECK(a->stats().virtualVoices == 0);

    setCvar("au.MaxVoices", "1"); // live
    a->update(0);
    CHECK(a->voiceState(low) == VoiceState::Virtual);
    CHECK(largestStep(left(*a, 1000)) <= kStep / 8 + 1e-6f);
    CHECK(left(*a, 1)[0] == 0.5f);
}

TEST_CASE("ranking: priority, then audible gain, then age") {
    setCvar("au.MaxVoices", "1");
    const auto a = offline();
    const SoundHandle sound = makePcm(*a, constant(100000));
    const BusHandle quiet = bus(*a, "quiet");
    a->setBusVolume(quiet, 0.1f);
    const VoiceHandle onQuiet = start(*a, sound, {.bus = quiet});
    CHECK(a->voiceState(onQuiet) == VoiceState::Playing);
    const VoiceHandle first = start(*a, sound, {.volume = 0.5f});
    CHECK(a->voiceState(first) == VoiceState::Playing); // louder than 1 x 0.1
    CHECK(a->voiceState(onQuiet) == VoiceState::Virtual);
    const VoiceHandle second = start(*a, sound, {.volume = 0.5f});
    CHECK(a->voiceState(first) == VoiceState::Playing); // older
    CHECK(a->voiceState(second) == VoiceState::Virtual);
    a->setVolume(second, 0.75f);
    a->update(0);
    CHECK(a->voiceState(second) == VoiceState::Playing);
    a->setPaused(second, true); // silent: the others go first
    a->update(0);
    CHECK(a->voiceState(first) == VoiceState::Playing);
    a->setPaused(second, false); // without an update
    CHECK(a->voiceState(second) == VoiceState::Playing);
    const VoiceHandle urgent = start(*a, sound, {.volume = 0, .priority = 129});
    CHECK(a->voiceState(urgent) == VoiceState::Playing);
    CHECK(a->stats().realVoices == 1);
    CHECK(a->stats().virtualVoices == 3);
}

TEST_CASE("a voice that fades out keeps its place until it is quiet") {
    setCvar("au.MaxVoices", "1");
    const auto a = offline();
    const SoundHandle sound = makePcm(*a, constant(100000));
    const VoiceHandle loud = start(*a, sound);
    start(*a, sound, {.volume = 0.25f});
    a->fadeTo(loud, 0, 1.0f);
    left(*a, 4800);
    a->update(0);
    CHECK(a->voiceState(loud) == VoiceState::Playing); // at 0.9 now
    left(*a, 38400);
    a->update(0);
    CHECK(a->voiceState(loud) == VoiceState::Virtual); // at 0.1
}

TEST_CASE("the pool bounds the voices in one block, fade-outs included") {
    const auto a = offline({.voicePool = 1});
    start(*a, makePcm(*a, constant(100000, 0.5f)));
    CHECK(all(left(*a, 128), 0.5f));
    start(*a, makePcm(*a, constant(100000, 0.25f)), {.priority = 129});
    CHECK(all(left(*a, 128), 0.25f));
}

TEST_CASE("slots") {
    const auto a = offline({.virtualVoices = 4});
    const SoundHandle sound = makePcm(*a, constant(100000, 0.125f));
    std::vector<VoiceHandle> voices;
    for (int i = 0; i < 4; ++i) {
        voices.push_back(start(*a, sound));
    }
    left(*a, 1000);
    const auto refused = a->play(sound);
    REQUIRE_FALSE(refused);
    CHECK(refused.error().exitCode == 2);
    CHECK(refused.error().message == "audio: no free voice");
    const VoiceHandle urgent = start(*a, sound, {.priority = 129});
    // Equal voices: the older one wins, so the youngest is the lowest (plan D10).
    CHECK(a->voiceState(voices[3]) == VoiceState::Ended);
    CHECK_FALSE(a->setVolume(voices[3], 1));
    CHECK(largestStep(left(*a, 1000)) <= 0.125f + 1e-6f); // the new voice starts at once, the old one fades
    CHECK(endedVoices(*a) == std::vector{voices[3]});
    for (int i = 0; i < 3; ++i) {
        CHECK(a->voiceState(voices[i]) == VoiceState::Playing);
    }
    CHECK(a->voiceState(urgent) == VoiceState::Playing);
    CHECK(a->stats().realVoices == 4);

    // More of them than there are slots to spare, without an update: an error, never a wrong voice.
    uint32_t taken = 0;
    for (uint8_t priority = 130; priority < 150; ++priority) {
        const auto more = a->play(sound, {.priority = priority});
        taken += more.has_value();
        CHECK((more || more.error().message == "audio: no free voice"));
    }
    CHECK(taken == 4);
    left(*a, 1000);
    CHECK(endedVoices(*a).size() == 4);
    CHECK(a->stats().realVoices == 4);
    CHECK(a->play(sound, {.priority = 200}));
}

TEST_CASE("a slot is used again, an old handle stays ended") {
    const auto a = offline({.virtualVoices = 1});
    const SoundHandle sound = makePcm(*a, constant(100, 0.5f));
    VoiceHandle old;
    for (int i = 0; i < 20; ++i) {
        const VoiceHandle voice = start(*a, sound);
        CHECK(voice != old);
        CHECK_FALSE(a->setVolume(old, 0));
        CHECK(all(left(*a, 100), 0.5f));
        left(*a, 28);
        if (i % 2) { // an ended voice gives its place free also before the update
            CHECK(endedVoices(*a).size() == 2);
        }
        old = voice;
    }
    CHECK(a->voiceState(old) == VoiceState::Ended);
    CHECK(a->voiceState({(uint64_t{1000} << 32)}) == VoiceState::Unknown);
}

TEST_CASE("no VoiceEnded is lost when the event queue is full") {
    rt::Counters counters;
    const auto renderer = std::make_unique<rt::Renderer>(rt::MixerDesc{.virtualVoices = 6000, .counters = &counters});
    std::vector<float> out(256);
    for (uint32_t first : {0u, 3000u}) {
        std::vector<rt::Command> plays;
        for (uint32_t i = first; i < first + 3000; ++i) { // empty sounds
            plays.push_back(rt::cmd::PlayVoice{.voice = {i, 1}, .channels = 1, .sampleRate = 48000});
        }
        REQUIRE(renderer->submit(plays));
        renderer->render(out.data(), 128);
    }
    std::vector<uint32_t> ended;
    const auto take = [&] {
        for (rt::EngineEvent event; renderer->popEvent(event);) {
            ended.push_back(std::get<rt::evt::VoiceEnded>(event).voice.slot);
        }
        return ended.size();
    };
    CHECK(take() == 4096);
    renderer->render(out.data(), 128);
    CHECK(take() == 6000);
    CHECK(std::ranges::is_sorted(ended)); // all of them, in order
    CHECK(std::ranges::adjacent_find(ended) == ended.end());
}

// ------------------------------------------------------------------------------------------------- buses

TEST_CASE("bus volume and mute") {
    const auto a = offline();
    const BusHandle parent = bus(*a, "parent");
    const BusHandle child = bus(*a, "child", parent);
    REQUIRE(a->setBusVolume(parent, 0.5f));
    REQUIRE(a->setBusVolume(child, 0.5f));
    start(*a, makePcm(*a, constant(100000)), {.bus = child});
    CHECK(all(left(*a, 1000), 0.25f)); // a new bus takes its first volume at once
    REQUIRE(a->setBusMuted(parent, true));
    left(*a, 24); // to the next block
    const auto down = left(*a, 1000);
    CHECK(largestStep(down) <= kStep / 4 + 1e-6f);
    CHECK(down[240] == 0.125f);
    CHECK(all({down.begin() + 480, down.end()}, 0.0f));
    a->setBusMuted(parent, false);
    a->setBusVolume(child, 1, 0.1f);
    left(*a, 24 + 2400);
    CHECK(left(*a, 1)[0] == doctest::Approx(0.375).epsilon(1e-4));
    left(*a, 2400);
    CHECK(left(*a, 1)[0] == 0.5f);
    REQUIRE(a->setBusVolume({}, 0.5f)); // the master
    left(*a, 1000);
    CHECK(left(*a, 1)[0] == 0.25f);
    CHECK_FALSE(a->setBusVolume(child, std::numeric_limits<float>::quiet_NaN()));
}

TEST_CASE("the master cvars") {
    setCvar("au.MasterVolume", "0.5");
    const auto a = offline();
    start(*a, makePcm(*a, constant(100000)));
    CHECK(all(left(*a, 128), 0.5f)); // the first value at once
    setCvar("au.Mute", "1");
    a->update(0);
    const auto out = left(*a, 1000);
    CHECK(largestStep(out) <= kStep / 2 + 1e-6f);
    CHECK(out.back() == 0.0f);
}

TEST_CASE("send") {
    const auto a = offline();
    const BusHandle from = bus(*a, "A");
    const BusHandle to = bus(*a, "B");
    start(*a, makePcm(*a, constant(100000, 0.5f)), {.bus = from});
    REQUIRE(a->setSend(from, to, 0.5f));
    CHECK(left(*a, 1000).back() == 0.75f);
    REQUIRE(a->setSend(from, to, 0));
    left(*a, 1000);
    CHECK(all(left(*a, 100), 0.5f));
}

TEST_CASE("send cycle") {
    const auto a = offline();
    const BusHandle x = bus(*a, "A");
    const BusHandle y = bus(*a, "B");
    const BusHandle child = bus(*a, "C", y);
    CHECK(a->setSend(x, y, 1));
    CHECK_FALSE(a->setSend(y, x, 1));
    CHECK(a->setSend(x, child, 1));
    CHECK_FALSE(a->setSend(child, x, 1)); // A -> C -> B -> A
    CHECK_FALSE(a->setSend(x, x, 1));
    CHECK_FALSE(a->setSend({}, x, 1)); // the master feeds nothing
    CHECK_FALSE(a->setSend(x, y, std::numeric_limits<float>::quiet_NaN()));
    CHECK(a->setSend(x, {}, 1));
    CHECK(a->setSend(x, y, 0));
    CHECK(a->setSend(x, child, 0));
    CHECK(a->setSend(y, x, 1)); // free again
    start(*a, makePcm(*a, constant(10000, 0.125f)), {.bus = child});
    CHECK(left(*a, 1000).back() == 0.375f); // C -> B -> master, and B -> A -> master and A's send to the master
}

TEST_CASE("destroy a bus") {
    const auto a = offline();
    const BusHandle parent = bus(*a, "parent");
    const BusHandle middle = bus(*a, "middle", parent);
    const BusHandle child = bus(*a, "child", middle);
    const BusHandle other = bus(*a, "other");
    a->setBusVolume(parent, 0.5f);
    a->setBusVolume(middle, 0.5f);
    a->setSend(other, middle, 1);
    const VoiceHandle voice = start(*a, makePcm(*a, constant(100000, 0.5f)), {.bus = middle});
    start(*a, makePcm(*a, constant(100000)), {.bus = child});
    CHECK(all(left(*a, 256), 0.375f));
    a->destroyBus(middle);
    CHECK_FALSE(busSlot(implOf(*a), middle));
    CHECK_FALSE(a->setBusVolume(middle, 1));
    CHECK(a->play(makePcm(*a, constant(1)), {.bus = middle}).error().exitCode == 2);
    CHECK(all(left(*a, 256), 0.75f));
    CHECK(a->voiceState(voice) == VoiceState::Playing);
    CHECK(a->position(voice) == 512u);
    CHECK(endedVoices(*a).empty());
    a->destroyBus({}); // the master stays
    CHECK(all(left(*a, 256), 0.75f));

    const BusHandle next = bus(*a, "next"); // the slot again, with nothing left of the old bus
    CHECK(next != middle);
    start(*a, makePcm(*a, constant(100000, 0.25f)), {.bus = next});
    start(*a, makePcm(*a, constant(100000, 4)), {.bus = other});
    CHECK(all(left(*a, 256), 5.0f)); // `other` sends nothing to it
}

TEST_CASE("32 buses, in any order") {
    const auto a = offline();
    std::vector<BusHandle> buses{bus(*a, "0")};
    for (int i = 1; i < 32; ++i) {
        buses.push_back(bus(*a, std::to_string(i), buses.back())); // a chain
    }
    const auto more = a->createBus("33");
    REQUIRE_FALSE(more);
    CHECK(more.error().exitCode == 2);
    CHECK(a->createBus("x", BusHandle{12345}).error().message == "audio: unknown bus");
    start(*a, makePcm(*a, constant(1000, 0.5f)), {.bus = buses.back()});
    CHECK(all(left(*a, 500), 0.5f)); // in the first block
    a->destroyBus(buses[5]);
    left(*a, 128);
    a->update(0); // the slot comes back
    CHECK(a->createBus("33"));
}

TEST_CASE("bus level") {
    const auto a = offline();
    const BusHandle b = bus(*a, "b");
    const BusHandle silent = bus(*a, "silent");
    start(*a, makePcm(*a, constant(100000, 0.5f)), {.bus = b});
    left(*a, 4800);
    CHECK(a->busLevel(b).peak == doctest::Approx(0.5).epsilon(1e-3));
    CHECK(a->busLevel(b).rms == doctest::Approx(0.5).epsilon(1e-3));
    CHECK(a->busLevel({}).peak == doctest::Approx(0.5).epsilon(1e-3));
    CHECK(a->busLevel(silent).peak == 0.0f);
    a->setBusVolume(b, 0.25f); // after the volume
    left(*a, 4800);
    CHECK(a->busLevel(b).rms == doctest::Approx(0.125).epsilon(1e-3));
}

// -------------------------------------------------------------------- the seams to Tasks 3, 4, 5, 6 and 15

TEST_CASE("stream: exact, starved without a loss, ended") {
    const auto a = offline();
    const auto stream = std::make_shared<Counting>();
    stream->have = 300;
    stream->length = 1000;
    const VoiceHandle voice = start(*a, streamSound(*a, stream));
    const auto out = left(*a, 512);
    CHECK(out[299] == 299.0f / 128);
    CHECK(all({out.begin() + 300, out.end()}, 0.0f));
    CHECK(stream->starved == 2);
    CHECK(a->position(voice) == 300u); // it waits
    stream->have = 1000;
    CHECK(left(*a, 128)[0] == 300.0f / 128);
    REQUIRE(a->seek(voice, 990));
    const auto rest = left(*a, 128);
    CHECK(rest[9] == 999.0f / 128);
    CHECK(rest[10] == 0.0f);
    CHECK(endedVoices(*a) == std::vector{voice});
    CHECK(stream.use_count() == 2); // the voice let go of it
}

TEST_CASE("stream with pitch gives what the memory sound gives") {
    const auto run = [](bool streamed) {
        const auto a = offline();
        std::vector<float> samples(5000);
        for (size_t i = 0; i < samples.size(); ++i) {
            samples[i] = static_cast<float>(i % 1024) / 128;
        }
        const auto stream = std::make_shared<Counting>();
        stream->have = stream->length = samples.size();
        const VoiceHandle voice = start(*a, streamed ? streamSound(*a, stream) : makePcm(*a, samples), {.pitch = 1.3f});
        auto out = left(*a, 1000);
        a->setPitch(voice, 0.7f);
        const auto rest = left(*a, 6000);
        out.insert(out.end(), rest.begin(), rest.end());
        CHECK(endedVoices(*a).size() == 1);
        return out;
    };
    CHECK(run(true) == run(false));
}

TEST_CASE("stream as a virtual voice is read on") {
    setCvar("au.MaxVoices", "1");
    const auto a = offline();
    const VoiceHandle loud = start(*a, makePcm(*a, constant(1280, 0.0f)), {.priority = 200});
    const auto stream = std::make_shared<Counting>();
    stream->have = 100000;
    const VoiceHandle voice = start(*a, streamSound(*a, stream), {.pitch = 1.5f});
    left(*a, 1280);
    CHECK(a->voiceState(voice) == VoiceState::Virtual);
    CHECK(a->position(voice) == 1920u);
    CHECK(stream->at == 1920);
    CHECK(endedVoices(*a) == std::vector{loud});
    CHECK(a->voiceState(voice) == VoiceState::Playing);
    left(*a, 1280);
    CHECK(a->position(voice) == 3840u);
    CHECK(stream->starved == 0);
}

namespace {
struct Halve final : rt::IEffect {
    int calls = 0, bad = 0;
    void set(const EffectDesc&) noexcept override {}
    void process(float* s, uint32_t frames, uint32_t channels) noexcept override {
        ++calls;
        bad += frames != rt::kBlockFrames || channels != 2;
        for (uint32_t i = 0; i < frames * channels; ++i) {
            s[i] = s[i] * 0.5f + 0.0625f;
        }
    }
    void reset() noexcept override {}
};
struct LeftOnly final : rt::IBinaural {
    void process(const float* mono, float* stereo, uint32_t frames, const Vec3&) noexcept override {
        for (uint32_t i = 0; i < frames; ++i) {
            stereo[2 * i] = mono[i];
            stereo[2 * i + 1] = 0;
        }
    }
};
} // namespace

TEST_CASE("effects: in order, before the volume of the bus, given back once") {
    rt::Counters counters;
    const auto renderer = std::make_unique<rt::Renderer>(rt::MixerDesc{.counters = &counters});
    Halve first, second;
    std::vector<float> out(256);
    const std::vector<float> ones(4096, 1.0f);
    std::vector<rt::Command> commands{
        rt::cmd::CreateBus{.bus = 1, .parent = 0},
        rt::cmd::SetBusOrder{.count = 2, .slots = {1, 0}},
        rt::cmd::SetBusVolume{.bus = 1, .volume = 2},
        rt::cmd::AddEffect{1, &first},
        rt::cmd::AddEffect{1, &second},
        rt::cmd::PlayVoice{
            .voice = {0, 1}, .memory = {ones.data(), 4096, 1, 48000}, .channels = 1, .sampleRate = 48000, .bus = 1},
    };
    REQUIRE(renderer->submit(commands));
    renderer->render(out.data(), 128);
    CHECK(all(out, 2 * ((0.5f + 0.0625f) * 0.5f + 0.0625f)));
    REQUIRE(renderer->submit(std::vector<rt::Command>{rt::cmd::RemoveEffect{1, &first}}));
    renderer->render(out.data(), 128);
    CHECK(all(out, 2 * (0.5f + 0.0625f)));
    rt::EngineEvent event;
    REQUIRE(renderer->popEvent(event));
    CHECK(std::get<rt::evt::EffectReleased>(event).effect == &first);
    REQUIRE(renderer->submit(std::vector<rt::Command>{rt::cmd::MoveVoice{{0, 1}, 0}, rt::cmd::SetBusOrder{.count = 1},
                                                      rt::cmd::DestroyBus{1}}));
    renderer->render(out.data(), 128);
    CHECK(all(out, 1.0f));
    REQUIRE(renderer->popEvent(event)); // an effect that nobody removed still comes back
    CHECK(std::get<rt::evt::EffectReleased>(event).effect == &second);
    REQUIRE(renderer->popEvent(event));
    CHECK(std::get<rt::evt::BusReleased>(event).bus == 1);
    CHECK_FALSE(renderer->popEvent(event));
    CHECK(first.calls == 1);
    CHECK(second.calls == 2);
    CHECK(first.bad + second.bad == 0);
}

TEST_CASE("binaural: replaces the pan of a 3D voice, gets the average of a stereo sound, given back at the end") {
    rt::Counters counters;
    const auto renderer = std::make_unique<rt::Renderer>(rt::MixerDesc{.counters = &counters});
    LeftOnly first, second;
    std::vector<float> out(256);
    std::vector<float> sound(2 * 300);
    for (size_t i = 0; i < sound.size(); ++i) {
        sound[i] = i % 2 ? 0.75f : 0.25f;
    }
    rt::cmd::PlayVoice play{.voice = {5, 3}, .memory = {sound.data(), 300, 2, 48000}, .channels = 2, .sampleRate = 48000};
    play.spatial = true;
    play.placement.attenuation = Attenuation::None;
    REQUIRE(renderer->submit(std::vector<rt::Command>{play, rt::cmd::SetBinaural{{5, 3}, &first}}));
    renderer->render(out.data(), 128);
    CHECK(all(channel(out, 0), 0.5f));
    CHECK(all(channel(out, 1), 0.0f));
    REQUIRE(renderer->submit(
        std::vector<rt::Command>{rt::cmd::SetBinaural{{5, 3}, &second}, rt::cmd::SetBinaural{{5, 2}, &first}}));
    renderer->render(out.data(), 128);
    renderer->render(out.data(), 128);
    std::vector<rt::IBinaural*> back;
    int ended = 0;
    for (rt::EngineEvent event; renderer->popEvent(event);) {
        if (const auto* released = std::get_if<rt::evt::BinauralReleased>(&event)) {
            back.push_back(released->binaural);
        } else {
            ended += std::get<rt::evt::VoiceEnded>(event).voice == rt::VoiceId{5, 3};
        }
    }
    CHECK(back == std::vector<rt::IBinaural*>{&first, &first, &second}); // the second `first` was for a voice that is gone
    CHECK(ended == 1);
}

// --------------------------------------------------------------------------------------------- the callback

TEST_CASE("no allocation, lock or log") {
    const auto a = offline();
    std::vector<BusHandle> buses;
    for (int i = 0; i < 8; ++i) {
        buses.push_back(bus(*a, std::to_string(i), i % 3 ? buses.back() : BusHandle{}));
    }
    const SoundHandle mono = makePcm(*a, sine(440, 44100, 4410, 0.01), 1, 44100);
    const SoundHandle stereo = makePcm(*a, sine(330, 48000, 9600, 0.01), 2);
    std::vector<VoiceHandle> voices;
    for (int i = 0; i < 64; ++i) {
        PlayDesc desc{.bus = buses[i % 8], .pitch = 0.5f + static_cast<float>(i) / 32, .loop = true};
        if (i % 4 == 0) {
            desc.spatial = Spatial{.position = {static_cast<float>(i), 0, 1}};
        }
        voices.push_back(start(*a, i % 2 ? mono : stereo, desc));
    }
    const SoundHandle shot = makePcm(*a, constant(200, 0.01f));
    std::vector<float> out(2 * rt::kBlockFrames);
    float loudest = 0;
    bool finite = true;
    for (int block = 0; block < 1000; ++block) {
        const VoiceHandle voice = voices[block % 64];
        const float x = static_cast<float>(block % 10) / 10;
        a->setVolume(voice, x);
        a->setPitch(voices[(block + 7) % 64], 0.5f + 2 * x);
        a->setPan(voices[(block + 13) % 64], 2 * x - 1);
        a->setPaused(voices[(block + 29) % 64], block % 3 == 0);
        a->seek(voices[(block + 31) % 64], block);
        a->setBusVolume(buses[block % 8], x, 0.02f);
        a->setBusMuted(buses[(block + 3) % 8], block % 5 == 0);
        a->setSend(buses[1], buses[6], x);
        a->setListener({.position = {x, 0, 0}});
        if (block % 10 == 0) {
            start(*a, shot, {.bus = buses[block % 8], .priority = 200});
            a->destroyBus(buses[7]);
            a->update(0);
        }
        if (block % 10 == 5) {
            buses[7] = bus(*a, "again", buses[2]);
        }
        REQUIRE(a->render(out));
        loudest = std::max(loudest, peak(out));
        finite = finite && std::ranges::all_of(out, [](float v) { return std::isfinite(v); });
    }
    CHECK(finite);
    CHECK(loudest > 0.01f);
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
    CHECK(a->stats().realVoices == 64);
    CHECK(implOf(*a).counters.badSamples.load() == 0);
}

TEST_SUITE_END();
