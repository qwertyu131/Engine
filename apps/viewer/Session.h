#pragma once
// What a backend switch keeps of the viewer (plan F7 Task 6, spec K-G): the scene and everything the user changed in it.
// The renderer and the window are destroyed in between; the cvar registry is process-wide, so settings survive by themselves.
#include "Orbit.h"

#include <engine/Renderer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace eng::viewer {

struct SessionState {
    std::string scene; // builtin:<name> or a UTF-8 file path
    Orbit camera;
    int gltfCamera = -1; // >= 0: that camera of the asset instead of `camera`
    double time = 0;
    bool playing = false;
    std::vector<uint32_t> animations; // the active set (setActiveAnimations)
    std::vector<AnimationLayer> layers;
    int variant = -1;
    std::vector<bool> lightsEnabled;    // per index of Renderer::lights()
    std::vector<LightInfo> addedLights; // Renderer::addLight
    bool vsync = true;
    bool graphRuns = false; // the behaviour graph (plan F16): the host starts it again, from its beginning
};

// `base` holds the viewer's own values (scene, camera, gltfCamera, time, playing, layers, vsync, graphRuns); the rest is read from the
// renderer.
SessionState captureSession(const Renderer& renderer, SceneHandle scene, const SessionState& base);
// Shows `asset` (state.scene, Ready) in a new renderer, makes it the active scene and applies the state.
Result<SceneHandle> restoreSession(Renderer& renderer, const SessionState& state, AssetHandle asset);

} // namespace eng::viewer
