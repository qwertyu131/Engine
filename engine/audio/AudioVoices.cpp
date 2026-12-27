// Voices and buses, the control side (plan F17 Task 2). Neutral bodies until then.
#include "audio/Impl.h"
#include "audio/NotBuilt.h"

namespace eng::audio {

struct VoicesState {};

Result<void> voicesCreate(Audio::Impl& impl) {
    impl.voicesState = makeOpaque<VoicesState>();
    return {};
}
void voicesUpdate(Audio::Impl&, double) {}
void voicesEvent(Audio::Impl&, const rt::EngineEvent&) {}
void voicesStats(const Audio::Impl&, Stats&) {}

Result<VoiceHandle> playSource(Audio::Impl&, VoiceSource, const PlayDesc&) {
    return notBuilt(2);
}

std::optional<uint32_t> busSlot(const Audio::Impl&, BusHandle bus) {
    return bus ? std::nullopt : std::optional<uint32_t>(0);
}

Result<VoiceHandle> Audio::play(SoundHandle sound, const PlayDesc& desc) {
    auto source = openVoiceSource(*impl_, sound, desc);
    if (!source) {
        return std::unexpected(std::move(source.error()));
    }
    return playSource(*impl_, std::move(*source), desc);
}

void Audio::stop(VoiceHandle, float) {}
bool Audio::setPaused(VoiceHandle, bool) {
    return false;
}
bool Audio::setVolume(VoiceHandle, float) {
    return false;
}
bool Audio::setPitch(VoiceHandle, float) {
    return false;
}
bool Audio::setPan(VoiceHandle, float) {
    return false;
}
bool Audio::fadeTo(VoiceHandle, float, float, Fade) {
    return false;
}
bool Audio::seek(VoiceHandle, uint64_t) {
    return false;
}
std::optional<uint64_t> Audio::position(VoiceHandle) const {
    return std::nullopt;
}
bool Audio::setSpatial(VoiceHandle, const Spatial&) {
    return false;
}
void Audio::setListener(const Listener&) {}
VoiceState Audio::voiceState(VoiceHandle) const {
    return VoiceState::Unknown;
}

Result<BusHandle> Audio::createBus(std::string_view, BusHandle) {
    return notBuilt(2);
}
void Audio::destroyBus(BusHandle) {}
bool Audio::setBusVolume(BusHandle, float, float) {
    return false;
}
bool Audio::setBusMuted(BusHandle, bool) {
    return false;
}
bool Audio::setSend(BusHandle, BusHandle, float) {
    return false;
}
Level Audio::busLevel(BusHandle) const {
    return {};
}

} // namespace eng::audio
