#pragma once
// Sounds on scene nodes, and a listener on a camera or node (plan F17). No renderer needed: the host gives the world matrices.
// Same threading rule as Audio.
#include <engine/AssetHandle.h>
#include <engine/Camera.h>
#include <engine/Scene.h>
#include <engine/audio/Audio.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace eng::audio {

// The world matrix of a node (Renderer::nodeWorldMatrix has it); empty = no such node.
using NodeMatrix = std::function<std::optional<Mat4>(SceneHandle, uint32_t node)>;

class SceneAudio { // the Audio must outlive it
public:
    explicit SceneAudio(Audio&);
    ~SceneAudio();
    SceneAudio(const SceneAudio&) = delete;
    SceneAudio& operator=(const SceneAudio&) = delete;

    // The position, direction (the node's -Z) and velocity in `Spatial` are replaced by the node's.
    void attach(VoiceHandle, SceneHandle, uint32_t node, const Spatial& = {});
    void detach(VoiceHandle);
    void listenerFromCamera(const Camera&);
    void listenerFromNode(SceneHandle, uint32_t node);
    void update(double seconds, const NodeMatrix&); // positions; velocities from the last update
    void teleport();                                // the next update gives velocity 0

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace eng::audio
