#include "audio/rt/Mixer.h"

#include "audio/rt/Spatial.h"
#include "audio/rt/fx/Biquad.h"

#include <algorithm>
#include <cmath>
#include <variant>

namespace eng::audio::rt {
namespace {

constexpr float kMaxPitch = 8;           // with Doppler: Audio's streams hold no more (soundsFill)
constexpr float kNoLowPassHz = 20000;    // SpatialResult::lowPassHz
constexpr size_t kSpareSlots = 256;

bool sounds(const Voice& v) noexcept { // is mixed in the next block, if it has begun
    return (v.real || v.mixed.value() > 0) && !(v.paused && v.running.left() == 0);
}

void addScaled(float* out, uint32_t outChannels, const float* in, uint32_t inChannels, const float* gain, float scale,
               uint32_t frames) noexcept {
    for (uint32_t k = 0; k < frames; ++k) {
        out[size_t{k} * outChannels] += in[size_t{k} * inChannels] * gain[k] * scale;
    }
}

} // namespace

uint32_t voiceSlots(uint32_t virtualVoices) noexcept {
    return virtualVoices + static_cast<uint32_t>(std::min<size_t>(virtualVoices, kSpareSlots));
}

uint32_t rampFrames(uint32_t sampleRate) noexcept {
    return sampleRate / 100;
}

Mixer::Mixer(const MixerDesc& desc)
    : desc_(desc), ramp_(rampFrames(desc.sampleRate)), voices_(voiceSlots(desc.virtualVoices)), status_(voices_.size()),
      list_(voices_.size()), limiter_(makeEffect(LimiterDesc{}, desc.sampleRate, desc.channels)),
      busMix_(size_t{kMaxBuses} * kBlockFrames * desc.channels), work_(size_t{Resampler::kWorkFrames + 1} * kMaxChannels),
      waiting_(voices_.size() + kMaxBuses + kEventCapacity) {
    for (Bus& b : buses_) {
        b.reset(desc.sampleRate, desc.channels);
    }
    buses_[0].used = true;
    for (uint32_t inputs = 1; inputs <= kMaxChannels; ++inputs) {
        maps_[inputs] = channelMap(inputs, desc.channels);
    }
}

// ----------------------------------------------------------------------------------------------- events

void Mixer::emit(const EngineEvent& event) noexcept {
    if (waitingCount_ == 0 && desc_.events->push(event)) {
        return;
    }
    // Every voice slot and bus has one event at most, so there is always room for them. Effects and binaurals have none of their
    // own: after 4096 in the queue and 4096 here, while nobody calls Audio::update, their owner keeps the next ones to its end
    // (plan D11).
    const bool other = !std::holds_alternative<evt::VoiceEnded>(event) && !std::holds_alternative<evt::BusReleased>(event);
    if (other && waitingOthers_ == kEventCapacity) {
        return;
    }
    waitingOthers_ += other;
    waiting_[(waitingFirst_ + waitingCount_++) % waiting_.size()] = event;
}

void Mixer::emitWaiting() noexcept {
    while (waitingCount_ > 0 && desc_.events->push(waiting_[waitingFirst_])) {
        const EngineEvent& event = waiting_[waitingFirst_];
        waitingOthers_ -= !std::holds_alternative<evt::VoiceEnded>(event) && !std::holds_alternative<evt::BusReleased>(event);
        waitingFirst_ = (waitingFirst_ + 1) % waiting_.size();
        --waitingCount_;
    }
}

// --------------------------------------------------------------------------------------------- commands

void Mixer::apply(const Command& command) noexcept {
    emitWaiting(); // also while the output stands and nobody calls renderBlock
    std::visit([this](const auto& c) { on(c); }, command);
}

Voice* Mixer::find(VoiceId id) noexcept {
    Voice* v = id.slot < voices_.size() ? &voices_[id.slot] : nullptr;
    return v && v->active && v->id == id ? v : nullptr;
}

Bus* Mixer::bus(uint32_t slot) noexcept {
    return slot < kMaxBuses && buses_[slot].used ? &buses_[slot] : nullptr;
}

void Mixer::on(const cmd::PlayVoice& c) noexcept {
    if (c.voice.slot >= voices_.size()) {
        return;
    }
    Voice& v = voices_[c.voice.slot];
    if (v.active) {
        end(v);
    }
    v.play(c, desc_.channels);
    v.bus = bus(c.bus) ? c.bus : 0;
    if (!v.listed) {
        v.listed = true;
        list_[listed_++] = c.voice.slot;
    }
    status_[c.voice.slot].write(
        {.generation = c.voice.generation, .volume = c.volume, .from = static_cast<double>(c.startFrame)});
}

void Mixer::on(const cmd::StopVoice& c) noexcept {
    Voice* v = find(c.voice);
    if (!v) {
        return;
    }
    if (c.fadeFrames == 0) {
        end(*v);
    } else if (!v->stopping || v->stop.left() > c.fadeFrames) {
        v->stopping = true;
        v->stop.moveTo(0, c.fadeFrames);
    }
}

void Mixer::on(const cmd::PauseVoice& c) noexcept {
    if (Voice* v = find(c.voice)) {
        v->paused = c.paused;
        const float target = c.paused ? 0.0f : 1.0f;
        v->started ? v->running.moveTo(target, ramp_) : v->running.jump(target);
    }
}

void Mixer::on(const cmd::FadeVoice& c) noexcept {
    if (Voice* v = find(c.voice)) {
        v->volume.moveTo(c.volume, c.frames, c.curve);
    }
}

void Mixer::on(const cmd::SetVoicePitch& c) noexcept {
    if (Voice* v = find(c.voice)) {
        v->pitch.moveTo(c.pitch, ramp_);
    }
}

void Mixer::on(const cmd::SetVoicePan& c) noexcept {
    if (Voice* v = find(c.voice)) {
        v->pan = c.pan;
        if (!v->spatial) {
            v->movePan(panLaw(c.pan, v->channels, desc_.channels), ramp_);
        }
    }
}

void Mixer::on(const cmd::SeekVoice& c) noexcept {
    if (Voice* v = find(c.voice)) {
        v->source.seek(c.frame);
        v->tailed = 0;
        if (ISourceStream* stream = v->source.stream()) { // here and not in Resampler::seek, which the start of a voice uses too
            stream->seeked();
        }
        status_[c.voice.slot].write({.generation = v->id.generation,
                                     .seeks = ++v->seeks,
                                     .volume = v->volume.value(),
                                     .from = static_cast<double>(c.frame)});
    }
}

void Mixer::on(const cmd::SetVoiceSpatial& c) noexcept {
    if (Voice* v = find(c.voice)) {
        v->placement = c.placement;
        if (!v->spatial) {
            v->spatial = true;
            v->placed = v->started; // from the pan of now, or at once
        }
    }
}

void Mixer::on(const cmd::SetVoiceReal& c) noexcept {
    if (Voice* v = find(c.voice)) {
        v->real = c.real;
        const float target = c.real ? 1.0f : 0.0f;
        v->started ? v->mixed.moveTo(target, ramp_) : v->mixed.jump(target);
    }
}

void Mixer::on(const cmd::MoveVoice& c) noexcept {
    if (Voice* v = find(c.voice); v && bus(c.bus)) {
        v->bus = c.bus;
    }
}

void Mixer::on(const cmd::SetBinaural& c) noexcept {
    Voice* v = find(c.voice);
    if (!v) {
        if (c.binaural) { // the voice is over: back at once
            emit(evt::BinauralReleased{c.binaural});
        }
        return;
    }
    if (c.binaural && c.binaural != v->binaural) {
        if (v->binaural) {
            emit(evt::BinauralReleased{v->binaural});
        }
        v->binaural = c.binaural;
    }
    const bool heard = v->started && sounds(*v);
    v->binauralMix.moveTo(c.binaural ? 1.0f : 0.0f, heard ? ramp_ : 0);
    v->binauralWait = c.binaural && heard ? c.binaural->tailFrames() : 0;
    if (!c.binaural && v->binauralMix.left() == 0) {
        giveBinauralBack(*v);
    }
}

void Mixer::on(const cmd::CreateBus& c) noexcept {
    if (c.bus > 0 && c.bus < kMaxBuses) {
        buses_[c.bus].reset(desc_.sampleRate, desc_.channels);
        buses_[c.bus].used = true;
        buses_[c.bus].parent = bus(c.parent) && c.parent != c.bus ? c.parent : 0;
    }
}

void Mixer::on(const cmd::DestroyBus& c) noexcept {
    Bus* b = c.bus > 0 ? bus(c.bus) : nullptr;
    if (!b) {
        return;
    }
    for (uint32_t i = 0; i < b->effectCount; ++i) {
        emit(evt::EffectReleased{b->effects[i]});
    }
    b->reset(desc_.sampleRate, desc_.channels);
    std::fill_n(busSamples(c.bus), size_t{kBlockFrames} * desc_.channels, 0.0f);
    for (Bus& other : buses_) {
        other.sends[c.bus] = {};
        other.duckOn = other.duckOn && other.duckTrigger != c.bus;
    }
    emit(evt::BusReleased{c.bus});
}

void Mixer::on(const cmd::SetBusParent& c) noexcept {
    if (Bus* b = bus(c.bus); b && c.bus > 0 && bus(c.parent) && c.parent != c.bus) {
        b->parent = c.parent;
    }
}

void Mixer::on(const cmd::SetBusOrder& c) noexcept {
    order_ = c;
    order_.count = std::min(order_.count, kMaxBuses);
}

void Mixer::on(const cmd::SetBusVolume& c) noexcept {
    if (Bus* b = bus(c.bus)) {
        if (b->fresh && c.frames == 0) {
            b->volume.jump(c.volume);
        } else {
            b->volume.moveTo(c.volume, std::max(c.frames, ramp_));
        }
    }
}

void Mixer::on(const cmd::SetBusMuted& c) noexcept {
    if (Bus* b = bus(c.bus)) {
        const float target = c.muted ? 0.0f : 1.0f;
        b->fresh ? b->unmuted.jump(target) : b->unmuted.moveTo(target, ramp_);
    }
}

void Mixer::on(const cmd::SetBusSend& c) noexcept {
    Bus* from = bus(c.from);
    if (from && bus(c.to) && c.from != c.to) {
        from->sends[c.to].on = true;
        from->sends[c.to].volume.moveTo(c.volume, ramp_);
    }
}

void Mixer::on(const cmd::SetBusDuck& c) noexcept {
    if (Bus* b = bus(c.bus)) {
        b->duckOn = c.on && bus(c.trigger);
        b->duckTrigger = c.trigger < kMaxBuses ? c.trigger : 0;
        b->ducked = b->ducked || b->duckOn;
        b->ducker.set(b->duckOn ? std::optional(c.duck) : std::nullopt);
    }
}

void Mixer::on(const cmd::AddEffect& c) noexcept {
    Bus* b = bus(c.bus);
    if (b && b->effectCount < kMaxEffectsPerBus) {
        b->effects[b->effectCount++] = c.effect;
    } else {
        emit(evt::EffectReleased{c.effect});
    }
}

void Mixer::on(const cmd::SetEffect& c) noexcept {
    c.effect->set(c.desc);
}

void Mixer::on(const cmd::RemoveEffect& c) noexcept {
    Bus* b = bus(c.bus);
    if (!b) {
        return; // DestroyBus gave it back
    }
    const auto last = b->effects.begin() + b->effectCount;
    const auto it = std::find(b->effects.begin(), last, c.effect);
    if (it != last) {
        std::copy(it + 1, last, it);
        b->effects[--b->effectCount] = nullptr;
        emit(evt::EffectReleased{c.effect});
    }
}

void Mixer::on(const cmd::SetListener& c) noexcept {
    listener_ = c.listener;
}

void Mixer::on(const cmd::SetWorld& c) noexcept {
    world_ = c;
}

void Mixer::on(const cmd::SetMaster& c) noexcept {
    const float volume = c.muted ? 0.0f : c.volume;
    buses_[0].fresh ? masterVolume_.jump(volume) : masterVolume_.moveTo(volume, ramp_);
}

void Mixer::on(const cmd::SetLimiter& c) noexcept {
    if (c.on && !limiterOn_) {
        limiter_->reset();
    }
    limiterOn_ = c.on;
}

// ----------------------------------------------------------------------------------------------- voices

void Mixer::giveBinauralBack(Voice& v) noexcept {
    if (v.binaural) {
        emit(evt::BinauralReleased{v.binaural});
        v.binaural = nullptr;
    }
    v.binauralMix.jump(0);
}

void Mixer::end(Voice& v) noexcept {
    v.active = false;
    giveBinauralBack(v);
    status_[v.id.slot].write({.generation = v.id.generation, .seeks = v.seeks, .ended = true});
    emit(evt::VoiceEnded{v.id});
}

void Mixer::renderVoices() noexcept {
    uint32_t count = 0;
    for (uint32_t i = 0; i < listed_; ++i) {
        count += voices_[list_[i]].active && sounds(voices_[list_[i]]);
    }
    uint32_t kept = 0;
    for (uint32_t i = 0; i < listed_; ++i) {
        Voice& v = voices_[list_[i]];
        if (v.active && !v.real && count > desc_.voicePool && sounds(v)) {
            v.mixed.jump(0); // a bound on the work of one block: this voice loses its fade-out
            --count;
        }
        if (v.active && !renderVoice(v)) {
            end(v);
        }
        if (v.active) {
            list_[kept++] = list_[i];
        } else {
            v.listed = false;
        }
    }
    listed_ = kept;
}

// Where each output frame lies in the source, from the position of now; returns the ratio, or 0 when it changes.
double Mixer::steps(Voice& v, float doppler, uint32_t frames, double* at) noexcept {
    const float before = v.placed ? v.doppler : doppler;
    v.doppler = doppler;
    if (v.pitch.left() == 0 && before == doppler) {
        const double ratio = resampleRatio(v.sampleRate, desc_.sampleRate, std::min(v.pitch.value() * doppler, kMaxPitch));
        for (uint32_t k = 0; k <= frames; ++k) {
            at[k] = k * ratio;
        }
        return ratio;
    }
    std::array<float, kBlockFrames> pitch;
    pitch.fill(1);
    v.pitch.multiply(pitch.data(), frames);
    const double scale = resampleRatio(v.sampleRate, desc_.sampleRate, 1);
    double sum = 0;
    for (uint32_t k = 0; k < frames; ++k) {
        const float d = before + (doppler - before) * static_cast<float>(k) / kBlockFrames;
        at[k] = sum;
        sum += std::min(pitch[k] * d, kMaxPitch) * scale;
    }
    at[frames] = sum;
    return 0;
}

bool Mixer::renderVoice(Voice& v) noexcept {
    const uint64_t clock = clock_.load(std::memory_order_relaxed);
    uint32_t first = 0;
    const bool waits = !v.started && (v.paused || v.atClock >= clock + kBlockFrames);
    if (!v.started && !waits) {
        v.started = true;
        first = v.atClock > clock ? static_cast<uint32_t>(v.atClock - clock) : 0;
    }
    uint32_t frames = kBlockFrames - first;
    if (v.paused) {
        frames = std::min(frames, v.running.left()); // then it stands
    }
    if (v.stopping) {
        frames = std::min(frames, v.stop.left());
    }
    VoiceStatus::Values status{.generation = v.id.generation, .seeks = v.seeks, .volume = v.volume.value(),
                               .from = v.source.position(), .first = first};
    if (waits || frames == 0) {
        status_[v.id.slot].write(status);
        return !v.stopping; // silent already: nothing to fade
    }

    SpatialResult place;
    if (v.spatial) {
        place = evaluateSpatial(v.placement, listener_, world_, desc_.channels);
        ChannelGains gains{};
        for (uint32_t o = 0; o < desc_.channels; ++o) {
            gains[o] = place.gain * place.pan[o];
        }
        const uint32_t move = v.placed ? kBlockFrames : 0;
        v.movePan(gains, move);
        v.distance.moveTo(place.gain, move);
        if (place.lowPassHz < kNoLowPassHz && place.lowPassHz != v.lowPassHz) {
            v.lowPass = biquadCoefficients({.type = FilterDesc::Type::LowPass, .hz = place.lowPassHz}, desc_.sampleRate);
        }
    }
    std::array<double, kBlockFrames + 1> at;
    const double ratio = steps(v, v.spatial ? place.pitch : 1.0f, frames, at.data());
    v.placed = v.spatial;

    const bool binaural = v.spatial && v.binaural && desc_.channels == 2;
    bool rings = false; // the source has ended, `binaural` not yet
    if (v.mixed.value() > 0 || v.mixed.left() > 0) {
        uint32_t got = v.source.render(at.data(), frames, ratio, voice_.data(), work_.data());
        const bool ended = v.source.ended();
        std::array<float, kBlockFrames> gain;
        gain.fill(1);
        for (Ramp* ramp : {&v.volume, &v.fadeIn, &v.stop, &v.running, &v.mixed}) {
            ramp->multiply(gain.data(), frames);
        }
        if (v.spatial) { // one signal, muffled when something is in the way
            if (v.channels > 1) {
                for (uint32_t k = 0; k < got; ++k) {
                    float sum = 0;
                    for (uint32_t c = 0; c < v.channels; ++c) {
                        sum += voice_[size_t{k} * v.channels + c];
                    }
                    voice_[k] = sum / static_cast<float>(v.channels);
                }
            }
            if (place.lowPassHz < kNoLowPassHz) {
                if (v.lowPassHz == 0 && got > 0) {
                    v.lowPassState = primedState(v.lowPass, voice_[0]);
                }
                for (uint32_t k = 0; k < got; ++k) {
                    voice_[k] = v.lowPassState.step(v.lowPass, voice_[k]);
                }
            }
        }
        if (binaural) {
            std::fill(voice_.begin() + got, voice_.begin() + frames, 0.0f); // what it still holds is heard after the last sample
            v.tailed += ended ? frames - got : 0;
            rings = v.tailed < v.binaural->tailFrames();
            got = frames;
            const uint32_t bad = cleanSamples(voice_.data(), got); // it keeps what it gets for some blocks
            if (bad > 0) {
                desc_.counters->badSamples.fetch_add(bad, std::memory_order_relaxed);
            }
            v.binaural->process(voice_.data(), binaural_.data(), got, place.direction);
            std::array<float, kBlockFrames> share; // the ramps here are copies: the voice moves on below
            share.fill(1);
            if (v.binauralWait > 0) {
                share.fill(0);
            } else {
                Ramp(v.binauralMix).multiply(share.data(), got);
            }
            std::array<float, kBlockFrames> own = gain;
            Ramp(v.distance).multiply(own.data(), got);
            for (uint32_t k = 0; k < got; ++k) {
                own[k] *= share[k];
                gain[k] *= 1 - share[k];
            }
            float* out = busSamples(v.bus) + size_t{first} * 2;
            addScaled(out, 2, binaural_.data(), 2, own.data(), 1, got);
            addScaled(out + 1, 2, binaural_.data() + 1, 2, own.data(), 1, got);
        }
        if (got > 0 && !(binaural && v.binauralMix.value() == 1 && v.binauralMix.left() == 0)) {
            mix(v, gain.data(), first, got);
        }
        v.lowPassHz = v.spatial && place.lowPassHz < kNoLowPassHz ? place.lowPassHz : 0;
    } else {
        v.source.skip(at[frames], work_.data());
        for (Ramp* ramp : {&v.volume, &v.fadeIn, &v.stop, &v.running}) {
            ramp->advance(frames);
        }
        v.lowPassHz = 0;
    }
    v.panMove.advance(frames);
    v.distance.advance(frames);
    if (v.binauralWait > 0) {
        v.binauralWait -= std::min(v.binauralWait, frames);
    } else {
        v.binauralMix.advance(frames);
    }
    if (v.binaural && v.binauralMix.left() == 0 && v.binauralMix.target() == 0) {
        giveBinauralBack(v);
    }
    if (v.binaural && v.paused && v.running.left() == 0) {
        v.binaural->reset(); // it stands now: what is left of the sound must not come after the resume
    }

    status.frames = frames;
    status.step = (v.source.position() - status.from) / frames;
    status.volume = v.volume.value();
    status_[v.id.slot].write(status);
    return (!v.source.ended() || rings) && !(v.stopping && v.stop.left() == 0);
}

void Mixer::mix(Voice& v, const float* gain, uint32_t first, uint32_t frames) noexcept {
    const uint32_t outputs = desc_.channels;
    const uint32_t inputs = v.spatial ? 1 : v.channels;
    float* out = busSamples(v.bus) + size_t{first} * outputs;
    const bool moves = v.panMove.left() > 0;
    if (!moves && outputs == 2 && inputs <= 2) { // the usual case in one pass; the same values as below
        const ChannelMap& map = maps_[inputs];
        const float left = v.panTo[0] * map.gain[0][0], right = v.panTo[1] * map.gain[1][inputs - 1];
        const float* in = voice_.data();
        for (uint32_t k = 0; k < frames; ++k) {
            out[2 * k] += in[k * inputs] * gain[k] * left;
            out[2 * k + 1] += in[k * inputs + inputs - 1] * gain[k] * right;
        }
        return;
    }
    std::array<float, kBlockFrames> move, moving;
    if (moves) {
        move.fill(1);
        Ramp(v.panMove).multiply(move.data(), frames); // a copy, as above
    }
    for (uint32_t o = 0; o < outputs; ++o) {
        float scale = v.panTo[o];
        const float* g = gain;
        if (moves) {
            for (uint32_t k = 0; k < frames; ++k) {
                moving[k] = gain[k] * (v.panFrom[o] + (v.panTo[o] - v.panFrom[o]) * move[k]);
            }
            g = moving.data();
            scale = 1;
        }
        for (uint32_t i = 0; i < inputs; ++i) {
            if (const float s = scale * maps_[inputs].gain[o][i]; s != 0) {
                addScaled(out + o, outputs, voice_.data() + i, inputs, g, s, frames);
            }
        }
    }
}

// ------------------------------------------------------------------------------------------------ buses

void Mixer::renderBus(uint32_t slot, bool needPeak) noexcept {
    Bus& b = buses_[slot];
    const uint32_t channels = desc_.channels;
    const uint32_t count = kBlockFrames * channels;
    float* samples = busSamples(slot);
    uint32_t bad = 0;
    for (uint32_t i = 0; i < b.effectCount; ++i) {
        bad += cleanSamples(samples, count);
        keepNormal(samples, count);
        b.effects[i]->process(samples, kBlockFrames, channels);
    }
    std::array<float, kBlockFrames> gain;
    gain.fill(1);
    b.volume.multiply(gain.data(), kBlockFrames);
    b.unmuted.multiply(gain.data(), kBlockFrames);
    b.duckGain.multiply(gain.data(), kBlockFrames);
    if (slot == 0) {
        masterVolume_.multiply(gain.data(), kBlockFrames);
    }
    for (uint32_t k = 0; k < kBlockFrames; ++k) {
        for (uint32_t c = 0; c < channels; ++c) {
            samples[size_t{k} * channels + c] *= gain[k];
        }
    }
    if (slot == 0) {
        bad += cleanSamples(samples, count);
        if (limiterOn_) {
            limiter_->process(samples, kBlockFrames, channels);
        }
    }
    if (bad > 0) {
        desc_.counters->badSamples.fetch_add(bad, std::memory_order_relaxed);
    }
    b.meter.process(samples, kBlockFrames);
    b.audible.store(b.volume.value() * b.unmuted.value(), std::memory_order_relaxed);
    b.fresh = false;
    b.blockPeak = 0; // also when nobody asks: a duck that is switched on later must not see an old level
    if (needPeak) {
        for (uint32_t i = 0; i < count; ++i) {
            b.blockPeak = std::max(b.blockPeak, std::fabs(samples[i]));
        }
    }
    if (slot == 0) {
        return;
    }

    float* parent = busSamples(b.parent);
    for (uint32_t i = 0; i < count; ++i) {
        parent[i] += samples[i];
    }
    for (uint32_t to = 0; to < kMaxBuses; ++to) {
        Send& send = b.sends[to];
        if (!send.on) {
            continue;
        }
        gain.fill(1);
        send.volume.multiply(gain.data(), kBlockFrames);
        for (uint32_t c = 0; c < channels; ++c) {
            addScaled(busSamples(to) + c, channels, samples + c, channels, gain.data(), 1, kBlockFrames);
        }
        send.on = send.volume.left() > 0 || send.volume.target() != 0;
    }
    // Not at the start of a block: what a bus gets after its turn, while an old send fades out, is heard one block later.
    std::fill_n(samples, count, 0.0f);
}

void Mixer::renderBlock(float* out) noexcept {
    emitWaiting();
    renderVoices();

    bool ducking = false;
    for (Bus& b : buses_) { // before any bus of this block has a level
        if (b.used && b.ducked) {
            const float gain = b.ducker.gain(b.duckOn ? buses_[b.duckTrigger].blockPeak : 0.0f);
            b.duckGain.moveTo(gain, kBlockFrames);
            b.ducked = b.duckOn || gain != 1 || b.duckGain.left() > 0;
            ducking = true;
        }
    }
    for (uint32_t i = 0; i < order_.count; ++i) {
        if (const uint32_t slot = order_.slots[i]; bus(slot)) {
            renderBus(slot, ducking);
        }
    }
    float* master = busSamples(0);
    const size_t count = size_t{kBlockFrames} * desc_.channels;
    std::copy_n(master, count, out);
    std::fill_n(master, count, 0.0f);
    clock_.store(clock_.load(std::memory_order_relaxed) + kBlockFrames, std::memory_order_release);
}

} // namespace eng::audio::rt
