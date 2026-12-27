// Sounds on scene nodes (plan F17 Task 5). Neutral bodies until then.
#include <engine/audio/SceneAudio.h>

namespace eng::audio {

struct SceneAudio::Impl {
    Audio& audio;
};

SceneAudio::SceneAudio(Audio& audio) : impl_(new Impl{audio}) {}
SceneAudio::~SceneAudio() = default;

void SceneAudio::attach(VoiceHandle, SceneHandle, uint32_t, const Spatial&) {}
void SceneAudio::detach(VoiceHandle) {}
void SceneAudio::listenerFromCamera(const Camera&) {}
void SceneAudio::listenerFromNode(SceneHandle, uint32_t) {}
void SceneAudio::update(double, const NodeMatrix&) {}
void SceneAudio::teleport() {}

} // namespace eng::audio
