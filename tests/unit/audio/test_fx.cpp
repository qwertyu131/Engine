// Effects and ducking (plan F17 Task 4): the classes of rt/fx directly, then the public interface through the mixer.
#include <doctest/doctest.h>

#include "AudioTestUtil.h"

#include "audio/rt/fx/Biquad.h"
#include "audio/rt/fx/Delay.h"
#include "audio/rt/fx/Dynamics.h"
#include "audio/rt/fx/Reverb.h"
#include "core/CVar.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

TEST_SUITE_BEGIN("audio.fx");

namespace {

using Type = FilterDesc::Type;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();
constexpr float kCeiling = 0.89125094f; // -1 dB

// In blocks, as the mixer does it.
void run(rt::IEffect& effect, std::vector<float>& samples, uint32_t channels = 1) {
    const size_t frames = samples.size() / channels;
    for (size_t at = 0; at < frames; at += rt::kBlockFrames) {
        effect.process(samples.data() + at * channels, static_cast<uint32_t>(std::min<size_t>(frames - at, rt::kBlockFrames)),
                       channels);
    }
}

std::vector<float> processed(const EffectDesc& desc, std::vector<float> samples, uint32_t channels = 1, uint32_t rate = 48000) {
    const auto effect = rt::makeEffect(desc, rate, channels);
    REQUIRE(effect);
    run(*effect, samples, channels);
    return samples;
}

std::vector<float> impulse(size_t frames) {
    std::vector<float> out(frames);
    out[0] = 1;
    return out;
}

std::vector<float> sine(double hz, size_t frames, double amplitude = 1, double rate = 48000) {
    std::vector<float> out(frames);
    for (size_t k = 0; k < frames; ++k) {
        out[k] = static_cast<float>(amplitude * std::sin(2 * std::numbers::pi * hz * static_cast<double>(k) / rate));
    }
    return out;
}

std::vector<float> noise(size_t frames, uint32_t seed) { // -0.5 to 0.5
    std::vector<float> out(frames);
    for (float& v : out) {
        seed = seed * 1664525 + 1013904223;
        v = static_cast<float>(seed >> 8) / (1 << 24) - 0.5f;
    }
    return out;
}

double gainDb(const std::vector<float>& response, double hz, double rate = 48000) {
    std::complex<double> sum = 0;
    for (size_t k = 0; k < response.size(); ++k) {
        sum += double{response[k]} * std::polar(1.0, -2 * std::numbers::pi * hz * static_cast<double>(k) / rate);
    }
    return 20 * std::log10(std::max(std::abs(sum), 1e-12));
}

double filterDb(const FilterDesc& desc, double hz, uint32_t rate = 48000, size_t frames = 4096) {
    return gainDb(processed(desc, impulse(frames), 1, rate), hz, rate);
}

float peak(const std::vector<float>& s) {
    float p = 0;
    for (float v : s) {
        p = std::max(p, std::fabs(v));
    }
    return p;
}

float largestStep(const std::vector<float>& s) {
    float step = 0;
    for (size_t k = 1; k < s.size(); ++k) {
        step = std::max(step, std::fabs(s[k] - s[k - 1]));
    }
    return step;
}

bool finite(const std::vector<float>& s) {
    return std::ranges::all_of(s, [](float v) { return std::isfinite(v); });
}

std::vector<float> channel(const std::vector<float>& interleaved, size_t index, size_t channels) {
    std::vector<float> out;
    for (size_t i = index; i < interleaved.size(); i += channels) {
        out.push_back(interleaved[i]);
    }
    return out;
}

std::vector<float> interleave(const std::vector<std::vector<float>>& channels) {
    std::vector<float> out;
    for (size_t k = 0; k < channels[0].size(); ++k) {
        for (const auto& c : channels) {
            out.push_back(c[k]);
        }
    }
    return out;
}

double energy(const std::vector<float>& s) {
    double e = 0;
    for (float v : s) {
        e += double{v} * v;
    }
    return e;
}

// Schroeder: the energy that is still to come, from -5 to -35 dB, as the time for 60 dB.
double decaySeconds(const std::vector<float>& s, double rate = 48000) {
    std::vector<double> left(s.size() + 1);
    for (size_t k = s.size(); k > 0; --k) {
        left[k - 1] = left[k] + double{s[k - 1]} * s[k - 1];
    }
    const auto frameAt = [&](double db) {
        const double limit = left[0] * std::pow(10, db / 10);
        return static_cast<double>(std::ranges::find_if(left, [&](double e) { return e < limit; }) - left.begin());
    };
    return (frameAt(-35) - frameAt(-5)) * 2 / rate;
}

std::unique_ptr<Audio> offline(AudioDesc desc = {}) { // no makeExact: a test that needs it calls it before
    desc.output = Output::Offline;
    auto audio = Audio::create(desc);
    REQUIRE(audio);
    return std::move(*audio);
}

VoiceHandle start(Audio& a, std::vector<float> mono, const PlayDesc& desc = {}) {
    const auto voice = a.play(makePcm(a, std::move(mono)), desc);
    REQUIRE_MESSAGE(voice, voice.error().message);
    return *voice;
}

std::vector<float> left(Audio& a, size_t frames) {
    return channel(renderFrames(a, frames), 0, a.channels());
}

} // namespace

// ----------------------------------------------------------------------------------------------- filters

TEST_CASE("low-pass") {
    const FilterDesc desc{.type = Type::LowPass, .hz = 1000};
    CHECK(std::fabs(filterDb(desc, 1000) + 3.0103) <= 0.01);
    CHECK(std::fabs(filterDb(desc, 100) + 0.0004) <= 0.01);
    CHECK(std::fabs(filterDb(desc, 10000) + 42.738) <= 0.05);
    // rt::biquadCoefficients, which the voices use, is the same filter.
    rt::BiquadState state;
    const auto c = rt::biquadCoefficients(desc, 48000);
    auto response = impulse(4096);
    for (float& v : response) {
        v = state.step(c, v);
    }
    CHECK(std::fabs(gainDb(response, 1000) + 3.0103) <= 0.01);
    CHECK(std::fabs(gainDb(response, 10000) + 42.738) <= 0.05);
}

TEST_CASE("high-pass, band-pass, notch, peak, shelves") {
    CHECK(std::fabs(filterDb({.type = Type::HighPass, .hz = 1000}, 1000) + 3.0103) <= 0.01);
    CHECK(std::fabs(filterDb({.type = Type::HighPass, .hz = 1000}, 20000)) <= 0.01);
    CHECK(filterDb({.type = Type::HighPass, .hz = 1000}, 10) < -75);
    CHECK(std::fabs(filterDb({.type = Type::BandPass, .hz = 1000, .q = 2}, 1000)) <= 0.01);
    CHECK(filterDb({.type = Type::BandPass, .hz = 1000, .q = 2}, 100) < -20);
    CHECK(filterDb({.type = Type::Notch, .hz = 1000}, 1000) < -60);
    CHECK(std::fabs(filterDb({.type = Type::Notch, .hz = 1000}, 20)) <= 0.01);
    const FilterDesc up{.type = Type::Peak, .hz = 1000, .q = 1, .gainDb = 6};
    CHECK(std::fabs(filterDb(up, 1000) - 6) <= 0.01);
    CHECK(std::fabs(filterDb(up, 20)) <= 0.01);
    const FilterDesc low{.type = Type::LowShelf, .hz = 1000, .gainDb = 6}, high{.type = Type::HighShelf, .hz = 1000, .gainDb = -9};
    CHECK(std::fabs(filterDb(low, 10) - 6) <= 0.01);
    CHECK(std::fabs(filterDb(low, 1000) - 3) <= 0.01);
    CHECK(std::fabs(filterDb(low, 22000)) <= 0.01);
    CHECK(std::fabs(filterDb(high, 22000) + 9) <= 0.01);
    CHECK(std::fabs(filterDb(high, 10)) <= 0.01);
}

TEST_CASE("a filter at the ends of its range") {
    // 20 Hz at 192 kHz: with coefficients in single precision this is off by decibels.
    CHECK(std::fabs(filterDb({.type = Type::LowPass, .hz = 20}, 20, 192000, 192000) + 3.0103) <= 0.01);
    for (const FilterDesc& desc : {FilterDesc{.hz = 1e9f}, FilterDesc{.hz = -5}, FilterDesc{.hz = 1000, .q = 0},
                                   FilterDesc{.type = Type::Peak, .q = -1, .gainDb = 1e30f},
                                   FilterDesc{.type = Type::HighShelf, .hz = 1e9f, .gainDb = -1e30f}}) {
        CHECK(finite(processed(desc, noise(48000, 1))));
    }
    CHECK(std::fabs(filterDb({.hz = 1e9f}, 0.49 * 48000) + 3.0103) <= 0.01); // clamped to 0.49 x the rate
}

// ------------------------------------------------------------------------------------------------- delay

TEST_CASE("delay") {
    const DelayDesc desc{.seconds = 0.01f, .feedback = 0.5f, .wet = 1, .dry = 0};
    const auto out = processed(desc, impulse(1921));
    std::vector<float> want(1921);
    want[480] = 1;
    want[960] = 0.5f;
    want[1440] = 0.25f;
    want[1920] = 0.125f;
    CHECK(out == want);
    auto dry = desc;
    dry.dry = 0.5f;
    want[0] = 0.5f;
    CHECK(processed(dry, impulse(1921)) == want);
}

TEST_CASE("delay: the ends of its range") {
    const auto far = processed(DelayDesc{.seconds = 100, .feedback = 0, .wet = 1, .dry = 0}, impulse(200000));
    CHECK(far[192000] == 1.0f); // 4 s
    CHECK(energy(far) == 1);
    const auto near = processed(DelayDesc{.seconds = -1, .feedback = 0, .wet = 1, .dry = 0}, impulse(100));
    CHECK(near[1] == 1.0f); // one frame
    const auto loud = processed(DelayDesc{.seconds = 0.01f, .feedback = 5, .wet = 1, .dry = 0}, impulse(48000));
    CHECK(loud[960] == 0.95f);
    CHECK(peak(loud) == 1.0f);
}

// ------------------------------------------------------------------------------------------------ reverb

TEST_CASE("reverb") {
    const auto out = processed(ReverbDesc{.rt60 = 1, .preDelay = 0, .damping = 0, .wet = 1, .dry = 0}, impulse(6 * 48000));
    CHECK(decaySeconds(out) == doctest::Approx(1.0).epsilon(0.1));
    CHECK(peak(out) <= 1.0f);
    CHECK(peak(out) > 0.05f);
    CHECK(peak({out.begin() + 5 * 48000, out.end()}) < 1e-6f);
    CHECK(energy(out) == doctest::Approx(1).epsilon(0.3)); // as loud as the dry sound, for any rt60
    CHECK(energy(processed(ReverbDesc{.rt60 = 4, .damping = 0, .wet = 1, .dry = 0}, impulse(10 * 48000))) ==
          doctest::Approx(1).epsilon(0.3));
}

TEST_CASE("reverb: length, damping, pre-delay, other rates") {
    CHECK(decaySeconds(processed(ReverbDesc{.rt60 = 3, .damping = 0, .wet = 1, .dry = 0}, impulse(10 * 48000))) ==
          doctest::Approx(3.0).epsilon(0.1));
    CHECK(decaySeconds(processed(ReverbDesc{.rt60 = 1, .damping = 0, .wet = 1, .dry = 0}, impulse(4 * 16000), 1, 16000), 16000) ==
          doctest::Approx(1.0).epsilon(0.1));
    const ReverbDesc open{.rt60 = 1, .preDelay = 0.1f, .damping = 0, .wet = 1, .dry = 0};
    ReverbDesc damped = open;
    damped.damping = 1;
    const auto bright = processed(open, impulse(96000)), dark = processed(damped, impulse(96000));
    CHECK(gainDb(dark, 12000) < gainDb(bright, 12000) - 20); // high tones are gone sooner
    const auto first = std::ranges::find_if(bright, [](float v) { return v != 0; }) - bright.begin();
    const auto direct = processed(ReverbDesc{.rt60 = 1, .preDelay = 0, .damping = 0, .wet = 1, .dry = 0}, impulse(96000));
    const auto early = std::ranges::find_if(direct, [](float v) { return v != 0; }) - direct.begin();
    CHECK(first - early == 4800);
    for (const ReverbDesc& desc : {ReverbDesc{.rt60 = 0}, ReverbDesc{.rt60 = 1e30f, .preDelay = 1e30f, .damping = -4, .wet = 1e30f}}) {
        CHECK(finite(processed(desc, noise(48000, 2))));
    }
}

// ---------------------------------------------------------------------------------------------- dynamics

TEST_CASE("compressor") {
    const CompressorDesc desc{.thresholdDb = -20, .ratio = 4};
    const auto out = processed(desc, std::vector<float>(48000, 0.39810717f)); // -8 dB
    CHECK(out.back() == doctest::Approx(0.14125375).epsilon(0.005));         // -17 dB
    CHECK(out[0] > 0.39f);                                                   // the attack takes time
    const std::vector<float> quiet = sine(440, 4800, 0.09);
    CHECK(processed(desc, quiet) == quiet); // below the threshold nothing changes
    auto louder = desc;
    louder.makeupDb = 6;
    CHECK(processed(louder, std::vector<float>(48000, 0.39810717f)).back() == doctest::Approx(0.14125375 * 1.99526).epsilon(0.005));

    // Back in the release time: after `release` the reduction is 1/e of what it was.
    std::vector<float> falling(144000, 0.39810717f);
    std::fill(falling.begin() + 48000, falling.end(), 0.01f);
    const auto released = processed(desc, falling);
    CHECK(20 * std::log10(released[48000 + 4800] / 0.01f) == doctest::Approx(-9 / std::numbers::e).epsilon(0.02));
    CHECK(released.back() == 0.01f);
}

TEST_CASE("limiter: never above the ceiling") {
    const LimiterDesc desc{};
    std::vector<float> samples(48000);
    SUBCASE("single samples") {
        for (size_t k = 100; k < samples.size(); k += k % 977 + 1) {
            samples[k] = k % 2 ? 2.0f : -2.0f;
        }
    }
    SUBCASE("steps") {
        for (size_t k = 0; k < samples.size(); ++k) {
            samples[k] = k / 3000 % 2 ? 2.0f : 0.25f;
        }
    }
    SUBCASE("50 Hz sine") { samples = sine(50, 48000, 2); }
    SUBCASE("noise") {
        samples = noise(48000, 3);
        for (float& v : samples) {
            v *= 37;
        }
    }
    SUBCASE("a huge value") { samples[5000] = 3e38f; }
    const auto out = processed(desc, samples);
    CHECK(finite(out));
    CHECK(peak(out) <= kCeiling);
    CHECK((peak(out) > 0.5f * kCeiling || peak(samples) > 1e30f));
}

TEST_CASE("limiter: below the ceiling it only delays, by 240 frames") {
    CHECK(rt::limiterDelayFrames(48000) == 240);
    CHECK(rt::limiterDelayFrames(96000) == 480);
    const auto input = sine(440, 10000, 0.5);
    std::vector<float> want(240);
    want.insert(want.end(), input.begin(), input.end() - 240);
    CHECK(processed(LimiterDesc{}, input) == want);
    CHECK(processed(LimiterDesc{}, std::vector<float>(1000, 0.5f))[240] == 0.5f);

    // After a loud part the gain comes back to exactly 1.
    std::vector<float> mixed(96000, 0.5f);
    std::fill(mixed.begin(), mixed.begin() + 4800, 4.0f);
    const auto out = processed(LimiterDesc{}, mixed);
    CHECK(out[4800 + 240] < 0.3f);
    CHECK(out.back() == 0.5f);
    CHECK(largestStep({out.begin() + 4800 + 241, out.end()}) < 0.01f);
}

TEST_CASE("ducker") {
    rt::Ducker ducker;
    ducker.prepare(48000);
    CHECK(ducker.gain(1.0f) == 1.0f); // nothing is set
    ducker.set(DuckDesc{});           // 12 dB, 0.05 s, 0.3 s
    CHECK(ducker.gain(0.005f) == 1.0f); // below -40 dB
    float before = 1, gain = 1;
    const auto blocks = [&](double seconds, float trigger) {
        for (int i = 0; i < static_cast<int>(std::ceil(seconds * 48000 / rt::kBlockFrames)); ++i) {
            gain = ducker.gain(trigger);
            CHECK(std::fabs(gain - before) < 0.08f); // no jump
            before = gain;
        }
    };
    blocks(0.25, 0.5f);
    CHECK(gain == doctest::Approx(0.2512).epsilon(0.01));
    blocks(1.5, 0);
    CHECK(gain == 1.0f); // exactly: the mixer then leaves it out
    blocks(0.25, 0.5f);
    ducker.set(std::nullopt);
    blocks(0.1, 0.5f);
    CHECK(gain < 0.9f); // still on its way
    blocks(0.3, 0.5f);
    CHECK(gain == 1.0f);
    ducker.set(DuckDesc{.depthDb = 6, .attack = 0, .release = 0});
    CHECK(ducker.gain(0.5f) == doctest::Approx(0.5012).epsilon(0.001));
    CHECK(ducker.gain(0) == 1.0f);
}

// --------------------------------------------------------------------------------------------- all effects

TEST_CASE("a parameter change makes no step") {
    struct Change {
        EffectDesc from, to;
    };
    const std::vector<Change> changes{
        {FilterDesc{.hz = 200}, FilterDesc{.hz = 10000}},
        {FilterDesc{.hz = 20000}, FilterDesc{.hz = 50}},
        {FilterDesc{.type = Type::Peak, .hz = 100}, FilterDesc{.type = Type::Peak, .hz = 100, .q = 4, .gainDb = 6}},
        {FilterDesc{.type = Type::LowPass, .hz = 1000}, FilterDesc{.type = Type::HighPass, .hz = 1000}},
        {FilterDesc{.type = Type::Notch, .hz = 100}, FilterDesc{.type = Type::LowShelf, .hz = 300, .gainDb = 6}},
        {DelayDesc{.seconds = 0.25f}, DelayDesc{.seconds = 0.1f, .feedback = 0.1f, .wet = 1, .dry = 0.2f}},
        {ReverbDesc{}, ReverbDesc{.rt60 = 0.2f, .preDelay = 0.1f, .damping = 0, .wet = 1, .dry = 0}},
        {CompressorDesc{}, CompressorDesc{.thresholdDb = -6, .ratio = 20, .attack = 0, .release = 0, .makeupDb = 3}},
        {LimiterDesc{}, LimiterDesc{.ceilingDb = -9, .release = 0.001f}},
    };
    const auto input = sine(100, 48000);
    for (const Change& change : changes) {
        for (const int every : {1000, 1}) { // one change, then one in each block
            CAPTURE(every);
            CAPTURE(&change - changes.data());
            const auto effect = rt::makeEffect(change.from, 48000, 1);
            auto out = input;
            for (size_t block = 0; block < 375; ++block) {
                if (block > 180 && block % every == 0) {
                    effect->set(block / every % 2 ? change.from : change.to);
                } else if (block == 180) {
                    effect->set(change.to);
                }
                effect->process(out.data() + block * rt::kBlockFrames, rt::kBlockFrames, 1);
            }
            CHECK(finite(out));
            CHECK(largestStep({out.begin() + 4800, out.end()}) <= 0.05f);
            if (every > 1) { // and it arrives: the same as an effect that had this description all the time
                const auto want = processed(change.to, input);
                float difference = 0;
                for (size_t k = 47000; k < want.size(); ++k) {
                    difference = std::max(difference, std::fabs(want[k] - out[k]));
                }
                CHECK(difference < 0.02f);
            }
        }
    }
}

TEST_CASE("a filter whose move changes b2 only") {
    // At a quarter of the rate with q 0.5 the band-pass and the notch differ in b2 alone, so nothing else shows the move.
    const auto effect = rt::makeEffect(FilterDesc{.type = Type::BandPass, .hz = 12000, .q = 0.5f}, 48000, 1);
    std::vector<float> out(9600, 1.0f);
    std::vector<float> settle(960, 1.0f);
    run(*effect, settle);
    effect->set(FilterDesc{.type = Type::Notch, .hz = 12000, .q = 0.5f});
    run(*effect, out);
    CHECK(out.back() == doctest::Approx(1));
    CHECK(largestStep(out) < 0.004f); // 1 in 480 frames is 0.0021 per frame
}

TEST_CASE("a description of another kind changes nothing") {
    const std::vector<EffectDesc> all{FilterDesc{}, DelayDesc{}, ReverbDesc{}, CompressorDesc{}, LimiterDesc{}};
    const auto input = noise(14400, 5);
    for (const EffectDesc& desc : all) {
        const auto effect = rt::makeEffect(desc, 48000, 1);
        for (const EffectDesc& other : all) {
            if (other.index() != desc.index()) {
                effect->set(other);
            }
        }
        auto out = input;
        run(*effect, out);
        CHECK((out == processed(desc, input)));
        CHECK((out != input));
        // reset forgets the signal
        effect->reset();
        auto again = input;
        run(*effect, again);
        CHECK((again == out));
    }
}

TEST_CASE("1, 2, 6 and 8 channels") {
    for (const uint32_t channels : {1u, 2u, 6u, 8u}) {
        CAPTURE(channels);
        std::vector<std::vector<float>> inputs;
        for (uint32_t c = 0; c < channels; ++c) {
            inputs.push_back(noise(4800, 10 + c));
        }
        const auto input = interleave(inputs);
        for (const EffectDesc& desc : {EffectDesc{FilterDesc{.hz = 3000}}, EffectDesc{DelayDesc{.seconds = 0.02f}}}) { // independent
            const auto out = processed(desc, input, channels);
            for (uint32_t c = 0; c < channels; ++c) {
                CHECK(channel(out, c, channels) == processed(desc, inputs[c]));
            }
        }
        // One gain for all channels, so the image does not move: the loud last channel lowers the first one.
        std::vector<std::vector<float>> levels(channels, std::vector<float>(48000, 0.05f));
        levels.back().assign(48000, 0.8f);
        const float reduction = processed(CompressorDesc{.thresholdDb = -20, .ratio = 4}, levels.back()).back() / 0.8f;
        auto out = processed(CompressorDesc{.thresholdDb = -20, .ratio = 4}, interleave(levels), channels);
        CHECK(out[out.size() - channels] == doctest::Approx(levels.front().back() * reduction).epsilon(1e-4));
        levels.back().assign(48000, 1.78250188f);
        out = processed(LimiterDesc{}, interleave(levels), channels);
        CHECK(out[out.size() - channels] == doctest::Approx(levels.front().back() / 2).epsilon(1e-4));
        // The room is one: a sound on the left is heard on all channels, except the LFE channel.
        std::vector<std::vector<float>> hit(channels, std::vector<float>(48000));
        hit[0][0] = 1;
        const auto room = processed(ReverbDesc{.wet = 1, .dry = 0}, interleave(hit), channels);
        CHECK(peak(room) <= 1.0f);
        for (uint32_t c = 0; c < channels; ++c) {
            CHECK((energy(channel(room, c, channels)) > 0.01) == !(channels > 2 && c == 3));
        }
    }
}

TEST_CASE("cleanSamples") {
    std::vector<float> samples{0.5f, kNan, -kInf, kInf, -2.0f, -kNan, 3e38f};
    CHECK(rt::cleanSamples(samples.data(), static_cast<uint32_t>(samples.size())) == 5);
    CHECK(samples == std::vector<float>{0.5f, 0, 0, 0, -2.0f, 0, 0}); // 3e38 would be infinity after the next filter
    CHECK(rt::cleanSamples(samples.data(), static_cast<uint32_t>(samples.size())) == 0);
}

#ifndef __EMSCRIPTEN__ // WebAssembly has no such state (Effect.cpp)
TEST_CASE("denormal numbers are zero inside the scope only") {
    volatile float small = std::numeric_limits<float>::min();
    volatile float half = 0.5f;
    CHECK(small * half != 0.0f);
    {
        const rt::DenormalScope scope;
        CHECK(small * half == 0.0f);
        {
            const rt::DenormalScope inner;
            CHECK(small * half == 0.0f);
        }
        CHECK(small * half == 0.0f); // the state of the scope around it
    }
    CHECK(small * half != 0.0f);
}
#endif

// ------------------------------------------------------------------------------- through the public interface

TEST_CASE("a tail that has faded away leaves no denormal numbers: they cost up to eight times the time") {
    for (const EffectDesc& effect : {EffectDesc{DelayDesc{}}, EffectDesc{ReverbDesc{}},
                                     EffectDesc{FilterDesc{.type = FilterDesc::Type::LowPass, .hz = 800}},
                                     EffectDesc{FilterDesc{.type = FilterDesc::Type::HighPass, .hz = 800}}}) {
        CAPTURE(effect.index());
        const auto a = offline();
        const auto bus = a->createBus("fx");
        REQUIRE(bus);
        REQUIRE(a->addEffect(*bus, effect));
        std::vector<float> hit(4800);
        hit[0] = 0.9f;
        const auto sound = a->createSound({.samples = hit});
        REQUIRE(sound);
        REQUIRE(a->play(*sound, {.bus = *bus}));
        std::vector<float> out(size_t{48000} * a->channels());
        for (int second = 0; second < 40; ++second) {
            REQUIRE(a->render(out));
            REQUIRE(std::ranges::none_of(out, [](float x) { return std::fpclassify(x) == FP_SUBNORMAL; }));
        }
        CHECK(peak(out) < 1e-15f); // the tail is over
    }
}

TEST_CASE("the master limiter: the last step, 240 frames later") {
    const auto a = offline();
    CHECK(a->outputLatencyFrames() == 240);
    start(*a, std::vector<float>(20000, 0.5f));
    auto out = left(*a, 5000);
    CHECK(std::ranges::all_of(out.begin(), out.begin() + 240, [](float v) { return v == 0.0f; }));
    CHECK(std::ranges::all_of(out.begin() + 240, out.end(), [](float v) { return v == 0.5f; }));
    start(*a, std::vector<float>(20000, 3.0f));
    REQUIRE(a->setBusVolume({}, 2)); // before the limiter
    out = left(*a, 10000);
    CHECK(peak(out) <= kCeiling);
    CHECK(peak(out) > 0.89f);
}

TEST_CASE("addEffect, setEffect, removeEffect") {
    makeExact();
    const auto a = offline();
    const uint32_t base = rt::IEffect::alive();
    const auto bus = a->createBus("music");
    REQUIRE(bus);
    start(*a, std::vector<float>(200000, 0.5f), {.bus = *bus});
    const DelayDesc half{.seconds = 0.001f, .feedback = 0, .wet = 0, .dry = 0.5f};
    const auto first = a->addEffect(*bus, half);
    const auto second = a->addEffect(*bus, LimiterDesc{.ceilingDb = -20});
    const auto third = a->addEffect({}, half); // on the master
    REQUIRE((first && second && third));
    CHECK(*first != *second);
    CHECK(rt::IEffect::alive() == base + 3);
    CHECK(left(*a, 9600).back() == doctest::Approx(0.05).epsilon(1e-4)); // in order: 0.25 limited to 0.1, then 0.5
    CHECK(a->setEffect(*first, DelayDesc{.feedback = 0, .wet = 0, .dry = 0.125f}));
    CHECK(left(*a, 48000).back() == doctest::Approx(0.03125).epsilon(1e-4));
    CHECK_FALSE(a->setEffect(*first, ReverbDesc{})); // the kind stays

    a->removeEffect(*second);
    CHECK_FALSE(a->setEffect(*second, LimiterDesc{}));
    a->removeEffect(*second);
    CHECK(rt::IEffect::alive() == base + 3); // until the callback let go of it
    left(*a, 128);
    a->update(0);
    CHECK(rt::IEffect::alive() == base + 2);
    a->removeEffect(*first);
    a->removeEffect(*third);
    left(*a, 128);
    CHECK(left(*a, 128).back() == 0.5f);
    a->update(0);
    CHECK(rt::IEffect::alive() == base);
    const auto next = a->addEffect(*bus, half);
    REQUIRE(next);
    CHECK((*next != *first && *next != *second && *next != *third)); // an id is never used again
}

TEST_CASE("addEffect, setEffect, setDuck: wrong use") {
    const auto a = offline();
    const auto bus = a->createBus("b"), other = a->createBus("c");
    REQUIRE((bus && other));
    CHECK(a->addEffect(BusHandle{999}, FilterDesc{}).error().message == "audio: unknown bus");
    const auto effect = a->addEffect(*bus, FilterDesc{});
    REQUIRE(effect);
    a->update(0);
    const size_t waiting = implOf(*a).commands.waiting();
    for (const float bad : {kNan, kInf, -kInf}) {
        const std::vector<EffectDesc> descs{
            FilterDesc{.hz = bad},     FilterDesc{.q = bad},          FilterDesc{.gainDb = bad},  DelayDesc{.seconds = bad},
            DelayDesc{.feedback = bad}, DelayDesc{.wet = bad},         DelayDesc{.dry = bad},      ReverbDesc{.rt60 = bad},
            ReverbDesc{.preDelay = bad}, ReverbDesc{.damping = bad},    ReverbDesc{.wet = bad},     ReverbDesc{.dry = bad},
            CompressorDesc{.thresholdDb = bad}, CompressorDesc{.ratio = bad}, CompressorDesc{.attack = bad},
            CompressorDesc{.release = bad}, CompressorDesc{.makeupDb = bad}, LimiterDesc{.ceilingDb = bad}, LimiterDesc{.release = bad}};
        for (const EffectDesc& desc : descs) {
            const auto refused = a->addEffect(*bus, desc);
            REQUIRE_FALSE(refused);
            CHECK(refused.error().exitCode == 2);
            CHECK_FALSE(a->setEffect(*effect, desc));
        }
        CHECK_FALSE(a->setDuck(*bus, DuckDesc{.trigger = *other, .thresholdDb = bad}));
        CHECK_FALSE(a->setDuck(*bus, DuckDesc{.trigger = *other, .depthDb = bad}));
        CHECK_FALSE(a->setDuck(*bus, DuckDesc{.trigger = *other, .attack = bad}));
        CHECK_FALSE(a->setDuck(*bus, DuckDesc{.trigger = *other, .release = bad}));
    }
    CHECK_FALSE(a->setDuck(BusHandle{999}, DuckDesc{.trigger = *other}));
    CHECK_FALSE(a->setDuck(*bus, DuckDesc{.trigger = BusHandle{999}}));
    CHECK_FALSE(a->setDuck(*bus, DuckDesc{.trigger = *bus})); // it would switch itself on and off
    CHECK(implOf(*a).commands.waiting() == waiting);
    for (int i = 1; i < 8; ++i) {
        REQUIRE(a->addEffect(*bus, FilterDesc{}));
    }
    const auto ninth = a->addEffect(*bus, FilterDesc{});
    REQUIRE_FALSE(ninth);
    CHECK(ninth.error().exitCode == 2);
    a->removeEffect(*effect); // a place at once, before the callback did it
    CHECK(a->addEffect(*bus, FilterDesc{}));
    CHECK(a->addEffect(*other, FilterDesc{}));
}

TEST_CASE("a bus that is destroyed frees its effects") {
    makeExact();
    const auto a = offline();
    const uint32_t base = rt::IEffect::alive();
    const auto bus = a->createBus("b"), other = a->createBus("c");
    REQUIRE((bus && other));
    const auto effect = a->addEffect(*bus, DelayDesc{});
    REQUIRE((effect && a->addEffect(*bus, ReverbDesc{}) && a->addEffect(*other, FilterDesc{})));
    left(*a, 128);
    a->destroyBus(*bus);
    CHECK_FALSE(a->setEffect(*effect, DelayDesc{}));
    left(*a, 128);
    a->update(0);
    CHECK(rt::IEffect::alive() == base + 1);
    const auto again = a->createBus("d"); // the same slot, with room for 8
    REQUIRE(again);
    for (int i = 0; i < 8; ++i) {
        CHECK(a->addEffect(*again, FilterDesc{}));
    }
}

TEST_CASE("Audio frees its effects when it ends, also those that never came back") { // plan D11
    const uint32_t before = rt::IEffect::alive();
    auto a = offline();
    const uint32_t base = rt::IEffect::alive(); // with the master limiter
    std::vector<float> out(2 * rt::kBlockFrames);
    for (int i = 0; i < 9000; ++i) { // no update: 4096 events in the queue, 4096 in the mixer, the others are dropped
        const auto effect = a->addEffect({}, FilterDesc{});
        REQUIRE(effect);
        a->removeEffect(*effect);
        if (i % 1000 == 999) {
            REQUIRE(a->render(out));
        }
    }
    CHECK(rt::IEffect::alive() == base + 9000);
    for (int i = 0; i < 4; ++i) {
        a->update(0);
        REQUIRE(a->render(out));
    }
    CHECK(rt::IEffect::alive() == base + 9000 - 2 * 4096);
    REQUIRE(a->addEffect({}, ReverbDesc{})); // one in use
    REQUIRE(a->render(out));
    REQUIRE(a->addEffect({}, ReverbDesc{})); // one that the callback never saw
    a.reset();
    CHECK(rt::IEffect::alive() == before);
}

TEST_CASE("duck") {
    makeExact();
    const auto a = offline();
    const auto music = a->createBus("music"), speech = a->createBus("speech");
    REQUIRE((music && speech));
    start(*a, std::vector<float>(480000, 0.5f), {.bus = *music});
    REQUIRE(a->setDuck(*music, DuckDesc{.trigger = *speech}));
    CHECK(left(*a, 4800).back() == 0.5f);
    const VoiceHandle talk = start(*a, std::vector<float>(480000, 0.125f), {.bus = *speech});
    auto out = left(*a, 12000); // 0.25 s
    CHECK(out.back() == doctest::Approx(0.125 + 0.5 * 0.2512).epsilon(0.01));
    CHECK(largestStep({out.begin() + 128, out.end()}) < 0.001f); // the start of the speech itself is a step
    a->stop(talk);
    out = left(*a, 72000); // 1.5 s
    CHECK(largestStep({out.begin() + 128, out.end()}) < 0.001f);
    CHECK(out.back() == 0.5f);

    SUBCASE("a trigger that is destroyed lets go") {
        start(*a, std::vector<float>(480000, 0.125f), {.bus = *speech});
        left(*a, 12000);
        a->destroyBus(*speech); // the speech goes to the master
        CHECK(left(*a, 72000).back() == 0.625f);
    }
    SUBCASE("switched off, and on again later: the old level of the trigger does not count") {
        const VoiceHandle more = start(*a, std::vector<float>(480000, 0.125f), {.bus = *speech});
        left(*a, 12000);
        CHECK(a->setDuck(*music, std::nullopt));
        CHECK(left(*a, 72000).back() == 0.625f);
        a->stop(more);
        left(*a, 480);
        REQUIRE(a->setDuck(*music, DuckDesc{.trigger = *speech, .attack = 0}));
        out = left(*a, 1000);
        CHECK(std::ranges::all_of(out, [](float v) { return v == 0.5f; }));
    }
}

TEST_CASE("a bad sample is counted and does not stay in an effect") {
    makeExact();
    const auto a = offline();
    const auto bus = a->createBus("b");
    REQUIRE(bus);
    REQUIRE(a->addEffect(*bus, FilterDesc{.type = Type::Peak, .hz = 100, .gainDb = 60}));
    REQUIRE(a->addEffect(*bus, DelayDesc{.seconds = 0.01f}));
    REQUIRE(a->addEffect(*bus, ReverbDesc{.rt60 = 0.1f}));
    REQUIRE(a->addEffect(*bus, CompressorDesc{}));
    REQUIRE(a->addEffect(*bus, LimiterDesc{}));
    std::vector<float> samples(200, 0.25f);
    samples[10] = kNan;
    samples[20] = kInf;
    start(*a, samples, {.bus = *bus});
    auto out = renderFrames(*a, 512);
    CHECK(finite(out));
    CHECK(implOf(*a).counters.badSamples.load() == 4); // left and right
    start(*a, std::vector<float>(256, 9e29f), {.bus = *bus}); // finite, but not after the first filter
    CHECK(finite(renderFrames(*a, 4 * 48000)));
    start(*a, std::vector<float>(48000, 0.25f), {.bus = *bus});
    out = renderFrames(*a, 24000);
    CHECK(finite(out));
    CHECK(peak({out.end() - 2000, out.end()}) > 0.05f); // the bus sounds again
    CHECK(peak(out) < 100.0f);
}

TEST_CASE("no allocation, lock or log: all effects on 8 buses, changes in every block") {
    const auto a = offline();
    const std::vector<EffectDesc> kinds{FilterDesc{}, DelayDesc{}, ReverbDesc{}, CompressorDesc{}, LimiterDesc{}};
    std::vector<BusHandle> buses;
    std::vector<EffectHandle> effects;
    for (int i = 0; i < 8; ++i) {
        buses.push_back(*a->createBus("bus", i % 3 ? buses.back() : BusHandle{}));
        for (const EffectDesc& kind : kinds) {
            const auto effect = a->addEffect(buses.back(), kind);
            REQUIRE(effect);
            effects.push_back(*effect);
        }
    }
    for (int i = 0; i < 16; ++i) {
        start(*a, noise(4801, 40 + i), {.bus = buses[i % 8], .volume = 0.1f, .loop = true});
    }
    std::vector<float> out(2 * rt::kBlockFrames);
    float loudest = 0;
    for (int block = 0; block < 300; ++block) {
        const float x = static_cast<float>(block % 10) / 10;
        CHECK(a->setEffect(effects[(block % 8) * 5], FilterDesc{.type = static_cast<Type>(block % 7), .hz = 100 + 9000 * x}));
        CHECK(a->setEffect(effects[(block % 8) * 5 + 1], DelayDesc{.seconds = x, .feedback = x}));
        CHECK(a->setEffect(effects[(block % 8) * 5 + 2], ReverbDesc{.rt60 = 0.1f + x, .preDelay = x / 10}));
        CHECK(a->setEffect(effects[(block % 8) * 5 + 3], CompressorDesc{.thresholdDb = -40 * x}));
        CHECK(a->setEffect(effects[(block % 8) * 5 + 4], LimiterDesc{.ceilingDb = -10 * x}));
        CHECK(a->setDuck(buses[block % 8], block % 3 ? std::optional(DuckDesc{.trigger = buses[(block + 1) % 8]}) : std::nullopt));
        const auto extra = a->addEffect(buses[block % 8], kinds[block % 5]);
        REQUIRE(extra);
        REQUIRE(a->render(out));
        a->removeEffect(*extra);
        a->update(0);
        CHECK(finite(out));
        loudest = std::max(loudest, peak(out));
    }
    CHECK(loudest > 0.01f);
    CHECK(loudest <= kCeiling);
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
    CHECK(implOf(*a).counters.badSamples.load() == 0);
}

TEST_SUITE_END();
