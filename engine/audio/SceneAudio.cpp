// Sounds on scene nodes and the listener (plan F17 Task 5): matrices in, Audio::setSpatial and Audio::setListener out.
#include <engine/audio/SceneAudio.h>

#include "audio/rt/Spatial.h"
#include "core/Log.h"

#include <algorithm>
#include <vector>

namespace eng::audio {
namespace {

struct Node {
    SceneHandle scene;
    uint32_t index = 0;
    bool operator==(const Node&) const = default;
};

struct Tracked { // something that moves with a node or a camera
    rt::Motion motion;
    bool reported = false; // a missing node is logged once
};

struct Attachment {
    VoiceHandle voice;
    Node node;
    Spatial spatial;
    Tracked tracked;
};

} // namespace

struct SceneAudio::Impl {
    Audio& audio;
    std::vector<Attachment> attachments;
    enum class Source : uint8_t { Host, Camera, Node } source{}; // Host: Audio::setListener is not touched
    Camera camera;
    Node listenerNode;
    Listener listener;
    Tracked listenerTracked;

    void listenTo(Source newSource, const Node& node) {
        if (newSource != source || node != listenerNode) {
            source = newSource;
            listenerNode = node;
            listenerTracked = {}; // the way from the old place to the new one is no movement
        }
    }

    // The pose of a node, or empty and a line in the log.
    static std::optional<rt::Pose> poseOf(const Node& node, const NodeMatrix& matrices, Tracked& tracked, const char* what) {
        const std::optional<Mat4> matrix = matrices ? matrices(node.scene, node.index) : std::nullopt;
        std::optional<rt::Pose> pose = matrix ? rt::poseOfMatrix(*matrix) : std::nullopt;
        if (!pose && !tracked.reported) {
            tracked.reported = true;
            ENG_LOG_WARN("audio: node {} of scene {} has no usable matrix; its {} stays at the last position", node.index,
                         node.scene.id, what);
        }
        return pose;
    }

    void updateListener(double seconds, const NodeMatrix& matrices) {
        if (source == Source::Host) {
            return;
        }
        const std::optional<rt::Pose> pose = source == Source::Camera
                                                 ? rt::poseOfLookAt(camera.position, camera.target, camera.up)
                                                 : poseOf(listenerNode, matrices, listenerTracked, "listener");
        if (pose) {
            listener = {.position = pose->position,
                        .velocity = listenerTracked.motion.step(pose->position, seconds),
                        .forward = pose->forward,
                        .up = pose->up};
        } else if (listenerTracked.motion.known) {
            listenerTracked.motion.known = false;
            listener.velocity = {};
        } else {
            return;
        }
        audio.setListener(listener);
    }

    void updateVoice(Attachment& a, double seconds, const NodeMatrix& matrices) {
        if (const auto pose = poseOf(a.node, matrices, a.tracked, "sound")) {
            a.spatial.position = pose->position;
            a.spatial.direction = pose->forward;
            a.spatial.velocity = a.tracked.motion.step(pose->position, seconds);
        } else if (a.tracked.motion.known) {
            a.tracked.motion.known = false;
            a.spatial.velocity = {};
        } else {
            return;
        }
        audio.setSpatial(a.voice, a.spatial);
    }
};

SceneAudio::SceneAudio(Audio& audio) : impl_(new Impl{.audio = audio}) {}
SceneAudio::~SceneAudio() = default;

void SceneAudio::attach(VoiceHandle voice, SceneHandle scene, uint32_t node, const Spatial& spatial) {
    std::erase_if(impl_->attachments, [&](const Attachment& a) { return a.voice == voice; });
    if (voice) {
        impl_->attachments.push_back({.voice = voice, .node = {scene, node}, .spatial = spatial});
    }
}

void SceneAudio::detach(VoiceHandle voice) {
    const auto it = std::ranges::find(impl_->attachments, voice, &Attachment::voice);
    if (it == impl_->attachments.end()) {
        return;
    }
    if (it->tracked.motion.known) { // it stays where it is: no Doppler shift from now on
        it->spatial.velocity = {};
        impl_->audio.setSpatial(voice, it->spatial);
    }
    impl_->attachments.erase(it);
}

void SceneAudio::listenerFromCamera(const Camera& camera) {
    impl_->listenTo(Impl::Source::Camera, {});
    impl_->camera = camera;
}

void SceneAudio::listenerFromNode(SceneHandle scene, uint32_t node) {
    impl_->listenTo(Impl::Source::Node, {scene, node});
}

void SceneAudio::update(double seconds, const NodeMatrix& matrices) {
    std::erase_if(impl_->attachments, [&](const Attachment& a) {
        const VoiceState state = impl_->audio.voiceState(a.voice);
        return state == VoiceState::Unknown || state == VoiceState::Ended;
    });
    impl_->updateListener(seconds, matrices);
    for (Attachment& a : impl_->attachments) {
        impl_->updateVoice(a, seconds, matrices);
    }
}

void SceneAudio::teleport() {
    impl_->listenerTracked.motion.known = false;
    for (Attachment& a : impl_->attachments) {
        a.tracked.motion.known = false;
    }
}

} // namespace eng::audio
