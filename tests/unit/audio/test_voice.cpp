// Echo cancellation, noise suppression and gain control of the microphone (plan F17 Task 16), only in a build with
// ENG_AUDIO_VOICE=ON. The signals are computed, FakeBackend is the microphone and the loudspeaker: nothing is opened or played.
#include <doctest/doctest.h>

#include "FakeBackend.h"

#include "audio/rt/PlayedTap.h"
#include "audio/voice/PlayedSignal.h"
#include "audio/voice/VoiceProcessor.h"
#include "core/CVar.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <random>
#include <thread>

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

namespace {

constexpr uint32_t kRate = 48000;

double rms(std::span<const float> x) {
    double sum = 0;
    for (const float v : x) {
        sum += double{v} * v;
    }
    return std::sqrt(sum / static_cast<double>(std::max<size_t>(x.size(), 1)));
}
double db(double ratio) {
    return 20 * std::log10(std::max(ratio, 1e-9));
}
double levelDb(std::span<const float> x) {
    return db(rms(x));
}
std::span<const float> part(const std::vector<float>& x, double from, double to, uint32_t rate = kRate) { // seconds
    return std::span(x).subspan(static_cast<size_t>(from * rate), static_cast<size_t>((to - from) * rate));
}

std::vector<float> scaled(std::vector<float> x, double factor) {
    for (float& v : x) {
        v *= static_cast<float>(factor);
    }
    return x;
}
std::vector<float> sum(std::vector<float> a, const std::vector<float>& b) {
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) {
        a[i] += b[i];
    }
    return a;
}

std::vector<float> whiteNoise(double seconds, double levelDecibel, uint32_t seed = 1, uint32_t rate = kRate) { // rms
    std::mt19937 random(seed);
    std::normal_distribution<float> normal(0, static_cast<float>(std::pow(10, levelDecibel / 20)));
    std::vector<float> out(static_cast<size_t>(seconds * rate));
    std::ranges::generate(out, [&] { return normal(random); });
    return out;
}

// Without what is above 6 kHz: a microphone at 16 kHz has such a filter, the computed one here has none.
std::vector<float> below6kHz(const std::vector<float>& x) {
    constexpr int kHalf = 64;
    std::vector<float> filter;
    for (int k = -kHalf; k <= kHalf; ++k) {
        const double at = std::numbers::pi * k;
        const double sinc = k == 0 ? 2 * 6000.0 / kRate : std::sin(at * 2 * 6000.0 / kRate) / at;
        filter.push_back(static_cast<float>(sinc * (0.5 + 0.5 * std::cos(at / (kHalf + 1)))));
    }
    std::vector<float> out(x.size());
    for (size_t i = filter.size(); i < x.size(); ++i) {
        for (size_t k = 0; k < filter.size(); ++k) {
            out[i] += filter[k] * x[i - k];
        }
    }
    return out;
}

// Speech-like: a voice around `voice` Hz with the harmonics of three formants, in syllables of 0.4 s with gaps of 0.4 s. The rms of a
// syllable is `levelDecibel`.
constexpr double kSyllable = 0.4, kPeriod = 0.8;
std::vector<float> speechLike(double seconds, double levelDecibel, uint32_t rate = kRate, double voice = 140) {
    std::vector<float> out(static_cast<size_t>(seconds * rate));
    double phase = 0;
    for (size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / rate;
        const double pitch = voice + 40 * std::sin(2 * std::numbers::pi * voice / 200 * t);
        phase += pitch / rate;
        const double inside = std::fmod(t, kPeriod);
        if (inside >= kSyllable) {
            continue;
        }
        const double edge = std::min({1.0, inside / 0.03, (kSyllable - inside) / 0.03});
        double v = 0;
        for (int h = 1; h * pitch < 3600; ++h) {
            const double f = h * pitch;
            const double formants = std::exp(-std::pow((f - 500) / 250, 2)) + 0.6 * std::exp(-std::pow((f - 1500) / 300, 2)) +
                                    0.35 * std::exp(-std::pow((f - 2500) / 350, 2)) + 0.02;
            v += formants * std::sin(2 * std::numbers::pi * h * phase + 1.7 * h * h);
        }
        out[i] = static_cast<float>(v * edge);
    }
    double energy = 0;
    size_t count = 0;
    for (size_t i = 0; i < out.size(); ++i) {
        if (std::fmod(static_cast<double>(i) / rate, kPeriod) < kSyllable) {
            energy += double{out[i]} * out[i];
            ++count;
        }
    }
    return scaled(std::move(out), std::pow(10, levelDecibel / 20) / std::sqrt(energy / static_cast<double>(std::max<size_t>(count, 1))));
}
// The levels of the syllables and of the gaps in a stretch, without 80 ms at each edge: the processing delays the signal a little.
struct Levels {
    double speech = 0, gap = 0;
};
Levels levelsOf(const std::vector<float>& x, double from, double to, uint32_t rate = kRate) {
    std::vector<float> speech, gap;
    for (auto i = static_cast<size_t>(from * rate); i < std::min(x.size(), static_cast<size_t>(to * rate)); ++i) {
        const double inside = std::fmod(static_cast<double>(i) / rate, kPeriod);
        if (inside > 0.08 && inside < kSyllable - 0.08) {
            speech.push_back(x[i]);
        } else if (inside > kSyllable + 0.08 && inside < kPeriod - 0.08) {
            gap.push_back(x[i]);
        }
    }
    return {levelDb(speech), levelDb(gap)};
}

std::vector<float> readAll(Capture& capture, uint32_t channels = 1) {
    std::vector<float> out(capture.available() * channels);
    CHECK(capture.read(out) == out.size() / channels);
    return out;
}
void append(std::vector<float>& to, const std::vector<float>& more) {
    to.insert(to.end(), more.begin(), more.end());
}

// `signal` through a microphone with these wishes, in pieces of 10 ms.
std::vector<float> throughMicrophone(const std::vector<float>& signal, const CaptureDesc& desc) {
    auto [audio, fake] = make();
    REQUIRE(audio);
    const auto mic = audio->openCapture(desc);
    REQUIRE(mic);
    std::vector<float> out;
    const size_t piece = size_t{desc.sampleRate / 100} * desc.channels;
    for (size_t at = 0; at + piece <= signal.size(); at += piece) {
        fake->feed(std::span(signal).subspan(at, piece));
        audio->update(0.01);
        append(out, readAll(**mic, desc.channels));
    }
    CHECK((*mic)->overruns() == 0);
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
    return out;
}

// A loudspeaker that the microphone hears: what the engine plays comes back at 0.3 after a delay, with `near` on top.
struct EchoRoom {
    double delaySeconds = 0.04;
    double echoGain = 0.3;
    uint32_t outputRate = kRate, captureRate = kRate;
    double clock = 1; // of the loudspeaker against that of the microphone
    std::vector<float> echo, heard; // what the microphone got of the echo, and what the host read
    std::function<void(Capture&, size_t tick)> during; // before each 10 ms

    void run(const std::vector<float>& played, CaptureDesc desc, const std::vector<float>& near = {}) {
        makeExact();
        auto [audio, fake] = make({.desc = {.sampleRate = outputRate}});
        REQUIRE(audio);
        desc.sampleRate = captureRate;
        const auto mic = audio->openCapture(desc);
        REQUIRE(mic);
        REQUIRE(audio->play(makePcm(*audio, played, 1, outputRate)));
        std::vector<float> speaker; // mono
        const uint32_t out10 = outputRate / 100, in10 = captureRate / 100;
        for (size_t tick = 0; (tick + 1) * out10 <= played.size(); ++tick) {
            if (during) {
                during(**mic, tick);
            }
            const std::vector<float> stereo = fake->pull(out10);
            for (size_t i = 0; i < out10; ++i) {
                speaker.push_back((stereo[2 * i] + stereo[2 * i + 1]) / 2);
            }
            std::vector<float> block(in10);
            for (size_t i = 0; i < in10; ++i) {
                const size_t n = tick * in10 + i;
                const double at = (static_cast<double>(n) / captureRate * clock - delaySeconds) * outputRate;
                if (at >= 0) {
                    const auto k = static_cast<size_t>(at);
                    const double f = at - static_cast<double>(k);
                    const double next = k + 1 < speaker.size() ? speaker[k + 1] : speaker[k];
                    block[i] = static_cast<float>(echoGain * (speaker[k] * (1 - f) + next * f));
                }
                echo.push_back(block[i]);
                if (n < near.size()) {
                    block[i] += near[n];
                }
            }
            fake->feed(block);
            audio->update(0.01);
            append(heard, readAll(**mic));
        }
        CHECK(testAllocationsInCallback() == 0);
        CHECK(testLogLinesInCallback() == 0);
    }
    double lowerBy(double from, double to) const { // dB
        return levelDb(part(echo, from, to, captureRate)) - levelDb(part(heard, from, to, captureRate));
    }
};

} // namespace

TEST_SUITE_BEGIN("audio.voice");

TEST_CASE("noise suppression: the noise in the gaps falls, the bursts stay") {
    const auto speech = speechLike(10, -20);
    const auto out = throughMicrophone(sum(speech, whiteNoise(10, -40)), {.noiseSuppression = true});
    REQUIRE(out.size() > 9.8 * kRate);
    const Levels in = levelsOf(sum(speech, whiteNoise(10, -40)), 4, 9.6), clean = levelsOf(out, 4, 9.6);
    MESSAGE("gaps ", in.gap, " -> ", clean.gap, " dB, bursts ", in.speech, " -> ", clean.speech, " dB");
    CHECK(in.gap == doctest::Approx(-40).epsilon(0.02));
    CHECK(in.gap - clean.gap >= 10);
    CHECK(std::abs(in.speech - clean.speech) < 2);
}

TEST_CASE("gain control: -40 dB reach -20 dB within 5 s, at every rate") {
    for (const uint32_t rate : {8000u, 16000u, 44100u, 48000u, 96000u}) {
        CAPTURE(rate);
        const auto out = throughMicrophone(speechLike(8, -40, rate), {.sampleRate = rate, .autoGain = true});
        const double after5 = levelsOf(out, 5, 6.4, rate).speech, after6 = levelsOf(out, 6.4, 7.9, rate).speech;
        MESSAGE(rate, " Hz: ", after5, " dB, then ", after6, " dB");
        CHECK(std::abs(after5 + 20) <= 3);
        CHECK(std::abs(after6 + 20) <= 3);
        CHECK(std::ranges::all_of(out, [](float v) { return std::abs(v) <= 1.0f; }));
    }
}

TEST_CASE("gain control: other sounds than that voice reach -20 dB within 5 s, too") {
    const auto syllables = [](std::vector<float> x) { // as speechLike: 0.4 s of sound, 0.4 s of silence, -40 dB inside
        for (size_t i = 0; i < x.size(); ++i) {
            const double inside = std::fmod(static_cast<double>(i) / kRate, kPeriod);
            x[i] *= static_cast<float>(inside < kSyllable ? std::min({1.0, inside / 0.03, (kSyllable - inside) / 0.03}) : 0.0);
        }
        return scaled(x, std::pow(10, (-40 - levelsOf(x, 0, 8).speech) / 20));
    };
    std::vector<float> breath = whiteNoise(8, -20, 21), music(8 * kRate);
    float low = 0;
    for (float& v : breath) { // noise without a pitch, falling above 500 Hz
        low += 0.063f * (v - low);
        v = low;
    }
    for (size_t i = 0; i < music.size(); ++i) { // a chord with a few harmonics
        for (const double hz : {220.0, 277.2, 329.6, 440.0}) {
            for (int h = 1; h <= 4; ++h) {
                music[i] += static_cast<float>(std::sin(2 * std::numbers::pi * hz * h * static_cast<double>(i) / kRate + h) / (h * h));
            }
        }
    }
    struct Row {
        const char* name;
        std::vector<float> signal;
    };
    for (const Row& row : {Row{"a high voice", speechLike(8, -40, kRate, 230)}, Row{"noise, falling from 500 Hz", syllables(breath)},
                           Row{"a chord", syllables(music)}}) {
        CAPTURE(std::string(row.name));
        const auto out = throughMicrophone(row.signal, {.autoGain = true});
        const double before = levelsOf(row.signal, 5, 6.4).speech, after = levelsOf(out, 5, 6.4).speech;
        MESSAGE(std::string(row.name), ": ", before, " -> ", after, " dB");
        CHECK(before == doctest::Approx(-40).epsilon(0.03));
        CHECK(std::abs(after + 20) <= 3);
    }
}

TEST_CASE("gain control: a loud voice comes down, a burst after a quiet one does not clip, silence stays silence") {
    const auto loud = throughMicrophone(speechLike(8, -6), {.autoGain = true});
    CHECK(levelsOf(loud, 5, 7.9).speech < -15);
    std::vector<float> both = speechLike(6, -40);
    append(both, speechLike(2, -8));
    CHECK(std::ranges::all_of(throughMicrophone(both, {.autoGain = true}), [](float v) { return std::abs(v) <= 1.0f; }));
    const auto silent = throughMicrophone(std::vector<float>(4 * kRate, 0.0f),
                                          {.echoCancellation = true, .noiseSuppression = true, .autoGain = true});
    CHECK(std::ranges::all_of(silent, [](float v) { return std::abs(v) < 1e-3f; }));
}

TEST_CASE("echo cancellation: 0.3 after 40 ms is 15 dB lower after 5 s") {
    SUBCASE("speech") {
        EchoRoom room;
        room.run(speechLike(8, -14), {.echoCancellation = true});
        const Levels in = levelsOf(room.echo, 5, 7.9), out = levelsOf(room.heard, 5, 7.9);
        MESSAGE("speech: ", in.speech, " -> ", out.speech, " dB; whole ", room.lowerBy(5, 7.9), " dB lower");
        CHECK(room.lowerBy(5, 7.9) >= 15);
    }
    SUBCASE("noise") {
        EchoRoom room;
        room.run(whiteNoise(8, -14), {.echoCancellation = true});
        MESSAGE("noise: ", room.lowerBy(5, 7.9), " dB lower");
        CHECK(room.lowerBy(5, 7.9) >= 15);
    }
    SUBCASE("another rate of the microphone") {
        EchoRoom room{.captureRate = 16000};
        room.run(below6kHz(whiteNoise(8, -14)), {.echoCancellation = true});
        MESSAGE("16000 Hz: ", room.lowerBy(5, 7.9), " dB lower");
        CHECK(room.lowerBy(5, 7.9) >= 15);
    }
    SUBCASE("two devices with two clocks: the echo path never stands still, so less is reached") {
        for (const double ppm : {20.0, 50.0, 100.0}) {
            EchoRoom room{.clock = 1 - ppm * 1e-6};
            room.run(speechLike(12, -14), {.echoCancellation = true});
            MESSAGE(ppm, " ppm: ", room.lowerBy(9, 11.9), " dB lower");
            CHECK(room.lowerBy(9, 11.9) >= 10); // the 15 dB of the plan are for one clock
        }
    }
    SUBCASE("without the wish the echo stays, so the test measures something") {
        EchoRoom room;
        room.run(whiteNoise(2, -14), {});
        CHECK(std::abs(room.lowerBy(1, 1.9)) < 0.1);
    }
}

TEST_CASE("echo cancellation: a delay of 250 ms, as of Bluetooth, is measured") {
    EchoRoom room{.delaySeconds = 0.25};
    room.run(speechLike(12, -14), {.echoCancellation = true});
    MESSAGE("250 ms: ", room.lowerBy(9, 11.9), " dB lower");
    CHECK(room.lowerBy(9, 11.9) >= 15);
}

TEST_CASE("echo cancellation: the user's own voice stays") {
    // The user speaks in the gaps of what is played.
    auto near = speechLike(12, -20, kRate, 210); // another voice
    near.insert(near.begin(), static_cast<size_t>(kSyllable * kRate), 0.0f);
    near.resize(12 * kRate);
    EchoRoom room;
    room.run(speechLike(12, -14), {.echoCancellation = true}, near);
    const Levels heard = levelsOf(room.heard, 6, 11.8); // `gap` is when the user speaks
    MESSAGE("own voice ", levelsOf(near, 6, 11.8).gap, " -> ", heard.gap, " dB, echo ", levelsOf(room.echo, 6, 11.8).speech, " -> ",
            heard.speech, " dB");
    CHECK(std::abs(heard.gap - levelsOf(near, 6, 11.8).gap) < 3);
    CHECK(heard.speech < levelsOf(room.echo, 6, 11.8).speech - 12);
}

TEST_CASE("appliedProcessing names what runs; without a wish nothing is touched") {
    struct Row {
        bool echo, noise, gain;
        const char* text;
    };
    for (const Row& row : {Row{true, false, false, "speexdsp: echo"}, {false, true, false, "speexdsp: noise"},
                           {false, false, true, "speexdsp: gain"}, {true, true, true, "speexdsp: echo, noise, gain"},
                           {false, false, false, "none"}}) {
        CAPTURE(row.text);
        auto [audio, fake] = make();
        REQUIRE(audio);
        const auto mic = audio->openCapture({.echoCancellation = row.echo, .noiseSuppression = row.noise, .autoGain = row.gain});
        REQUIRE(mic);
        CHECK((*mic)->appliedProcessing() == "none"); // it does not run yet
        audio->update(0.01);
        CHECK((*mic)->appliedProcessing() == row.text);
    }
    const auto in = whiteNoise(0.5, -10);
    CHECK((throughMicrophone(in, {}) == in));
}

TEST_CASE("stereo: the gain is the same on both sides") {
    const auto voice = speechLike(6, -34);
    std::vector<float> stereo;
    for (const float v : voice) {
        stereo.push_back(v);
        stereo.push_back(v / 4); // from the left
    }
    const auto out = throughMicrophone(stereo, {.channels = 2, .autoGain = true});
    std::vector<float> left, right;
    for (size_t i = 0; i + 1 < out.size(); i += 2) {
        left.push_back(out[i]);
        right.push_back(out[i + 1]);
    }
    CHECK(levelsOf(left, 4.8, 5.9).speech > -28); // it did something
    CHECK(levelsOf(left, 4.8, 5.9).speech - levelsOf(right, 4.8, 5.9).speech == doctest::Approx(db(4)).epsilon(0.01));
    const auto all = throughMicrophone(stereo, {.channels = 2, .echoCancellation = true, .noiseSuppression = true, .autoGain = true});
    CHECK(all.size() > 5.8 * 2 * kRate);
    CHECK(rms(all) > 0.01);
}

TEST_CASE("bad samples and every rate: finite output, whole blocks") {
    for (const uint32_t rate : {8000u, 11025u, 22050u, 44100u, 192000u}) {
        CAPTURE(rate);
        auto in = whiteNoise(1, -20, 3, rate);
        in[in.size() / 3] = std::numeric_limits<float>::quiet_NaN();
        in[in.size() / 2] = std::numeric_limits<float>::infinity();
        in[in.size() / 2 + 1] = -1e30f;
        const auto out =
            throughMicrophone(in, {.sampleRate = rate, .echoCancellation = true, .noiseSuppression = true, .autoGain = true});
        const uint32_t block = voiceBlockFrames(rate);
        CHECK(block * 1000 >= 7 * rate); // 8 to 16 ms
        CHECK(block * 1000 <= 16 * rate);
        CHECK(out.size() % block == 0);
        CHECK(out.size() + block + rate / 50 > in.size());
        CHECK(std::ranges::all_of(out, [](float v) { return std::isfinite(v) && std::abs(v) <= 1.0f; }));
    }
}

TEST_CASE("recording, level and loss: the readers get the processed signal, up to the last whole block") {
    const auto path = std::filesystem::temp_directory_path() /
                      ("eng_f17_voice_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".wav");
    const uint32_t block = voiceBlockFrames(kRate);
    for (const bool lost : {false, true}) {
        CAPTURE(lost);
        auto [audio, fake] = make();
        REQUIRE(audio);
        const auto mic = audio->openCapture({.noiseSuppression = true});
        REQUIRE(mic);
        REQUIRE((*mic)->startRecording({.path = path, .format = SampleFormat::Float32, .overwrite = true}));
        fake->feed(whiteNoise(0.5, -10)); // nothing is updated in between: the end takes what waits
        if (lost) {
            fake->loseCapture();
            audio->update(0.01);
            CHECK((*mic)->state() == CaptureState::Failed);
        }
        const auto info = (*mic)->stopRecording();
        REQUIRE(info);
        CHECK(info->frames == kRate / 2 / block * block);
        CHECK(info->overruns == 0);
        CHECK((*mic)->available() == info->frames);
        if (!lost) {
            CHECK((*mic)->level().peak > 0.01f);
        }
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

TEST_CASE("a processing that comes too late loses the newest frames and counts them") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    const auto mic = audio->openCapture({.ringSeconds = 0.5f, .noiseSuppression = true});
    REQUIRE(mic);
    fake->feed(whiteNoise(6, -30)); // no update: nobody processes
    audio->update(0.01);
    CHECK((*mic)->overruns() + (*mic)->available() <= 6 * kRate);
    CHECK((*mic)->overruns() + (*mic)->available() + voiceBlockFrames(kRate) > 6 * kRate);
    CHECK((*mic)->available() <= kRate / 2);
}

TEST_CASE("closed and opened again: the played signal is followed anew; Audio ends with the microphone open") {
    makeExact();
    auto [audio, fake] = make();
    REQUIRE(audio);
    REQUIRE(audio->play(makePcm(*audio, whiteNoise(1, -14)), {.loop = true}));
    for (int round = 0; round < 3; ++round) {
        const auto mic = audio->openCapture({.echoCancellation = true});
        REQUIRE(mic);
        for (int i = 0; i < 20; ++i) {
            (void)fake->pull(480);
            fake->feed(whiteNoise(0.01, -30));
            audio->update(0.01);
        }
        CHECK((*mic)->available() > 0);
        if (round < 2) {
            audio->closeCapture(*mic);
            (void)fake->pull(4800); // nobody listens
        }
    }
    CHECK(testAllocationsInCallback() == 0);
}

// ------------------------------------------------------------------------------- switches while it runs (Task 16b)

namespace {

void setCVar(const char* name, bool on) {
    REQUIRE(CVarRegistry::get().set(name, on ? "1" : "0", CVarSource::Code));
}

struct Step {
    MicProcessing on;
    const char* cvar;
    const char* text;
};
const std::array<Step, 3> kSteps{Step{{.echoCancellation = true}, "au.Mic.EchoCancellation", "speexdsp: echo"},
                                 Step{{.noiseSuppression = true}, "au.Mic.NoiseSuppression", "speexdsp: noise"},
                                 Step{{.autoGain = true}, "au.Mic.AutoGain", "speexdsp: gain"}};

// An open microphone: what it got and what the host read, sample beside sample.
struct LiveMicrophone {
    FakeAudio made = make();
    Capture* mic = nullptr;
    std::vector<float> in, out;

    explicit LiveMicrophone(const CaptureDesc& desc = {}) {
        REQUIRE(made.audio);
        const auto opened = made.audio->openCapture(desc);
        REQUIRE(opened);
        mic = *opened;
        made.audio->update(0.01);
    }
    void run(std::span<const float> signal) {
        for (size_t at = 0; at + 480 <= signal.size(); at += 480) {
            made.fake->feed(signal.subspan(at, 480));
            made.audio->update(0.01);
            append(out, readAll(*mic));
        }
        in.insert(in.end(), signal.begin(), signal.end() - static_cast<ptrdiff_t>(signal.size() % 480));
    }
    bool untouched(double from, double to) const {
        return out.size() >= static_cast<size_t>(to * kRate) && std::ranges::equal(part(in, from, to), part(out, from, to));
    }
};

std::vector<float> sine(double seconds, double hz, float amplitude) {
    std::vector<float> x(static_cast<size_t>(seconds * kRate));
    for (size_t i = 0; i < x.size(); ++i) {
        x[i] = static_cast<float>(amplitude * std::sin(2 * std::numbers::pi * hz * static_cast<double>(i) / kRate));
    }
    return x;
}
float largestStep(std::span<const float> x) {
    float step = 0;
    for (size_t i = 1; i < x.size(); ++i) {
        step = std::max(step, std::abs(x[i] - x[i - 1]));
    }
    return step;
}
std::vector<float> samplesOfWav(const std::filesystem::path& path) { // Float32
    std::ifstream file(path, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(file), {}};
    const size_t data = bytes.find("data");
    REQUIRE(data != std::string::npos);
    std::vector<float> out((bytes.size() - data - 8) / sizeof(float));
    std::memcpy(out.data(), bytes.data() + data + 8, out.size() * sizeof(float));
    return out;
}
std::filesystem::path newWav() {
    return std::filesystem::temp_directory_path() /
           ("eng_f17_switch_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".wav");
}

} // namespace

TEST_CASE("switches: each step on and off during a tone: no click, no lost frame, and off is untouched") {
    const auto tone = sine(4, 200, 0.5f); // its own steps are 0.013
    for (const Step& step : kSteps) {
        for (const bool byCvar : {false, true}) {
            CAPTURE(std::string(step.text));
            CAPTURE(byCvar);
            LiveMicrophone live;
            const auto path = newWav();
            REQUIRE(live.mic->startRecording({.path = path, .format = SampleFormat::Float32}));
            const auto turn = [&](bool on) {
                if (byCvar) {
                    setCVar(step.cvar, on);
                    live.made.audio->update(0);
                } else {
                    REQUIRE(live.mic->setProcessing(on ? step.on : MicProcessing{}));
                }
                CHECK(live.mic->appliedProcessing() == (on ? step.text : "none"));
            };
            const auto play = [&](double from, double to) { // whole hundredths of a second
                const auto first = static_cast<size_t>(std::lround(from * 100)) * 480, last = static_cast<size_t>(std::lround(to * 100)) * 480;
                live.run(std::span(tone).subspan(first, last - first));
            };
            play(0, 0.5);
            CHECK(live.untouched(0, 0.5));
            turn(true);
            play(0.5, 2);
            CHECK(live.out.size() + voiceBlockFrames(kRate) > live.in.size());
            CHECK_FALSE(live.untouched(1, 1.5)); // it did something
            turn(false);
            play(2, 2.5);
            CHECK(live.out.size() == live.in.size());
            CHECK(live.untouched(2.1, 2.5)); // the crossfade is over, and nothing is late
            for (int i = 0; i < 6; ++i) { // faster than a crossfade
                turn(i % 2 == 0);
                play(2.5 + 0.01 * i, 2.51 + 0.01 * i);
            }
            play(2.56, 4);
            CHECK(live.untouched(2.7, 4));
            const auto info = live.mic->stopRecording();
            REQUIRE(info);
            CHECK(info->overruns == 0);
            CHECK(info->frames == tone.size());
            CHECK(live.mic->overruns() == 0);
            CHECK((samplesOfWav(path) == live.out));
            MESSAGE(std::string(step.text), ": largest step ", largestStep(live.out));
            CHECK(largestStep(live.out) <= 0.1f);
            CHECK(live.made.fake->captureOpens == 1);
            CHECK(live.made.fake->captureCloses == 0);
            CHECK(testAllocationsInCallback() == 0);
            CHECK(testLogLinesInCallback() == 0);
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
    }
}

TEST_CASE("switches: all steps at once, stereo and other rates") {
    for (const uint32_t rate : {16000u, 44100u, 192000u}) {
        CAPTURE(rate);
        auto [audio, fake] = make();
        REQUIRE(audio);
        const auto mic = audio->openCapture({.sampleRate = rate, .channels = 2});
        REQUIRE(mic);
        std::vector<float> in, out;
        for (int tick = 0; tick < 150; ++tick) {
            if (tick == 30 || tick == 100) {
                const bool on = tick == 30;
                REQUIRE((*mic)->setProcessing({on, on, on}));
            }
            std::vector<float> block(size_t{rate / 100} * 2);
            for (size_t i = 0; i < block.size(); ++i) {
                const double t = static_cast<double>(in.size() + i) / 2 / rate;
                block[i] = static_cast<float>((i % 2 == 0 ? 0.4 : 0.2) * std::sin(2 * std::numbers::pi * 150 * t));
            }
            fake->feed(block);
            audio->update(0.01);
            append(in, block);
            append(out, readAll(**mic, 2));
        }
        REQUIRE(out.size() == in.size());
        const size_t whole = size_t{rate / 100} * 2;
        CHECK(std::equal(out.begin(), out.begin() + 30 * whole, in.begin()));
        CHECK(std::equal(out.begin() + 110 * whole, out.end(), in.begin() + 110 * whole));
        std::vector<float> left;
        for (size_t i = 0; i < out.size(); i += 2) {
            left.push_back(out[i]);
        }
        CHECK(largestStep(left) <= 0.1f);
    }
}

TEST_CASE("switches: each step acts alone") {
    SUBCASE("noise suppression on and off, without a change of the voice") {
        const auto in = sum(speechLike(14.4, -20), whiteNoise(14.4, -40));
        LiveMicrophone live;
        live.run(part(in, 0, 4));
        REQUIRE(live.mic->setProcessing({.noiseSuppression = true}));
        live.run(part(in, 4, 12));
        REQUIRE(live.mic->setProcessing({}));
        live.run(part(in, 12, 14.4));
        const Levels before = levelsOf(live.out, 0, 4), on = levelsOf(live.out, 8, 12);
        MESSAGE("gaps ", before.gap, " -> ", on.gap, " dB, bursts ", before.speech, " -> ", on.speech, " dB");
        CHECK(before.gap - on.gap >= 10);
        CHECK(std::abs(before.speech - on.speech) < 2);
        size_t best = 0; // how much later the processed signal is
        double most = 0;
        for (size_t late = 0; late <= 1024; ++late) {
            double same = 0;
            for (size_t i = 8 * kRate; i < 10 * kRate; ++i) {
                same += static_cast<double>(live.out[i]) * live.in[i - late];
            }
            if (same > most) {
                most = same;
                best = late;
            }
        }
        CHECK(best == voiceBlockFrames(kRate)); // docs/audio.md says so
        CHECK(live.untouched(0, 4));
        CHECK(live.untouched(12.1, 14.4));
    }
    SUBCASE("the gain that was reached stays while the others come and go") {
        const auto in = speechLike(16, -40);
        LiveMicrophone live({.autoGain = true});
        live.run(part(in, 0, 6.4));
        const double reached = levelsOf(live.out, 4.8, 6.4).speech;
        CHECK(std::abs(reached + 20) <= 3);
        double at = 6.4;
        for (const MicProcessing& now : {MicProcessing{.noiseSuppression = true, .autoGain = true}, {.autoGain = true},
                                         {.echoCancellation = true, .autoGain = true}, {.autoGain = true}}) {
            REQUIRE(live.mic->setProcessing(now));
            live.run(part(in, at, at + 1.6));
            const double level = levelsOf(live.out, at, at + 1.6).speech;
            MESSAGE(live.mic->appliedProcessing(), ": ", reached, " -> ", level, " dB");
            CHECK(std::abs(level - reached) < 2);
            at += 1.6;
        }
        REQUIRE(live.mic->setProcessing({}));
        live.run(part(in, at, 16));
        CHECK(live.untouched(at + 0.1, 15.9));
    }
}

TEST_CASE("switches: echo cancellation in the middle, off, and on again") {
    EchoRoom room;
    room.during = [](Capture& mic, size_t tick) {
        if (tick == 300 || tick == 1200) {
            REQUIRE(mic.setProcessing({.echoCancellation = true}));
        } else if (tick == 1000) {
            REQUIRE(mic.setProcessing({}));
        }
    };
    room.run(whiteNoise(19, -14), {});
    MESSAGE("off ", room.lowerBy(1, 3), ", on ", room.lowerBy(8, 10), ", off ", room.lowerBy(10.1, 12), ", on ", room.lowerBy(17, 18.9),
            " dB lower");
    CHECK(room.lowerBy(1, 3) == 0);
    CHECK(room.lowerBy(8, 10) >= 15);
    CHECK(room.lowerBy(10.1, 12) == 0);
    CHECK(room.lowerBy(17, 18.9) >= 15);
}

TEST_CASE("switches: CaptureDesc and the cvars at the start, then the last change counts") {
    setCVar("au.Mic.NoiseSuppression", true);
    auto [audio, fake] = make();
    REQUIRE(audio);
    fake->answerOpens = false;
    const auto opened = audio->openCapture({.autoGain = true});
    REQUIRE(opened);
    Capture& mic = **opened;
    CHECK(fake->capture->desc.noiseSuppression); // a browser gets them so
    CHECK(fake->capture->desc.autoGain);
    REQUIRE(mic.setProcessing({.noiseSuppression = true, .autoGain = true}));
    CHECK(mic.appliedProcessing() == "none"); // it does not run yet
    fake->emit({BackendEvent::Type::CaptureStarted, {}, {}});
    audio->update(0.01);
    CHECK(mic.appliedProcessing() == "speexdsp: noise, gain");
    REQUIRE(mic.setProcessing({.echoCancellation = true}));
    CHECK(mic.appliedProcessing() == "speexdsp: echo");
    audio->update(0.01);
    audio->update(0.01);
    CHECK(mic.appliedProcessing() == "speexdsp: echo"); // a cvar that nobody changed changes nothing
    setCVar("au.Mic.AutoGain", true);
    audio->update(0.01);
    CHECK(mic.appliedProcessing() == "speexdsp: echo, gain"); // and one that was changed changes its own step only
    setCVar("au.Mic.NoiseSuppression", false);
    audio->update(0.01);
    CHECK(mic.appliedProcessing() == "speexdsp: echo, gain");
    setCVar("au.Mic.AutoGain", false);
    audio->update(0.01);
    CHECK(mic.appliedProcessing() == "speexdsp: echo");
    fake->loseCapture();
    audio->update(0.01);
    setCVar("au.Mic.AutoGain", true);
    audio->update(0.01);
    CHECK(mic.state() == CaptureState::Failed);
    CHECK_FALSE(mic.setProcessing({}));
}

TEST_CASE("threads: switches while the devices run; the frames stay in order" * doctest::skip(!kThreads)) {
    makeExact();
    auto [audio, fake] = make({.threadedWorker = true});
    REQUIRE(audio);
    REQUIRE(audio->play(makePcm(*audio, whiteNoise(1, -20)), {.loop = true}));
    const auto signal = whiteNoise(4, -30, 9);
    for (int round = 0; round < 3; ++round) {
        const auto opened = audio->openCapture({.ringSeconds = 30}); // without a wish: the first switch moves the work to a thread
        REQUIRE(opened);
        Capture& mic = **opened;
        const auto path = newWav();
        REQUIRE(mic.startRecording({.path = path, .format = SampleFormat::Float32}));
        std::atomic<bool> stop{false};
        std::atomic<size_t> fed{0}, processed{0};
        std::thread input([&, fake = fake] {
            for (size_t at = 0; !stop;) {
                // Many times faster than a real microphone, but at most half a second ahead: the test is about the order, and a
                // sanitizer makes the processing slow.
                if (fed - processed < kRate / 2) {
                    fake->feed(std::span(signal).subspan(at, 480));
                    fed += 480;
                    at = (at + 480) % signal.size();
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
        std::thread output([&, fake = fake] {
            while (!stop) {
                (void)fake->pull(480);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
        std::mt19937 random(static_cast<uint32_t>(round));
        bool ok = true;
        std::vector<float> buffer(kRate);
        for (int i = 0; i < 60; ++i) {
            const auto bits = random();
            ok = ok && mic.setProcessing({(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0}).has_value();
            audio->update(0.005);
            processed += mic.read(buffer);
            std::this_thread::sleep_for(std::chrono::milliseconds(random() % 12));
        }
        ok = ok && mic.setProcessing({}).has_value();
        CHECK(ok);
        CHECK(mic.appliedProcessing() == "none");
        const size_t off = fed;
        const auto start = std::chrono::steady_clock::now();
        while (fed < off + kRate && std::chrono::steady_clock::now() - start < std::chrono::seconds(60)) {
            processed += mic.read(buffer);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        stop = true;
        input.join();
        output.join();
        const auto info = mic.stopRecording();
        REQUIRE(info);
        CHECK(info->overruns == 0);
        CHECK(info->frames == fed); // off: no block is left over
        const auto out = samplesOfWav(path);
        REQUIRE(out.size() == fed);
        bool same = true;
        for (size_t i = out.size() - kRate / 2; i < out.size(); ++i) {
            same = same && out[i] == signal[i % signal.size()];
        }
        CHECK(same);
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
        audio->closeCapture(&mic);
    }
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
}

// The two devices, the thread of the processing, the writer and the host at the same time: for ThreadSanitizer, and with the callbacks
// below RealtimeSanitizer.
TEST_CASE("threads: both devices run while the host records, monitors and closes" * doctest::skip(!kThreads)) {
    const auto path = std::filesystem::temp_directory_path() /
                      ("eng_f17_voice_t_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".wav");
    auto [audio, fake] = make({.threadedWorker = true});
    REQUIRE(audio);
    REQUIRE(audio->play(makePcm(*audio, whiteNoise(1, -20)), {.loop = true}));
    audio->update(0.01);
    for (int round = 0; round < 2; ++round) {
        const auto opened = audio->openCapture({.echoCancellation = true, .noiseSuppression = true, .autoGain = true});
        REQUIRE(opened);
        Capture* mic = *opened;
        std::atomic<bool> stop{false};
        std::atomic<uint64_t> fed{0};
        std::thread input([&, fake = fake] {
            const auto block = whiteNoise(0.01, -30);
            while (!stop) {
                fake->feed(block);
                fed += block.size();
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        });
        std::thread output([&, fake = fake] {
            while (!stop) {
                (void)fake->pull(480);
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        });
        bool ok = true;
        uint64_t read = 0;
        std::vector<float> buffer(kRate);
        for (int i = 0; i < 100; ++i) {
            if (i % 20 == 0) {
                ok = ok && mic->startRecording({.path = path, .overwrite = true}).has_value() && mic->setMonitor({}, 0.5f).has_value();
            }
            audio->update(0.005);
            read += mic->read(buffer);
            (void)mic->level();
            if (i % 20 == 15) {
                ok = ok && mic->stopRecording().has_value();
                mic->stopMonitor();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        stop = true;
        input.join();
        output.join();
        CHECK(ok);
        const auto start = std::chrono::steady_clock::now();
        while (read + mic->overruns() + voiceBlockFrames(kRate) <= fed && std::chrono::steady_clock::now() - start < std::chrono::seconds(20)) {
            read += mic->read(buffer);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        CHECK(read + mic->overruns() + voiceBlockFrames(kRate) > fed); // the thread took everything without an update
        CHECK(read + mic->overruns() <= fed);
        CHECK(mic->appliedProcessing() == "speexdsp: echo, noise, gain");
        if (round == 0) {
            audio->closeCapture(mic);
        } // else Audio ends with it
    }
    audio.reset();
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

// ------------------------------------------------------------------------------------------ PlayedSignal

namespace {

// The mixer and a microphone with a delay, in blocks of 10 ms, without the rest of the library. `late(second)`: is there output now?
struct Line {
    rt::PlayedTap tap{kRate};
    PlayedSignal signal{tap, kRate, kRate};
    std::vector<float> sound = whiteNoise(4, -20, 7);
    std::vector<float> speaker; // by the clock of the microphone; 0 while nothing is played
    uint64_t played = 0;
    size_t moves = 0;
    static constexpr uint32_t kBlock = 480;

    void run(double seconds, double delaySeconds, bool output = true) {
        for (int n = static_cast<int>(seconds * 100); n > 0; --n) {
            std::vector<float> stereo(2 * kBlock);
            for (uint32_t i = 0; i < kBlock; ++i) {
                const float v = output ? sound[played++ % sound.size()] : 0.0f;
                stereo[2 * i] = stereo[2 * i + 1] = v;
                speaker.push_back(v);
            }
            for (uint32_t at = 0; output && at < kBlock; at += 96) {
                tap.write(stereo.data() + 2 * at, 96, 2);
            }
            const auto delay = static_cast<size_t>(delaySeconds * kRate);
            std::vector<float> heard(kBlock), reference(kBlock);
            for (uint32_t i = 0; i < kBlock; ++i) {
                const size_t k = speaker.size() - kBlock + i;
                heard[i] = k >= delay ? 0.3f * speaker[k - delay] : 0.0f;
            }
            signal.receive(kBlock);
            moves += signal.next(heard.data(), reference.data(), kBlock);
            reference_.insert(reference_.end(), reference.begin(), reference.end());
        }
    }
    // By how much the reference is ahead of the echo now, in seconds; negative = it comes too late. Empty: it is not that signal.
    std::optional<double> ahead(double delaySeconds) const {
        const size_t end = reference_.size() - 1000;
        const auto delay = static_cast<ptrdiff_t>(delaySeconds * kRate);
        for (ptrdiff_t shift = -4800; shift <= 9600; ++shift) { // reference[i] == speaker[i - delay + shift]
            bool same = true;
            for (size_t i = end; same && i < end + 50; ++i) {
                same = std::abs(reference_[i] - speaker[i - delay + shift]) < 1e-6f;
            }
            if (same) {
                return static_cast<double>(shift) / kRate;
            }
        }
        return std::nullopt;
    }
    std::vector<float> reference_;
};

} // namespace

TEST_CASE("played signal: a short delay needs no move, a long one is found, a pause of the output is survived") {
    Line line;
    line.tap.listen(true);
    line.run(3, 0.04);
    CHECK(line.moves == 0);
    CHECK(line.ahead(0.04) == doctest::Approx(0.04).epsilon(0.01));
    line.run(4, 0.3); // the user takes a Bluetooth headset
    CHECK(line.moves == 1);
    auto ahead = line.ahead(0.3);
    REQUIRE(ahead);
    MESSAGE("ahead by ", *ahead * 1000, " ms");
    CHECK(*ahead > 0.002);
    CHECK(*ahead < 0.03);
    line.run(2, 0.3, false); // the output is suspended, the microphone is not
    line.run(4, 0.3);
    ahead = line.ahead(0.3);
    REQUIRE(ahead);
    CHECK(*ahead > 0);
    CHECK(*ahead < PlayedSignal::kEchoSeconds);
    line.run(4, 0.02); // back
    ahead = line.ahead(0.02);
    REQUIRE(ahead);
    CHECK(*ahead > 0);
    CHECK(*ahead < 0.03);
}

TEST_CASE("played signal: nobody listens, nothing is kept; noise that is no echo moves nothing") {
    rt::PlayedTap tap(kRate);
    const std::vector<float> block(2 * 128, 0.5f);
    std::vector<float> out(1000);
    tap.write(block.data(), 128, 2);
    CHECK(tap.read(out.data(), 1000) == 0);
    tap.listen(true);
    tap.write(block.data(), 128, 2);
    REQUIRE(tap.read(out.data(), 1000) == 128);
    CHECK(out[0] == 0.5f);
    CHECK(out[127] == 0.5f);

    PlayedSignal signal(tap, kRate, kRate);
    const auto played = whiteNoise(6, -20, 11), other = whiteNoise(6, -20, 12);
    size_t moves = 0;
    std::vector<float> stereo(960), reference(480);
    for (size_t at = 0; at + 480 <= played.size(); at += 480) {
        for (size_t i = 0; i < 480; ++i) {
            stereo[2 * i] = stereo[2 * i + 1] = played[at + i];
        }
        tap.write(stereo.data(), 120, 2);
        tap.write(stereo.data() + 240, 120, 2);
        tap.write(stereo.data() + 480, 120, 2);
        tap.write(stereo.data() + 720, 120, 2);
        signal.receive(480);
        moves += signal.next(other.data() + at, reference.data(), 480);
    }
    CHECK(moves == 0);
}

TEST_CASE("played signal: two clocks that differ by 0.1 % for 90 s: the echo stays in reach") {
    rt::PlayedTap tap(kRate);
    tap.listen(true);
    PlayedSignal signal(tap, kRate, kRate);
    const auto sound = whiteNoise(4, -20, 5);
    for (const double ratio : {1.001, 0.999}) { // frames that are played for each one of the microphone
        CAPTURE(ratio);
        double due = 0;
        uint64_t played = 0, captured = 0;
        std::vector<float> stereo(2 * 128), heard(480), reference(480);
        int bad = 0, blocks = 0;
        for (int n = 0; n < 9000; ++n) {
            for (due += 480 * ratio; due >= 128; due -= 128) {
                for (uint32_t i = 0; i < 128; ++i) {
                    stereo[2 * i] = stereo[2 * i + 1] = sound[played++ % sound.size()];
                }
                tap.write(stereo.data(), 128, 2);
            }
            double newest = 0;
            for (uint32_t i = 0; i < 480; ++i) {
                const double at = static_cast<double>(captured + i) * ratio - 0.05 * kRate;
                newest = at;
                heard[i] = at < 0 ? 0.0f : 0.3f * sound[static_cast<uint64_t>(at) % sound.size()];
            }
            captured += 480;
            signal.receive(480);
            (void)signal.next(heard.data(), reference.data(), 480);
            if (n > 1000 && n % 100 == 0) { // where in the sound is the reference now?
                ++blocks;
                const auto at = static_cast<int64_t>(newest);
                bool found = false;
                for (int64_t ahead = 0; !found && ahead < static_cast<int64_t>(PlayedSignal::kEchoSeconds * kRate); ++ahead) {
                    bool same = true;
                    for (int i = 0; same && i < 20; ++i) {
                        // not at the end of the block, where a slower output leaves a gap of a sample or two
                        same = std::abs(reference[400 + i] - sound[static_cast<uint64_t>(at - 79 + i + ahead) % sound.size()]) < 1e-6f;
                    }
                    found = same;
                }
                bad += !found;
            }
        }
        MESSAGE(bad, " of ", blocks, " looks without the echo in reach");
        CHECK(bad <= blocks / 20); // while it moves
    }
}

TEST_SUITE_END();
