// Effects and ducking, the control side (plan F17 Task 4). Neutral bodies until then.
#include "audio/Impl.h"
#include "audio/NotBuilt.h"

namespace eng::audio {

struct EffectsState {};

Result<void> effectsCreate(Audio::Impl& impl) {
    impl.effectsState = makeOpaque<EffectsState>();
    return {};
}
void effectsEvent(Audio::Impl&, const rt::EngineEvent&) {}
void effectsBusDestroyed(Audio::Impl&, uint32_t) {}

bool Audio::setDuck(BusHandle, const std::optional<DuckDesc>&) {
    return false;
}
Result<EffectHandle> Audio::addEffect(BusHandle, const EffectDesc&) {
    return notBuilt(4);
}
bool Audio::setEffect(EffectHandle, const EffectDesc&) {
    return false;
}
void Audio::removeEffect(EffectHandle) {}

} // namespace eng::audio
