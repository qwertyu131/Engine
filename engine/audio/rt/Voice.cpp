#include "audio/rt/Voice.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace eng::audio::rt {
namespace {

// Speakers in the order of a WAV file.
enum Speaker : uint8_t { Mono, L, R, C, Lfe, BL, BR, BC, SL, SR };

constexpr std::array<std::array<Speaker, kMaxChannels>, kMaxChannels + 1> kLayouts{{
    {},
    {Mono},
    {L, R},
    {L, R, C},
    {L, R, BL, BR},
    {L, R, C, BL, BR},
    {L, R, C, Lfe, SL, SR},
    {L, R, C, Lfe, BC, SL, SR},
    {L, R, C, Lfe, BL, BR, SL, SR},
}};

constexpr float kHalfPower = 0.70710678f;

bool isLeft(Speaker s) noexcept {
    return s == L || s == BL || s == SL;
}
bool isRight(Speaker s) noexcept {
    return s == R || s == BR || s == SR;
}

} // namespace

ChannelGains panLaw(float pan, uint32_t inputs, uint32_t outputs) noexcept {
    ChannelGains gains;
    gains.fill(1);
    if (pan == 0 || outputs < 2) {
        return gains;
    }
    const float angle = (pan + 1) * std::numbers::pi_v<float> / 4;
    float left = std::numbers::sqrt2_v<float> * std::max(std::cos(angle), 0.0f);
    float right = std::numbers::sqrt2_v<float> * std::sin(angle);
    if (inputs > 1) {
        left = std::min(left, 1.0f);
        right = std::min(right, 1.0f);
    }
    for (uint32_t o = 0; o < outputs; ++o) {
        const Speaker s = kLayouts[outputs][o];
        gains[o] = isLeft(s) ? left : isRight(s) ? right : std::min(left, right); // the middle is silent at a hard side
    }
    return gains;
}

ChannelMap channelMap(uint32_t inputs, uint32_t outputs) noexcept {
    ChannelMap map;
    const auto& in = kLayouts[inputs];
    if (outputs == 1 && inputs > 1) { // the average of the stereo mix
        const ChannelMap stereo = channelMap(inputs, 2);
        for (uint32_t i = 0; i < inputs; ++i) {
            map.gain[0][i] = (stereo.gain[0][i] + stereo.gain[1][i]) / 2;
        }
        return map;
    }
    const auto add = [&](Speaker to, uint32_t from, float gain) {
        for (uint32_t o = 0; o < outputs; ++o) {
            if (kLayouts[outputs][o] == to) {
                map.gain[o][from] = gain;
                return true;
            }
        }
        return false;
    };
    for (uint32_t i = 0; i < inputs; ++i) {
        const Speaker s = in[i];
        if (s == Mono) {
            for (uint32_t o = 0; o < outputs; ++o) {
                map.gain[o][i] = 1;
            }
            continue;
        }
        if (add(s, i, 1) || s == Lfe) { // without a speaker of its own the LFE is dropped
            continue;
        }
        switch (s) {
        case BL:
            if (!add(SL, i, 1)) {
                add(L, i, kHalfPower);
            }
            break;
        case BR:
            if (!add(SR, i, 1)) {
                add(R, i, kHalfPower);
            }
            break;
        case SL: add(L, i, kHalfPower); break;
        case SR: add(R, i, kHalfPower); break;
        case C:
            add(L, i, kHalfPower);
            add(R, i, kHalfPower);
            break;
        case BC:
            if (!add(outputs == 8 ? BL : SL, i, kHalfPower)) {
                add(L, i, 0.5f);
            }
            if (!add(outputs == 8 ? BR : SR, i, kHalfPower)) {
                add(R, i, 0.5f);
            }
            break;
        default: break;
        }
    }
    return map;
}

void Voice::play(const cmd::PlayVoice& c, uint32_t outputs) noexcept {
    const bool wasListed = listed;
    *this = {};
    listed = wasListed;
    id = c.voice;
    active = true;
    real = c.real;
    paused = c.paused;
    spatial = c.spatial;
    placement = c.placement;
    bus = c.bus;
    channels = c.channels;
    sampleRate = c.sampleRate;
    atClock = c.atClock;
    source.start({c.memory, c.stream, c.channels, c.loop, c.loopStart, c.loopEnd}, c.startFrame);
    volume.jump(c.volume);
    pitch.jump(c.pitch);
    running.jump(c.paused ? 0.0f : 1.0f);
    mixed.jump(c.real ? 1.0f : 0.0f);
    if (c.fadeInFrames > 0) {
        fadeIn.jump(0);
        fadeIn.moveTo(1, c.fadeInFrames);
    }
    pan = c.pan;
    if (!spatial) {
        movePan(panLaw(pan, c.channels, outputs), 0);
    }
}

void Voice::movePan(const ChannelGains& target, uint32_t frames) noexcept {
    if (panMove.left() == 0 && target == panTo) {
        return;
    }
    const float t = panMove.value();
    for (uint32_t o = 0; o < kMaxChannels; ++o) {
        panFrom[o] = t == 1 ? panTo[o] : panFrom[o] + (panTo[o] - panFrom[o]) * t;
    }
    panTo = target;
    panMove.jump(0);
    panMove.moveTo(1, frames);
}

void VoiceStatus::write(const Values& v) noexcept {
    const uint32_t odd = version.load(std::memory_order_relaxed) + 1;
    version.store(odd, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    generation.store(v.generation, std::memory_order_relaxed);
    seeks.store(v.seeks, std::memory_order_relaxed);
    ended.store(v.ended, std::memory_order_relaxed);
    volume.store(v.volume, std::memory_order_relaxed);
    from.store(v.from, std::memory_order_relaxed);
    step.store(v.step, std::memory_order_relaxed);
    first.store(v.first, std::memory_order_relaxed);
    frames.store(v.frames, std::memory_order_relaxed);
    version.store(odd + 1, std::memory_order_release);
}

VoiceStatus::Values VoiceStatus::read() const noexcept {
    for (;;) { // a write takes some nanoseconds, once per block
        const uint32_t before = version.load(std::memory_order_acquire);
        Values v;
        v.generation = generation.load(std::memory_order_relaxed);
        v.seeks = seeks.load(std::memory_order_relaxed);
        v.ended = ended.load(std::memory_order_relaxed);
        v.volume = volume.load(std::memory_order_relaxed);
        v.from = from.load(std::memory_order_relaxed);
        v.step = step.load(std::memory_order_relaxed);
        v.first = first.load(std::memory_order_relaxed);
        v.frames = frames.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (before % 2 == 0 && version.load(std::memory_order_relaxed) == before) {
            return v;
        }
    }
}

} // namespace eng::audio::rt
