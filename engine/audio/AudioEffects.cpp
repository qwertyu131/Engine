// Effects and ducking, the control side (plan F17 Task 4): handles, limits, and who owns an effect while the mixer uses it.
#include "audio/Impl.h"

#include "audio/rt/fx/Effect.h"

#include <array>
#include <cmath>
#include <format>
#include <initializer_list>
#include <string>

namespace eng::audio {
namespace {

struct EffectInfo {
    uint32_t bus = 0;
    size_t kind = 0; // EffectDesc::index
    std::unique_ptr<rt::IEffect> effect;
};

bool allFinite(std::initializer_list<float> values) {
    for (const float v : values) {
        if (!std::isfinite(v)) {
            return false;
        }
    }
    return true;
}
bool isFinite(const FilterDesc& d) {
    return allFinite({d.hz, d.q, d.gainDb});
}
bool isFinite(const DelayDesc& d) {
    return allFinite({d.seconds, d.feedback, d.wet, d.dry});
}
bool isFinite(const ReverbDesc& d) {
    return allFinite({d.rt60, d.preDelay, d.damping, d.wet, d.dry});
}
bool isFinite(const CompressorDesc& d) {
    return allFinite({d.thresholdDb, d.ratio, d.attack, d.release, d.makeupDb});
}
bool isFinite(const LimiterDesc& d) {
    return allFinite({d.ceilingDb, d.release});
}
bool isFinite(const DuckDesc& d) {
    return allFinite({d.thresholdDb, d.depthDb, d.attack, d.release});
}
bool isFinite(const EffectDesc& desc) {
    return std::visit([](const auto& d) { return isFinite(d); }, desc);
}

std::unexpected<Error> usage(std::string text) {
    return std::unexpected(Error{2, "audio: " + std::move(text)});
}

} // namespace

struct EffectsState {
    std::unordered_map<uint32_t, EffectInfo> effects; // by EffectHandle::id
    uint32_t last = 0;
    std::array<uint32_t, rt::kMaxBuses> counts{}; // effects of each bus
    // Removed ones, until their EffectReleased. The mixer drops that event after more than 8192 removals without an update (plan
    // D11): those stay here until the Audio ends.
    std::unordered_map<const rt::IEffect*, std::unique_ptr<rt::IEffect>> leaving;
};

namespace {

using EffectIterator = std::unordered_map<uint32_t, EffectInfo>::iterator;

EffectIterator remove(Audio::Impl& impl, EffectIterator it) {
    EffectsState& s = *impl.effectsState;
    EffectInfo& e = it->second;
    impl.send(rt::cmd::RemoveEffect{e.bus, e.effect.get()});
    --s.counts[e.bus];
    const rt::IEffect* key = e.effect.get();
    s.leaving.emplace(key, std::move(e.effect));
    return s.effects.erase(it);
}

} // namespace

Result<void> effectsCreate(Audio::Impl& impl) {
    impl.effectsState = makeOpaque<EffectsState>();
    return {};
}

void effectsEvent(Audio::Impl& impl, const rt::EngineEvent& event) {
    if (const auto* released = std::get_if<rt::evt::EffectReleased>(&event)) {
        impl.effectsState->leaving.erase(released->effect);
    }
}

void effectsBusDestroyed(Audio::Impl& impl, uint32_t bus) {
    auto& effects = impl.effectsState->effects;
    for (auto it = effects.begin(); it != effects.end();) {
        it = it->second.bus == bus ? remove(impl, it) : std::next(it);
    }
    // The ducks of the bus and those that it triggers end in the mixer with cmd::DestroyBus.
}

bool Audio::setDuck(BusHandle target, const std::optional<DuckDesc>& desc) {
    const auto bus = busSlot(*impl_, target);
    const auto trigger = desc ? busSlot(*impl_, desc->trigger) : 0;
    if (!bus || !trigger || (desc && (trigger == bus || !isFinite(*desc)))) { // a bus that ducks itself would flutter
        return false;
    }
    impl_->send(rt::cmd::SetBusDuck{*bus, *trigger, desc.has_value(), desc.value_or(DuckDesc{})});
    return true;
}

Result<EffectHandle> Audio::addEffect(BusHandle bus, const EffectDesc& desc) {
    EffectsState& s = *impl_->effectsState;
    const auto slot = busSlot(*impl_, bus);
    if (!slot) {
        return usage("unknown bus");
    }
    if (!isFinite(desc)) {
        return usage("the values of an effect must be numbers");
    }
    if (s.counts[*slot] == rt::kMaxEffectsPerBus) {
        return usage(std::format("no room for an effect: at most {} per bus", rt::kMaxEffectsPerBus));
    }
    auto effect = rt::makeEffect(desc, impl_->desc.sampleRate, impl_->desc.channels);
    impl_->send(rt::cmd::AddEffect{*slot, effect.get()});
    ++s.counts[*slot];
    const EffectHandle handle{++s.last};
    s.effects.emplace(handle.id, EffectInfo{*slot, desc.index(), std::move(effect)});
    return handle;
}

bool Audio::setEffect(EffectHandle handle, const EffectDesc& desc) {
    const auto& effects = impl_->effectsState->effects;
    const auto it = effects.find(handle.id);
    if (it == effects.end() || it->second.kind != desc.index() || !isFinite(desc)) {
        return false;
    }
    impl_->send(rt::cmd::SetEffect{it->second.effect.get(), desc});
    return true;
}

void Audio::removeEffect(EffectHandle handle) {
    auto& effects = impl_->effectsState->effects;
    if (const auto it = effects.find(handle.id); it != effects.end()) {
        remove(*impl_, it);
    }
}

} // namespace eng::audio
