// HRTF for headphones (plan F17 Task 15), only in a build with ENG_AUDIO_HRTF=ON. Computed signals, offline output: nothing is played.
#include <doctest/doctest.h>

#include "FakeBackend.h"

#include "audio/hrtf/SteamHrtf.h"
#include "audio/rt/Guard.h"
#include "core/CVar.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>
#include <thread>

#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

namespace {

constexpr uint32_t kRate = 48000;

void setCVar(const char* name, const char* value) {
    REQUIRE(CVarRegistry::get().set(name, value, CVarSource::Code));
}
void hrtfOn() {
    makeExact();
    setCVar("au.Hrtf.Enable", "1");
}

std::unique_ptr<Audio> offline(uint32_t rate = kRate, uint32_t channels = 2) {
    auto audio = Audio::create({.output = Output::Offline, .sampleRate = rate, .channels = channels});
    REQUIRE(audio);
    return std::move(*audio);
}

Spatial at(const Vec3& position) { // the direction only
    return {.position = position, .attenuation = Attenuation::None};
}
constexpr Vec3 kAhead{0, 0, -2}, kRight{2, 0, 0}, kLeft{-2, 0, 0}, kBehind{0, 0, 2}, kAbove{0, 2, 0};

std::vector<float> noise(size_t frames, float level = 0.1f) {
    std::mt19937 random(15);
    std::normal_distribution<float> normal(0, level);
    std::vector<float> out(frames);
    std::ranges::generate(out, [&] { return normal(random); });
    return out;
}
// As music and speech have it: the same energy in each octave, 50 Hz to 20 kHz.
std::vector<float> pinkNoise(size_t frames) {
    std::mt19937 random(15);
    std::vector<float> out(frames);
    for (int tone = 0; tone < 104; ++tone) {
        const double w = 2 * std::numbers::pi * 50 * std::exp2(tone / 12.0) / kRate;
        const double phase = random() / 4294967296.0 * 2 * std::numbers::pi;
        for (size_t i = 0; i < frames; ++i) {
            out[i] += static_cast<float>(0.01 * std::sin(w * static_cast<double>(i) + phase));
        }
    }
    return out;
}
std::vector<float> sine(double hz, size_t frames, float amplitude) {
    std::vector<float> out(frames);
    for (size_t i = 0; i < frames; ++i) {
        out[i] = static_cast<float>(amplitude * std::sin(2 * std::numbers::pi * hz * static_cast<double>(i) / kRate));
    }
    return out;
}
std::vector<float> impulse(size_t frames, size_t where) {
    std::vector<float> out(frames);
    out[where] = 1;
    return out;
}

struct Ears {
    std::vector<float> left, right;
};
Ears ears(const std::vector<float>& stereo) {
    Ears e;
    for (size_t i = 0; i < stereo.size(); i += 2) {
        e.left.push_back(stereo[i]);
        e.right.push_back(stereo[i + 1]);
    }
    return e;
}
Ears heard(std::vector<float> sound, const Vec3& from, size_t frames, uint64_t atClock = 0, uint32_t rate = kRate) {
    auto audio = offline(rate);
    REQUIRE(audio->play(makePcm(*audio, std::move(sound), 1, rate), {.atClock = atClock, .spatial = at(from)}));
    return ears(renderFrames(*audio, frames));
}

double energy(const std::vector<float>& x) {
    double sum = 0;
    for (const float v : x) {
        sum += double{v} * v;
    }
    return sum;
}
double db(double energyRatio) {
    return 10 * std::log10(std::max(energyRatio, 1e-12));
}
// The part of `hz` in the signal, as an energy.
double toneEnergy(const std::vector<float>& x, double hz) {
    double re = 0, im = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double a = 2 * std::numbers::pi * hz * static_cast<double>(i) / kRate;
        re += x[i] * std::cos(a);
        im += x[i] * std::sin(a);
    }
    return re * re + im * im;
}
// How many milliseconds `a` comes before `b`: the maximum of the correlation, for up to 1.5 ms.
double earlierMs(const std::vector<float>& a, const std::vector<float>& b) {
    constexpr int kMost = 72;
    double best = -1e30;
    int found = 0;
    for (int shift = -kMost; shift <= kMost; ++shift) {
        double sum = 0;
        for (size_t i = kMost; i + kMost < a.size(); ++i) {
            sum += double{a[i]} * b[static_cast<size_t>(static_cast<ptrdiff_t>(i) + shift)];
        }
        if (sum > best) {
            best = sum;
            found = shift;
        }
    }
    return 1000.0 * found / kRate;
}
float largestStep(const std::vector<float>& x) {
    float step = 0;
    for (size_t i = 1; i < x.size(); ++i) {
        step = std::max(step, std::fabs(x[i] - x[i - 1]));
    }
    return step;
}
float largestDifference(const std::vector<float>& a, const std::vector<float>& b) {
    float most = a.size() == b.size() ? 0 : std::numeric_limits<float>::infinity();
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
        most = std::max(most, std::fabs(a[i] - b[i]));
    }
    return most;
}
bool allFinite(const std::vector<float>& x) {
    return std::ranges::all_of(x, [](float v) { return std::isfinite(v); });
}

// Every heap call of the C runtime below a CallbackScope, whoever makes it: Steam Audio and PFFFT do not use operator new. Debug
// builds of MSVC only; on Linux RealtimeSanitizer sees the same.
#if defined(_MSC_VER) && defined(_DEBUG)
std::atomic<uint64_t> heapCalls{0};
_CRT_ALLOC_HOOK hookBefore = nullptr;
int countHeapCalls(int type, void* data, size_t size, int block, long request, const unsigned char* file, int line) {
    if (rt::CallbackScope::active()) {
        heapCalls.fetch_add(1, std::memory_order_relaxed);
    }
    return hookBefore ? hookBefore(type, data, size, block, request, file, line) : 1;
}
struct HeapWatch {
    HeapWatch() {
        heapCalls = 0;
        hookBefore = _CrtSetAllocHook(countHeapCalls);
    }
    ~HeapWatch() { _CrtSetAllocHook(hookBefore); }
    HeapWatch(const HeapWatch&) = delete;
    HeapWatch& operator=(const HeapWatch&) = delete;
    uint64_t calls() const { return heapCalls; }
    static constexpr bool kSees = true;
};
#else
struct HeapWatch {
    uint64_t calls() const { return 0; }
    static constexpr bool kSees = false;
};
#endif

} // namespace

TEST_SUITE_BEGIN("audio.hrtf");

TEST_CASE("from the right: louder and earlier in the right ear; from the left the other way round") {
    hrtfOn();
    const Ears tone = heard(sine(4000, 24000, 0.25f), kRight, 24000);
    const double louder = db(toneEnergy(tone.right, 4000) / toneEnergy(tone.left, 4000));
    const Ears right = heard(noise(24000), kRight, 24000);
    const double earlier = earlierMs(right.right, right.left);
    MESSAGE("right ear: ", louder, " dB louder at 4 kHz, ", earlier, " ms earlier");
    CHECK(louder >= 6);
    CHECK(earlier >= 0.4);
    CHECK(earlier <= 0.9);

    const Ears toneLeft = heard(sine(4000, 24000, 0.25f), kLeft, 24000);
    CHECK(db(toneEnergy(toneLeft.left, 4000) / toneEnergy(toneLeft.right, 4000)) >= 6);
    const Ears left = heard(noise(24000), kLeft, 24000);
    const double leftEarlier = earlierMs(left.left, left.right);
    CHECK(leftEarlier >= 0.4);
    CHECK(leftEarlier <= 0.9);
}

TEST_CASE("ahead: equal in both ears, and about as loud as the pan") {
    hrtfOn();
    const std::vector<float> sound = pinkNoise(48000);
    const Ears e = heard(sound, kAhead, 48000);
    const double difference = db(energy(e.left) / energy(e.right));
    MESSAGE("ahead: left - right ", difference, " dB, ", earlierMs(e.left, e.right), " ms");
    // The HRTF was measured on a person, whose ears are not the same: single high tones differ by more.
    const Ears white = heard(noise(48000), kAhead, 48000);
    MESSAGE("ahead: left - right with white noise ", db(energy(white.left) / energy(white.right)), " dB");
    CHECK(std::fabs(difference) <= 0.5);
    CHECK(std::fabs(earlierMs(e.left, e.right)) <= 0.05);

    setCVar("au.Hrtf.Enable", "0");
    const Ears panned = heard(sound, kAhead, 48000);
    const double level = db((energy(e.left) + energy(e.right)) / (energy(panned.left) + energy(panned.right)));
    MESSAGE("ahead: HRTF - pan ", level, " dB");
    CHECK(std::fabs(level) <= 1);
    CHECK(largestDifference(panned.left, panned.right) == 0);
}

TEST_CASE("behind and above sound different from ahead, which a pan cannot do") {
    hrtfOn();
    const std::vector<float> sound = impulse(1024, 0);
    const Ears ahead = heard(sound, kAhead, 1024), behind = heard(sound, kBehind, 1024), above = heard(sound, kAbove, 1024);
    for (const double hz : {2000.0, 4000.0, 8000.0}) {
        MESSAGE(hz, " Hz against ahead: behind ", db(toneEnergy(behind.left, hz) / toneEnergy(ahead.left, hz)), " dB, above ",
                db(toneEnergy(above.left, hz) / toneEnergy(ahead.left, hz)), " dB");
    }
    const auto peakMs = [](const std::vector<float>& x) {
        return 1000.0 * static_cast<double>(std::ranges::max_element(x, {}, [](float v) { return std::fabs(v); }) - x.begin()) / kRate;
    };
    MESSAGE("the impulse is heard after ", peakMs(ahead.left), " ms ahead, ", peakMs(behind.left), " ms behind, ", peakMs(above.left),
            " ms above");
    CHECK(peakMs(ahead.left) < 2);
    const auto differs = [&](const Ears& other) {
        double most = 0;
        for (double hz = 1000; hz <= 10000; hz += 500) {
            most = std::max(most, std::fabs(db(toneEnergy(other.left, hz) / toneEnergy(ahead.left, hz))));
        }
        return most;
    };
    CHECK(differs(behind) > 6);
    CHECK(differs(above) > 6);
}

TEST_CASE("a full circle in 2 s: no click, and nothing in the callback allocates or logs") {
    hrtfOn();
    auto [audio, fake] = make();
    REQUIRE(audio);
    const auto voice = audio->play(makePcm(*audio, sine(200, kRate, 0.5f)), {.loop = true, .spatial = at(kAhead)});
    REQUIRE(voice);
    std::vector<float> all;
    {
        const HeapWatch heap;
        for (uint32_t block = 0; block < 2 * kRate / 128; ++block) { // one turn, a new direction in every block
            const double angle = 2 * std::numbers::pi * block * 128 / (2.0 * kRate);
            CHECK(audio->setSpatial(*voice, at({static_cast<float>(2 * std::sin(angle)), 0, static_cast<float>(-2 * std::cos(angle))})));
            audio->update(128.0 / kRate);
            const std::vector<float> out = fake->pull(128);
            all.insert(all.end(), out.begin(), out.end());
        }
        CHECK(heap.calls() == 0);
    }
    const Ears e = ears(all);
    MESSAGE("largest step ", largestStep(e.left), " and ", largestStep(e.right));
    CHECK(largestStep(e.left) <= 0.1f);
    CHECK(largestStep(e.right) <= 0.1f);
    const auto quarter = e.left.begin() + kRate / 2;
    CHECK(energy({quarter - 500, quarter + 500}) > 1e-3); // it is on the right there, where the pan gives nothing to the left ear
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
    CHECK(audio->stats().underruns == 0);
}

TEST_CASE("the counters of the callback do see the memory of Steam Audio") {
    auto hrtf = SteamHrtf::create(kRate);
    REQUIRE(hrtf);
    const HeapWatch heap;
    {
        const rt::CallbackScope callback;
        CHECK((*hrtf)->take()); // makes a new effect
    }
    MESSAGE("allocations of one new effect: ", testAllocationsInCallback(), ", heap calls ", heap.calls());
    CHECK(testAllocationsInCallback() > 0);
    CHECK((heap.calls() > 0) == HeapWatch::kSees);
}

TEST_CASE("a start inside a block and an end inside a block lose nothing") {
    hrtfOn();
    const std::vector<float> sound = noise(1000);
    const Ears whole = heard(sound, kRight, 2048);
    const Ears later = heard(sound, kRight, 2048 + 37, 37);
    const std::vector<float> shifted(later.right.begin() + 37, later.right.end());
    CHECK(energy(whole.right) > 1);
    CHECK(largestDifference(whole.right, shifted) < 1e-5f);
    CHECK(std::ranges::all_of(std::span(later.right).first(37), [](float v) { return v == 0; }));

    // The last sample of a sound is heard like any other one, though the HRTF gives it later.
    const double middle = energy(heard(impulse(1000, 500), kRight, 2048).right);
    const double last = energy(heard(impulse(1000, 999), kRight, 2048).right);
    CHECK(middle > 0);
    CHECK(last == doctest::Approx(middle).epsilon(1e-3));
}

TEST_CASE("the voice ends after its sound, with the stop, and gives its HRTF back") {
    hrtfOn();
    auto audio = offline();
    for (int i = 0; i < 40; ++i) { // more than au.Hrtf.MaxVoices, one after the other
        REQUIRE(audio->play(makePcm(*audio, noise(300)), {.spatial = at(kRight)}));
        renderFrames(*audio, 1024);
        audio->update(0.02);
        CHECK(countEvents(audio->takeEvents(), EventType::VoiceEnded) == 1);
    }
    const auto stopped = audio->play(makePcm(*audio, noise(9000)), {.spatial = at(kRight)});
    REQUIRE(stopped);
    renderFrames(*audio, 512);
    audio->stop(*stopped, 0.01f);
    renderFrames(*audio, 512);
    audio->update(0.02);
    CHECK(audio->voiceState(*stopped) == VoiceState::Ended);
    const float peak = std::ranges::max(renderFrames(*audio, 512));
    CHECK(peak == 0);
}

TEST_CASE("take and giveBack: the same object again, silent as a new one") {
    auto hrtf = SteamHrtf::create(kRate);
    REQUIRE(hrtf);
    const auto run = [](rt::IBinaural& b, const std::vector<float>& in) {
        std::vector<float> out(in.size() * 2);
        for (size_t i = 0; i < in.size(); i += 128) {
            b.process(in.data() + i, out.data() + 2 * i, 128, {1, 0, 0});
        }
        return out;
    };
    rt::IBinaural* first = (*hrtf)->take();
    REQUIRE(first);
    const std::vector<float> sound = noise(1024);
    const std::vector<float> before = run(*first, sound);
    (*hrtf)->giveBack(first);
    rt::IBinaural* second = (*hrtf)->take();
    CHECK(second == first);
    CHECK(run(*second, sound) == before);
    CHECK((*hrtf)->take() != second);
    CHECK(second->tailFrames() > 0);
} // two are not given back: freed with `hrtf`

TEST_CASE("no direction and bad samples") {
    hrtfOn();
    const std::vector<float> sound = noise(4800);
    const Ears here = heard(sound, {0, 0, 0}, 4800), ahead = heard(sound, kAhead, 4800);
    CHECK(energy(here.left) > 0);
    CHECK(largestDifference(here.left, ahead.left) == 0);

    std::vector<float> broken = sound;
    broken[1000] = std::numeric_limits<float>::quiet_NaN();
    auto audio = offline();
    REQUIRE(audio->play(makePcm(*audio, broken), {.spatial = at(kRight)}));
    const Ears e = ears(renderFrames(*audio, 4800));
    CHECK(allFinite(e.left));
    CHECK(allFinite(e.right));
    CHECK(energy({e.right.begin() + 2400, e.right.end()}) > 0.1 * energy(e.right)); // it recovers
}

TEST_CASE("au.Hrtf.MaxVoices: the loudest voices have HRTF, the others are panned") {
    hrtfOn();
    setCVar("au.Hrtf.MaxVoices", "2");
    auto audio = offline();
    // Impulses from ahead: the pan gives them at once, the HRTF later. Each voice has its own time.
    const std::array<float, 4> volumes{0.2f, 1.0f, 0.4f, 0.8f};
    std::array<VoiceHandle, 4> voices;
    for (size_t i = 0; i < voices.size(); ++i) {
        const auto voice = audio->play(makePcm(*audio, impulse(9600, 4800 + 1000 * i)), {.volume = volumes[i], .spatial = at(kAhead)});
        REQUIRE(voice);
        voices[i] = *voice;
    }
    audio->update(0.01);
    const std::vector<float> before = renderFrames(*audio, 2400);
    audio->update(0.05);
    const Ears e = ears(renderFrames(*audio, 9600 - 2400));
    for (size_t i = 0; i < voices.size(); ++i) {
        CAPTURE(i);
        const float now = e.left[4800 + 1000 * i - 2400];
        const bool panned = now > 0.6f * volumes[i];
        CHECK(panned == (i == 0 || i == 2));
        CHECK((panned || std::fabs(now) < 0.01f));
    }
    CHECK(energy(before) == 0);
}

TEST_CASE("au.Hrtf.Enable is live: no click, no restart of the sound") {
    hrtfOn();
    setCVar("au.Hrtf.Enable", "0");
    auto audio = offline();
    const auto voice = audio->play(makePcm(*audio, sine(200, 4 * kRate, 0.5f)), {.spatial = at(kAhead)});
    REQUIRE(voice);
    const auto step = [&](size_t frames) {
        audio->update(0.01);
        return renderFrames(*audio, frames);
    };
    std::vector<float> all = step(4800);
    const auto add = [&](const std::vector<float>& more) { all.insert(all.end(), more.begin(), more.end()); };
    for (int turn = 0; turn < 4; ++turn) {
        setCVar("au.Hrtf.Enable", turn % 2 == 0 ? "1" : "0");
        add(step(1200)); // the 10 ms and a bit
        add(step(4800));
    }
    const Ears e = ears(all);
    CHECK(largestStep(e.left) <= 0.1f);
    CHECK(largestStep(e.right) <= 0.1f);
    CHECK(audio->position(*voice) == all.size() / 2);

    // Off again: the same samples as without HRTF.
    setCVar("au.Hrtf.Enable", "0");
    auto never = offline();
    REQUIRE(never->play(makePcm(*never, sine(200, 4 * kRate, 0.5f)), {.spatial = at(kAhead)}));
    const std::vector<float> panned = renderFrames(*never, all.size() / 2);
    CHECK(std::equal(all.end() - 9600, all.end(), panned.end() - 9600));
    CHECK(std::equal(all.begin(), all.begin() + 9600, panned.begin()));
    CHECK_FALSE(std::equal(all.begin() + 9600 + 2400, all.begin() + 9600 + 12000, panned.begin() + 9600 + 2400));
}

TEST_CASE("switches faster than the crossfade, on a moving sound: no click, nothing in the callback") {
    hrtfOn();
    auto [audio, fake] = make();
    REQUIRE(audio);
    const auto voice = audio->play(makePcm(*audio, sine(200, kRate, 0.5f)), {.loop = true, .spatial = at(kAhead)});
    REQUIRE(voice);
    std::vector<float> all;
    {
        const HeapWatch heap;
        for (uint32_t block = 0; block < 750; ++block) {
            const double angle = 2 * std::numbers::pi * block / 750;
            CHECK(audio->setSpatial(*voice, at({static_cast<float>(2 * std::sin(angle)), 0, static_cast<float>(-2 * std::cos(angle))})));
            if (block % 7 == 3) { // 18 ms; two of them share an update now and then
                setCVar("au.Hrtf.Enable", block % 2 == 0 ? "1" : "0");
            }
            if (block % 5 != 0) {
                audio->update(128.0 / kRate);
            }
            const std::vector<float> out = fake->pull(128);
            all.insert(all.end(), out.begin(), out.end());
        }
        CHECK(heap.calls() == 0);
    }
    const Ears e = ears(all);
    MESSAGE("largest step ", largestStep(e.left), " and ", largestStep(e.right));
    CHECK(largestStep(e.left) <= 0.1f);
    CHECK(largestStep(e.right) <= 0.1f);
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
}

TEST_CASE("on again before the crossfade to the pan is over") {
    hrtfOn();
    auto audio = offline();
    const auto voice = audio->play(makePcm(*audio, sine(200, kRate, 0.5f)), {.loop = true, .spatial = at(kRight)});
    REQUIRE(voice);
    std::vector<float> all;
    const auto run = [&](uint32_t blocks) {
        for (; blocks > 0; --blocks) {
            audio->update(128.0 / kRate);
            const auto out = renderFrames(*audio, 128);
            all.insert(all.end(), out.begin(), out.end());
        }
    };
    run(20);
    for (uint32_t i = 0; i < 60; ++i) { // off and on after 1 to 5 blocks, then on for 1 to 12
        setCVar("au.Hrtf.Enable", "0");
        run(1 + i % 5);
        setCVar("au.Hrtf.Enable", "1");
        run(1 + i % 12);
    }
    const Ears e = ears(all);
    MESSAGE("largest step ", largestStep(e.left), " and ", largestStep(e.right));
    CHECK(largestStep(e.left) <= 0.1f);
    CHECK(largestStep(e.right) <= 0.1f);
}

TEST_CASE("pause and resume inside a block: no click, and nothing old after the resume") {
    hrtfOn();
    for (const uint32_t rate : {44100u, 48000u, 24000u}) { // the 10 ms of a pause end after 57, 96 and 112 frames of a block
        CAPTURE(rate);
        auto audio = offline(rate);
        // A low tone, then from frame `rate` on silence: what is heard after a seek there is old.
        std::vector<float> sound(3 * rate);
        for (size_t i = 0; i < rate; ++i) {
            sound[i] = static_cast<float>(0.5 * std::cos(2 * std::numbers::pi * 100 * static_cast<double>(i) / rate));
        }
        const auto voice = audio->play(makePcm(*audio, sound, 1, rate), {.fadeInSeconds = 0.01f, .spatial = at(kRight)});
        REQUIRE(voice);
        std::vector<float> all;
        const HeapWatch heap;
        const auto run = [&](size_t frames) {
            audio->update(0.01);
            const auto out = renderFrames(*audio, frames);
            all.insert(all.end(), out.begin(), out.end());
            return ears(out);
        };
        run(1280);
        for (int i = 0; i < 12; ++i) { // at other places of the wave
            REQUIRE(audio->setPaused(*voice, true));
            run(1280);
            CHECK(energy(run(256).right) == 0);
            REQUIRE(audio->setPaused(*voice, false));
            run(static_cast<size_t>(128) * (5 + i));
        }
        const Ears e = ears(all);
        MESSAGE(rate, " Hz: largest step ", largestStep(e.right));
        CHECK(largestStep(e.left) <= 0.1f);
        CHECK(largestStep(e.right) <= 0.1f);

        REQUIRE(audio->setPaused(*voice, true));
        run(1280);
        REQUIRE(audio->seek(*voice, rate));
        REQUIRE(audio->setPaused(*voice, false));
        const Ears after = run(1280);
        MESSAGE("old sound after the resume: ", largestStep(after.right));
        CHECK(std::ranges::all_of(after.right, [](float v) { return std::fabs(v) < 1e-4f; }));
        CHECK(std::ranges::all_of(after.left, [](float v) { return std::fabs(v) < 1e-4f; }));
        CHECK(heap.calls() == 0);
        CHECK(testAllocationsInCallback() == 0);
    }
}

TEST_CASE("the rates of the HRTF, and the pan without one") {
    hrtfOn();
    for (const uint32_t rate : {24000u, 44100u, 48000u}) {
        CAPTURE(rate);
        const Ears e = heard(noise(4800), kRight, 4800, 0, rate);
        CHECK(energy(e.left) > 0); // the pan gives nothing to the left ear
        CHECK(energy(e.left) < energy(e.right));
        CHECK(testLog().empty());
    }
    SUBCASE("another rate") {
        const Ears e = heard(noise(4800), kRight, 4800, 0, 96000);
        CHECK(energy(e.left) < 1e-6 * energy(e.right));
    }
    SUBCASE("5.1") {
        auto audio = offline(kRate, 6);
        REQUIRE(audio->play(makePcm(*audio, noise(4800)), {.spatial = at(kRight)}));
        CHECK(energy(renderFrames(*audio, 4800)) > 0);
        audio->update(0.1);
        audio->update(0.1);
    }
    CHECK(testLogCount("3D sounds are panned") == 1); // once, not at every update
    CHECK(testLog().size() == 1);
}

TEST_CASE("2D sounds, and all sounds while it is off, are as without it") {
    hrtfOn();
    const std::vector<float> sound = noise(4800);
    const auto flat = [&](bool spatial) {
        auto audio = offline();
        REQUIRE(audio->play(makePcm(*audio, sound), {.pan = spatial ? 0.0f : 0.3f, .spatial = spatial ? std::optional(at(kRight)) : std::nullopt}));
        return renderFrames(*audio, 4800);
    };
    const std::vector<float> flatOn = flat(false), spaceOn = flat(true);
    setCVar("au.Hrtf.Enable", "0");
    CHECK(flat(false) == flatOn);
    CHECK(flat(true) != spaceOn);
    const Ears off = ears(flat(true));
    CHECK(largestDifference(off.right, sound) < 1e-6f); // hard right
}

TEST_CASE("stress: 64 moving voices, a device thread, switches meanwhile") {
    hrtfOn();
    auto [audio, fake] = make({.threadedWorker = true});
    REQUIRE(audio);
    std::atomic<bool> stop{false}, finite{true};
    const HeapWatch heap;
    std::thread device([&, fake = fake] {
        while (!stop.load()) {
            const std::vector<float> out = fake->pull(480);
            if (!allFinite(out)) {
                finite = false;
            }
            std::this_thread::yield();
        }
    });
    const SoundHandle sound = makePcm(*audio, noise(5000, 0.01f), 1, 44100);
    std::mt19937 random(15);
    const auto place = [&] {
        const auto x = [&] { return static_cast<float>(random() % 2000) / 100 - 10; };
        return Spatial{.position = {x(), x(), x()}};
    };
    std::vector<VoiceHandle> voices(64);
    for (int round = 0; round < 200; ++round) {
        for (VoiceHandle& v : voices) {
            if (audio->voiceState(v) != VoiceState::Playing && audio->voiceState(v) != VoiceState::Virtual) {
                const auto next = audio->play(sound, {.pitch = 0.5f + static_cast<float>(random() % 100) / 50, .spatial = place()});
                REQUIRE(next);
                v = *next;
            } else if (random() % 4 == 0) {
                audio->setSpatial(v, place());
            } else if (random() % 64 == 0) {
                audio->stop(v, 0.002f);
            }
        }
        if (round % 50 == 49) {
            setCVar("au.Hrtf.Enable", round % 100 == 49 ? "0" : "1");
        }
        if (round % 30 == 0) {
            setCVar("au.Hrtf.MaxVoices", round % 60 == 0 ? "4" : "32");
        }
        audio->update(0.005);
        (void)audio->takeEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    stop = true;
    device.join();
    CHECK(finite.load());
    CHECK(heap.calls() == 0);
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
}

TEST_SUITE_END();
