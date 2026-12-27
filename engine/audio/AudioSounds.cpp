// Sounds, the control side (plan F17 Task 3). The table of sounds works; the ways to fill it are neutral bodies until then.
#include "audio/Impl.h"
#include "audio/NotBuilt.h"

namespace eng::audio {

struct SoundsState {};

Result<void> soundsCreate(Audio::Impl& impl) {
    impl.soundsState = makeOpaque<SoundsState>();
    return {};
}
void soundsUpdate(Audio::Impl&, double) {}
void soundsFill(Audio::Impl&) noexcept {}

Result<VoiceSource> openVoiceSource(Audio::Impl& impl, SoundHandle sound, const PlayDesc& desc) {
    const auto it = impl.sounds.find(sound.id);
    if (it == impl.sounds.end()) {
        return std::unexpected(Error{2, "audio: unknown sound"});
    }
    const SoundEntry& entry = it->second;
    if (entry.open) {
        return entry.open(desc);
    }
    VoiceSource source;
    source.memory = {entry.samples->data(), entry.info.frames, entry.info.channels, entry.info.sampleRate};
    source.channels = entry.info.channels;
    source.sampleRate = entry.info.sampleRate;
    source.frames = entry.info.frames;
    source.owner = entry.samples;
    return source;
}

Result<SoundHandle> Audio::loadSound(const std::filesystem::path&, bool) {
    return notBuilt(3);
}
Result<SoundHandle> Audio::loadSound(std::span<const std::byte>, bool) {
    return notBuilt(3);
}
Result<SoundHandle> Audio::createSound(const PcmView&) {
    return notBuilt(3);
}
Result<SoundHandle> Audio::createPcmStream(uint32_t, uint32_t, float) {
    return notBuilt(3);
}

size_t Audio::writePcm(SoundHandle sound, std::span<const float> interleaved) {
    const auto it = impl_->sounds.find(sound.id);
    return it != impl_->sounds.end() && it->second.write ? it->second.write(interleaved) : 0;
}

std::optional<SoundInfo> Audio::soundInfo(SoundHandle sound) const {
    const auto it = impl_->sounds.find(sound.id);
    return it == impl_->sounds.end() ? std::nullopt : std::optional(it->second.info);
}

void Audio::releaseSound(SoundHandle sound) {
    const auto it = impl_->sounds.find(sound.id);
    if (it == impl_->sounds.end()) {
        return;
    }
    if (it->second.released) {
        it->second.released();
    }
    impl_->sounds.erase(it); // a voice keeps its samples through VoiceSource::owner
}

} // namespace eng::audio
