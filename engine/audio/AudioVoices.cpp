// Voices and buses, the control side (plan F17 Task 2): handles, limits, the ranking, the order of the buses.
#include "audio/Impl.h"

#include "audio/rt/Spatial.h"
#if ENG_AUDIO_HRTF
#include "audio/hrtf/SteamHrtf.h"
#include "core/Log.h"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>

namespace eng::audio {
namespace {

constexpr float kMaxVolume = 16;
constexpr float kMinPitch = 0.125f, kMaxPitch = 8;
constexpr double kMaxRatio = 1000; // source frames per output frame: rt::Resampler::kWorkFrames

struct VoiceInfo {
    uint32_t generation = 0; // of the last voice in this slot
    bool used = false;       // until its VoiceEnded was taken
    bool dropped = false;    // ended for a voice with a higher priority; its handle is ended already
    bool sent = false;
    bool real = false;
    bool paused = false;
    uint8_t priority = 0;
    uint32_t bus = 0;
    uint64_t age = 0; // a count of plays
    float volume = 1; // the target
    std::optional<Spatial> spatial;
    bool loop = false;
    uint64_t loopStart = 0, loopEnd = 0;
    uint64_t frame = 0; // where it starts, or the target of the last seek
    uint32_t seeks = 0;
    bool stream = false;
    std::function<void(uint64_t)> seek;
    std::shared_ptr<const void> owner;
    float audible = 0; // of the last ranking
#if ENG_AUDIO_HRTF
    rt::IBinaural* binaural = nullptr; // until the mixer gave it back
    bool panAgain = false;             // it is on the way back
    bool wantsHrtf = false;            // memory of shareHrtf
#endif
};

struct BusInfo {
    uint32_t generation = 0;
    bool used = false;
    bool releasing = false; // until its BusReleased
    uint32_t parent = 0;
    float volume = 1;
    bool muted = false;
    std::array<bool, rt::kMaxBuses> sends{};
};

float clampVolume(float v) {
    return std::clamp(v, 0.0f, kMaxVolume);
}

bool isFinite(const Vec3& v) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}
bool isFinite(const Spatial& s) {
    return isFinite(s.position) && isFinite(s.velocity) && isFinite(s.direction) && std::isfinite(s.refDistance) &&
           std::isfinite(s.maxDistance) && std::isfinite(s.rolloff) && std::isfinite(s.innerConeAngle) &&
           std::isfinite(s.outerConeAngle) && std::isfinite(s.outerConeGain) && std::isfinite(s.dopplerFactor) &&
           std::isfinite(s.occlusion);
}
bool isFinite(const Listener& l) {
    return isFinite(l.position) && isFinite(l.velocity) && isFinite(l.forward) && isFinite(l.up);
}

} // namespace

struct VoicesState {
    std::vector<VoiceInfo> voices; // by slot
    std::vector<uint32_t> free;
    uint64_t plays = 0;
    std::vector<uint32_t> ranking; // memory of rank()

    std::array<BusInfo, rt::kMaxBuses> buses;

    Listener listener;
    rt::cmd::SetWorld world;
    CvarValues sent; // the cvars that the mixer has
#if ENG_AUDIO_HRTF
    std::unique_ptr<SteamHrtf> hrtf; // made when au.Hrtf.Enable is 1 for the first time
    bool hrtfFailed = false;
#endif
};

namespace {

uint32_t framesOf(const Audio::Impl& impl, float seconds) {
    return static_cast<uint32_t>(std::clamp(std::round(static_cast<double>(seconds) * impl.desc.sampleRate), 0.0, 4e9));
}

void sendCvars(Audio::Impl& impl, bool all) {
    VoicesState& s = *impl.voicesState;
    const CvarValues& now = impl.cvars;
    if (all || now.masterVolume != s.sent.masterVolume || now.mute != s.sent.mute) {
        impl.send(rt::cmd::SetMaster{now.masterVolume, now.mute});
    }
    if (all || now.dopplerFactor != s.sent.dopplerFactor || now.speedOfSound != s.sent.speedOfSound) {
        s.world = {now.dopplerFactor, now.speedOfSound};
        impl.send(s.world);
    }
    if (all || now.limiter != s.sent.limiter) {
        impl.send(rt::cmd::SetLimiter{now.limiter});
    }
    s.sent = now;
}

// ----------------------------------------------------------------------------------------------- voices

// What the mixer says about the voice that is now in the slot; the values of a new voice before the mixer has it.
rt::VoiceStatus::Values statusOf(const Audio::Impl& impl, uint32_t slot) {
    const auto status = impl.renderer->mixer().voiceStatus(slot);
    return status.generation == impl.voicesState->voices[slot].generation ? status : rt::VoiceStatus::Values{};
}

bool isAlive(const Audio::Impl& impl, uint32_t slot) {
    const VoiceInfo& v = impl.voicesState->voices[slot];
    return v.used && !v.dropped && !(v.sent && statusOf(impl, slot).ended);
}

VoiceInfo* find(const Audio::Impl& impl, VoiceHandle handle) { // null = unknown or ended
    const rt::VoiceId id = toVoiceId(handle);
    std::vector<VoiceInfo>& voices = impl.voicesState->voices;
    const bool current = handle && id.slot < voices.size() && voices[id.slot].generation == id.generation;
    return current && isAlive(impl, id.slot) ? &voices[id.slot] : nullptr;
}

using BusGains = std::array<float, rt::kMaxBuses>;

BusGains busGains(const Audio::Impl& impl) { // to the output. While a volume moves the louder end counts
    const auto& buses = impl.voicesState->buses;
    BusGains own{}, all{};
    for (uint32_t i = 0; i < rt::kMaxBuses; ++i) {
        own[i] = buses[i].used ? std::max(buses[i].muted ? 0.0f : buses[i].volume, impl.renderer->mixer().busVolume(i)) : 0;
    }
    for (uint32_t i = 0; i < rt::kMaxBuses; ++i) {
        all[i] = own[0];
        for (uint32_t at = i; at != 0; at = buses[at].parent) {
            all[i] *= own[at];
        }
    }
    return all;
}

float audibleGain(const Audio::Impl& impl, uint32_t slot, const BusGains& bus) {
    const VoicesState& s = *impl.voicesState;
    const VoiceInfo& v = s.voices[slot];
    if (v.paused) {
        return 0;
    }
    const float gain = std::max(v.volume, v.sent ? statusOf(impl, slot).volume : 0.0f) * bus[v.bus];
    return v.spatial ? gain * rt::evaluateSpatial(*v.spatial, s.listener, s.world, impl.desc.channels).gain : gain;
}

bool ranksBefore(const VoiceInfo& a, const VoiceInfo& b) {
    if (a.priority != b.priority) {
        return a.priority > b.priority;
    }
    return a.audible != b.audible ? a.audible > b.audible : a.age < b.age;
}

void setReal(Audio::Impl& impl, uint32_t slot, bool real) {
    VoiceInfo& v = impl.voicesState->voices[slot];
    if (v.real != real) {
        v.real = real;
        if (v.sent) { // else PlayVoice says it
            impl.send(rt::cmd::SetVoiceReal{{slot, v.generation}, real});
        }
    }
}

// All living voices with their audible gains, in `ranking`.
std::vector<uint32_t>& listVoices(Audio::Impl& impl) {
    VoicesState& s = *impl.voicesState;
    const BusGains bus = busGains(impl);
    s.ranking.clear();
    for (uint32_t slot = 0; slot < s.voices.size(); ++slot) {
        if (isAlive(impl, slot)) {
            s.voices[slot].audible = audibleGain(impl, slot, bus);
            s.ranking.push_back(slot);
        }
    }
    return s.ranking;
}

// The first au.MaxVoices of the ranking are real.
void rank(Audio::Impl& impl) {
    VoicesState& s = *impl.voicesState;
    const size_t limit = std::min<size_t>(static_cast<size_t>(impl.cvars.maxVoices), impl.desc.voicePool);
    if (s.voices.size() - s.free.size() <= limit) { // the usual case: a place for everyone
        for (uint32_t slot = 0; slot < s.voices.size(); ++slot) {
            if (s.voices[slot].used && !s.voices[slot].dropped) {
                setReal(impl, slot, true);
            }
        }
        return;
    }
    std::vector<uint32_t>& list = listVoices(impl);
    if (list.size() > limit) {
        std::ranges::nth_element(list, list.begin() + static_cast<ptrdiff_t>(limit),
                                 [&](uint32_t a, uint32_t b) { return ranksBefore(s.voices[a], s.voices[b]); });
    }
    for (size_t i = 0; i < list.size(); ++i) {
        setReal(impl, list[i], i < limit);
    }
}

#if ENG_AUDIO_HRTF
// The first au.Hrtf.MaxVoices of the real 3D voices in the ranking have HRTF; the others are panned. One that has it counts twice as
// loud, so that two voices of about the same level do not take turns.
void shareHrtf(Audio::Impl& impl) {
    VoicesState& s = *impl.voicesState;
    const bool on = impl.cvars.hrtf;
    if (on && !s.hrtf && !s.hrtfFailed) {
        auto made = impl.desc.channels == 2 ? SteamHrtf::create(impl.desc.sampleRate)
                                            : std::unexpected(Error{2, "audio: HRTF needs 2 output channels"});
        if (made) {
            s.hrtf = std::move(*made);
        } else {
            s.hrtfFailed = true;
            ENG_LOG_WARN("{}; 3D sounds are panned", made.error().message);
        }
    }
    if (!s.hrtf) {
        return;
    }
    for (VoiceInfo& v : s.voices) {
        v.wantsHrtf = false;
    }
    if (on) {
        std::vector<uint32_t>& list = listVoices(impl);
        std::erase_if(list, [&](uint32_t slot) { return !s.voices[slot].real || !s.voices[slot].spatial; });
        for (const uint32_t slot : list) {
            VoiceInfo& v = s.voices[slot];
            v.audible *= v.binaural && !v.panAgain ? 2.0f : 1.0f;
        }
        const auto limit = static_cast<size_t>(impl.cvars.hrtfMaxVoices);
        if (list.size() > limit) {
            std::ranges::nth_element(list, list.begin() + static_cast<ptrdiff_t>(limit),
                                     [&](uint32_t a, uint32_t b) { return ranksBefore(s.voices[a], s.voices[b]); });
            list.resize(limit);
        }
        for (const uint32_t slot : list) {
            s.voices[slot].wantsHrtf = true;
        }
    }
    for (uint32_t slot = 0; slot < s.voices.size(); ++slot) {
        VoiceInfo& v = s.voices[slot];
        if (v.wantsHrtf && !v.binaural) {
            v.binaural = s.hrtf->take();
            if (v.binaural) {
                impl.send(rt::cmd::SetBinaural{{slot, v.generation}, v.binaural});
            }
        } else if (!v.wantsHrtf && v.binaural && !v.panAgain) {
            v.panAgain = true;
            impl.send(rt::cmd::SetBinaural{{slot, v.generation}, nullptr});
        }
    }
}
#endif

// A slot for a voice of this priority; ends a lower one when all virtualVoices are in use.
std::optional<uint32_t> takeSlot(Audio::Impl& impl, uint8_t priority) {
    VoicesState& s = *impl.voicesState;
    if (s.free.empty()) { // the slots to spare wait for their VoiceEnded
        return std::nullopt;
    }
    // Only a full table needs the ranking. Voices that ended since the last update are still in `used`.
    if (s.voices.size() - s.free.size() >= impl.desc.virtualVoices) {
        const std::vector<uint32_t>& list = listVoices(impl);
        if (list.size() >= impl.desc.virtualVoices) {
            const uint32_t lowest = *std::ranges::max_element(
                list, [&](uint32_t a, uint32_t b) { return ranksBefore(s.voices[a], s.voices[b]); });
            VoiceInfo& v = s.voices[lowest];
            if (v.priority >= priority) {
                return std::nullopt;
            }
            v.dropped = true;
            setReal(impl, lowest, false);
            impl.send(rt::cmd::StopVoice{{lowest, v.generation}, rt::rampFrames(impl.desc.sampleRate)});
        }
    }
    const uint32_t slot = s.free.back();
    s.free.pop_back();
    return slot;
}

std::unexpected<Error> usage(std::string text) {
    return std::unexpected(Error{2, "audio: " + std::move(text)});
}

} // namespace

Result<void> voicesCreate(Audio::Impl& impl) {
    impl.voicesState = makeOpaque<VoicesState>();
    VoicesState& s = *impl.voicesState;
    s.voices.resize(rt::voiceSlots(impl.desc.virtualVoices));
    for (auto slot = static_cast<uint32_t>(s.voices.size()); slot > 0; --slot) {
        s.free.push_back(slot - 1);
    }
    s.buses[0].used = true;
    sendCvars(impl, true);
    return {};
}

void voicesUpdate(Audio::Impl& impl, double) {
    sendCvars(impl, false);
    rank(impl);
#if ENG_AUDIO_HRTF
    shareHrtf(impl);
#endif
}

void voicesEvent(Audio::Impl& impl, const rt::EngineEvent& event) {
    VoicesState& s = *impl.voicesState;
    if (const auto* ended = std::get_if<rt::evt::VoiceEnded>(&event)) {
        VoiceInfo& v = s.voices[ended->voice.slot];
        if (v.used && v.generation == ended->voice.generation) {
            v = {.generation = v.generation};
            s.free.push_back(ended->voice.slot);
            impl.event({.type = EventType::VoiceEnded, .voice = toHandle(ended->voice)});
        }
    } else if (const auto* released = std::get_if<rt::evt::BusReleased>(&event)) {
        s.buses[released->bus].releasing = false;
    }
#if ENG_AUDIO_HRTF
    else if (const auto* back = std::get_if<rt::evt::BinauralReleased>(&event)) {
        for (VoiceInfo& v : s.voices) {
            if (v.binaural == back->binaural) {
                v.binaural = nullptr;
                v.panAgain = false;
            }
        }
        s.hrtf->giveBack(back->binaural);
    }
#endif
}

void voicesStats(const Audio::Impl& impl, Stats& stats) {
    const auto& voices = impl.voicesState->voices;
    for (uint32_t slot = 0; slot < voices.size(); ++slot) {
        if (isAlive(impl, slot)) {
            ++(voices[slot].real ? stats.realVoices : stats.virtualVoices);
        }
    }
}

Result<VoiceHandle> playSource(Audio::Impl& impl, VoiceSource source, const PlayDesc& desc) {
    VoicesState& s = *impl.voicesState;
    const auto bus = busSlot(impl, desc.bus);
    if (!bus) {
        return usage("unknown bus");
    }
    if (!std::isfinite(desc.volume) || !std::isfinite(desc.pitch) || !std::isfinite(desc.pan) ||
        !std::isfinite(desc.fadeInSeconds)) {
        return usage("volume, pitch, pan and fadeInSeconds must be numbers");
    }
    if (desc.spatial && !isFinite(*desc.spatial)) {
        return usage("the values of `spatial` must be numbers");
    }
    if (source.channels < 1 || source.channels > rt::kMaxChannels) {
        return usage(std::format("a sound to play has 1 to {} channels, not {}", rt::kMaxChannels, source.channels));
    }
    if (source.sampleRate < 1 || rt::resampleRatio(source.sampleRate, impl.desc.sampleRate, kMaxPitch) > kMaxRatio) {
        return usage(std::format("cannot play a sample rate of {}", source.sampleRate));
    }
    const bool lengthKnown = !source.stream || source.frames > 0;
    const uint64_t length = lengthKnown ? source.frames : ~uint64_t{0};
    const bool loop = desc.loop && length > 0;
    const uint64_t loopEnd = desc.loopEnd == 0 ? length : std::min(desc.loopEnd, length);
    if (loop && desc.loopStart >= loopEnd) {
        return usage(std::format("the loop {} to {} is empty", desc.loopStart, loopEnd));
    }
    const auto slot = takeSlot(impl, desc.priority);
    if (!slot) {
        return usage("no free voice");
    }

    VoiceInfo& v = s.voices[*slot];
    const uint32_t generation = std::max(v.generation + 1, 1u);
    v = {.generation = generation,
         .used = true,
         .paused = desc.paused,
         .priority = desc.priority,
         .bus = *bus,
         .age = ++s.plays,
         .volume = clampVolume(desc.volume),
         .spatial = desc.spatial,
         .loop = loop,
         .loopStart = desc.loopStart,
         .loopEnd = loopEnd,
         .frame = desc.startFrame,
         .stream = source.stream != nullptr,
         .seek = std::move(source.seek),
         .owner = std::move(source.owner)};
    rank(impl);
    impl.send(rt::cmd::PlayVoice{.voice = {*slot, generation},
                                 .memory = source.memory,
                                 .stream = source.stream,
                                 .channels = source.channels,
                                 .sampleRate = source.sampleRate,
                                 .bus = *bus,
                                 .volume = v.volume,
                                 .pitch = std::clamp(desc.pitch, kMinPitch, kMaxPitch),
                                 .pan = std::clamp(desc.pan, -1.0f, 1.0f),
                                 .loopStart = desc.loopStart,
                                 .loopEnd = loopEnd,
                                 .startFrame = desc.startFrame,
                                 .atClock = desc.atClock,
                                 .fadeInFrames = framesOf(impl, desc.fadeInSeconds),
                                 .loop = loop,
                                 .paused = desc.paused,
                                 .spatial = desc.spatial.has_value(),
                                 .real = v.real,
                                 .placement = desc.spatial.value_or(Spatial{})});
    v.sent = true;
#if ENG_AUDIO_HRTF
    shareHrtf(impl); // in the same block as the start
#endif
    impl.flush();
    return toHandle({*slot, generation});
}

Result<VoiceHandle> Audio::play(SoundHandle sound, const PlayDesc& desc) {
    auto source = openVoiceSource(*impl_, sound, desc);
    if (!source) {
        return std::unexpected(std::move(source.error()));
    }
    return playSource(*impl_, std::move(*source), desc);
}

void Audio::stop(VoiceHandle voice, float fadeSeconds) {
    if (find(*impl_, voice)) {
        impl_->send(rt::cmd::StopVoice{toVoiceId(voice), std::isfinite(fadeSeconds) ? framesOf(*impl_, fadeSeconds) : 0});
    }
}

bool Audio::setPaused(VoiceHandle voice, bool paused) {
    VoiceInfo* v = find(*impl_, voice);
    if (!v) {
        return false;
    }
    if (v->paused != paused) {
        v->paused = paused;
        impl_->send(rt::cmd::PauseVoice{toVoiceId(voice), paused});
        if (!paused) { // it may need a place among the real voices now, not at the next update
            rank(*impl_);
        }
    }
    return true;
}

bool Audio::setVolume(VoiceHandle voice, float volume) {
    return fadeTo(voice, volume, 0);
}

bool Audio::fadeTo(VoiceHandle voice, float volume, float seconds, Fade curve) {
    VoiceInfo* v = find(*impl_, voice);
    if (!v || !std::isfinite(volume) || !std::isfinite(seconds)) {
        return false;
    }
    v->volume = clampVolume(volume);
    const uint32_t frames = std::max(framesOf(*impl_, seconds), rt::rampFrames(impl_->desc.sampleRate)); // never a click
    impl_->send(rt::cmd::FadeVoice{toVoiceId(voice), v->volume, frames, curve});
    return true;
}

bool Audio::setPitch(VoiceHandle voice, float pitch) {
    if (!find(*impl_, voice) || !std::isfinite(pitch)) {
        return false;
    }
    impl_->send(rt::cmd::SetVoicePitch{toVoiceId(voice), std::clamp(pitch, kMinPitch, kMaxPitch)});
    return true;
}

bool Audio::setPan(VoiceHandle voice, float pan) {
    const VoiceInfo* v = find(*impl_, voice);
    if (!v || v->spatial || !std::isfinite(pan)) { // a 3D voice has its own pan
        return false;
    }
    impl_->send(rt::cmd::SetVoicePan{toVoiceId(voice), std::clamp(pan, -1.0f, 1.0f)});
    return true;
}

bool Audio::seek(VoiceHandle voice, uint64_t frame) {
    VoiceInfo* v = find(*impl_, voice);
    if (!v || (v->stream && !v->seek)) {
        return false;
    }
    v->frame = rt::foldPosition(frame, v->loop, v->loopStart, v->loopEnd);
    ++v->seeks;
    if (v->stream) {
        v->seek(v->frame);
    }
    impl_->send(rt::cmd::SeekVoice{toVoiceId(voice), v->frame});
    return true;
}

std::optional<uint64_t> Audio::position(VoiceHandle voice) const {
    const VoiceInfo* v = find(*impl_, voice);
    if (!v) {
        return std::nullopt;
    }
    const auto status = statusOf(*impl_, toVoiceId(voice).slot);
    if (status.generation == 0 || status.seeks != v->seeks) { // the mixer does not know it yet
        return rt::foldPosition(v->frame, v->loop, v->loopStart, v->loopEnd);
    }
    // The mixer is ahead by what is left of its last block.
    const uint64_t mixed = impl_->renderer->mixer().clock(), heard = impl_->renderer->clock();
    const uint64_t ahead = mixed > heard ? std::min<uint64_t>(mixed - heard, rt::kBlockFrames) : 0;
    const auto inBlock = static_cast<uint32_t>(rt::kBlockFrames - ahead);
    const uint32_t played = inBlock > status.first ? std::min(inBlock - status.first, status.frames) : 0;
    return rt::foldPosition(static_cast<uint64_t>(status.from + status.step * played), v->loop, v->loopStart, v->loopEnd);
}

bool Audio::setSpatial(VoiceHandle voice, const Spatial& spatial) {
    VoiceInfo* v = find(*impl_, voice);
    if (!v || !isFinite(spatial)) {
        return false;
    }
    v->spatial = spatial;
    impl_->send(rt::cmd::SetVoiceSpatial{toVoiceId(voice), spatial});
    return true;
}

void Audio::setListener(const Listener& listener) {
    if (!isFinite(listener)) {
        return;
    }
    impl_->voicesState->listener = listener;
    impl_->send(rt::cmd::SetListener{listener});
}

VoiceState Audio::voiceState(VoiceHandle voice) const {
    if (const VoiceInfo* v = find(*impl_, voice)) {
        return v->paused ? VoiceState::Paused : v->real ? VoiceState::Playing : VoiceState::Virtual;
    }
    const rt::VoiceId id = toVoiceId(voice);
    const auto& voices = impl_->voicesState->voices;
    const bool known = id.generation > 0 && id.slot < voices.size() && id.generation <= voices[id.slot].generation;
    return known ? VoiceState::Ended : VoiceState::Unknown;
}

// ------------------------------------------------------------------------------------------------ buses

namespace {

BusHandle handleOf(const VoicesState& s, uint32_t slot) { // the slot is never 0, so no handle is null
    return {s.buses[slot].generation << 8 | slot};
}

bool feeds(const VoicesState& s, uint32_t from, uint32_t to) {
    const BusInfo& b = s.buses[from];
    return b.used && from != 0 && (b.parent == to || b.sends[to]);
}

bool reaches(const VoicesState& s, uint32_t from, uint32_t to) {
    std::array<bool, rt::kMaxBuses> seen{};
    std::vector<uint32_t> open{from};
    while (!open.empty()) {
        const uint32_t at = open.back();
        open.pop_back();
        if (at == to) {
            return true;
        }
        for (uint32_t next = 0; next < rt::kMaxBuses; ++next) {
            if (!seen[next] && feeds(s, at, next)) {
                seen[next] = true;
                open.push_back(next);
            }
        }
    }
    return false;
}

void sendOrder(Audio::Impl& impl) { // each bus after all that feed it; there is no cycle, and all of them reach the master
    const VoicesState& s = *impl.voicesState;
    rt::cmd::SetBusOrder order;
    std::array<bool, rt::kMaxBuses> done{};
    for (bool found = true; found;) {
        found = false;
        for (uint32_t slot = 0; slot < rt::kMaxBuses; ++slot) {
            if (!s.buses[slot].used || done[slot]) {
                continue;
            }
            bool ready = true;
            for (uint32_t from = 0; from < rt::kMaxBuses; ++from) {
                ready = ready && (done[from] || !feeds(s, from, slot));
            }
            if (ready) {
                done[slot] = found = true;
                order.slots[order.count++] = static_cast<uint8_t>(slot);
            }
        }
    }
    impl.send(order);
}

} // namespace

std::optional<uint32_t> busSlot(const Audio::Impl& impl, BusHandle bus) {
    if (!bus) {
        return 0;
    }
    const VoicesState& s = *impl.voicesState;
    const uint32_t slot = bus.id & 0xff;
    const bool known = slot > 0 && slot < rt::kMaxBuses && s.buses[slot].used && handleOf(s, slot) == bus;
    return known ? std::optional(slot) : std::nullopt;
}

Result<BusHandle> Audio::createBus(std::string_view name, BusHandle parent) {
    VoicesState& s = *impl_->voicesState;
    const auto parentSlot = busSlot(*impl_, parent);
    if (!parentSlot) {
        return usage("unknown bus");
    }
    const auto it = std::ranges::find_if(s.buses, [](const BusInfo& b) { return !b.used && !b.releasing; });
    if (it == s.buses.end()) {
        return usage(std::format("no room for bus '{}': at most {}", name, rt::kMaxBuses - 1));
    }
    const auto slot = static_cast<uint32_t>(it - s.buses.begin());
    const uint32_t generation = std::max((it->generation + 1) & 0xffffff, 1u);
    *it = {.generation = generation, .used = true, .parent = *parentSlot};
    impl_->send(rt::cmd::CreateBus{slot, *parentSlot});
    sendOrder(*impl_);
    return handleOf(s, slot);
}

void Audio::destroyBus(BusHandle bus) {
    VoicesState& s = *impl_->voicesState;
    const uint32_t slot = busSlot(*impl_, bus).value_or(0);
    if (slot == 0) { // unknown, or the master
        return;
    }
    const uint32_t parent = s.buses[slot].parent;
    effectsBusDestroyed(*impl_, slot);
    for (uint32_t i = 0; i < s.voices.size(); ++i) {
        VoiceInfo& v = s.voices[i];
        if (v.used && v.bus == slot) {
            v.bus = parent;
            impl_->send(rt::cmd::MoveVoice{{i, v.generation}, parent});
        }
    }
    for (uint32_t i = 1; i < rt::kMaxBuses; ++i) {
        s.buses[i].sends[slot] = false; // the mixer removes them with the bus
        if (s.buses[i].used && s.buses[i].parent == slot) {
            s.buses[i].parent = parent;
            impl_->send(rt::cmd::SetBusParent{i, parent});
        }
    }
    s.buses[slot] = {.generation = s.buses[slot].generation, .releasing = true};
    sendOrder(*impl_);
    impl_->send(rt::cmd::DestroyBus{slot});
}

bool Audio::setBusVolume(BusHandle bus, float volume, float seconds) {
    const auto slot = busSlot(*impl_, bus);
    if (!slot || !std::isfinite(volume) || !std::isfinite(seconds)) {
        return false;
    }
    BusInfo& b = impl_->voicesState->buses[*slot];
    b.volume = clampVolume(volume);
    impl_->send(rt::cmd::SetBusVolume{*slot, b.volume, framesOf(*impl_, seconds)}); // 0 frames: the mixer's shortest ramp
    return true;
}

bool Audio::setBusMuted(BusHandle bus, bool muted) {
    const auto slot = busSlot(*impl_, bus);
    if (!slot) {
        return false;
    }
    impl_->voicesState->buses[*slot].muted = muted;
    impl_->send(rt::cmd::SetBusMuted{*slot, muted});
    return true;
}

bool Audio::setSend(BusHandle from, BusHandle to, float volume) {
    VoicesState& s = *impl_->voicesState;
    const auto source = busSlot(*impl_, from), target = busSlot(*impl_, to);
    if (!source || !target || !std::isfinite(volume) || reaches(s, *target, *source)) {
        return false;
    }
    volume = clampVolume(volume);
    bool& on = s.buses[*source].sends[*target];
    if (on || volume > 0) {
        impl_->send(rt::cmd::SetBusSend{*source, *target, volume});
    }
    if (on != volume > 0) {
        on = volume > 0;
        sendOrder(*impl_);
    }
    return true;
}

Level Audio::busLevel(BusHandle bus) const {
    const auto slot = busSlot(*impl_, bus);
    return slot ? impl_->renderer->mixer().busLevel(*slot) : Level{};
}

} // namespace eng::audio
