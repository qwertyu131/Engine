#pragma once
// What a backend switch keeps of the viewer (plan F7 Task 6, spec K-G): the scene and everything the user changed in it.
// The renderer and the window are destroyed in between; the cvar registry is process-wide, so settings survive by themselves.
#include <engine/Renderer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace eng::viewer {

// Orbit camera around the fit camera's target (plan F3 Task 8): yaw / pitch 0 = the fit camera (looking down -Z).
struct Orbit {
    Camera fit;
    std::array<float, 3> target{0, 0, 0};
    float distance = 1.0f, fitDistance = 1.0f, yaw = 0.0f, pitch = 0.0f;

    void reset(const Camera& c) {
        fit = c;
        target = c.target;
        const float dx = c.position[0] - c.target[0], dy = c.position[1] - c.target[1], dz = c.position[2] - c.target[2];
        distance = fitDistance = std::max(1e-4f, std::sqrt(dx * dx + dy * dy + dz * dz));
        yaw = pitch = 0.0f;
    }
    Camera camera() const {
        Camera c = fit;
        const float cp = std::cos(pitch);
        c.target = target;
        c.position = {target[0] + distance * cp * std::sin(yaw), target[1] + distance * std::sin(pitch),
                      target[2] + distance * cp * std::cos(yaw)};
        c.up = {0.0f, 1.0f, 0.0f};
        c.zfar = std::max(fit.zfar, fit.zfar + (distance - fitDistance));
        return c;
    }
    void rotate(float dx, float dy) {
        yaw -= dx * 0.008f;
        pitch = std::clamp(pitch + dy * 0.008f, -1.55f, 1.55f);
    }
    void pan(float dx, float dy, float viewportHeight) {
        const Camera c = camera();
        std::array<float, 3> f{c.target[0] - c.position[0], c.target[1] - c.position[1], c.target[2] - c.position[2]};
        const float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
        for (float& v : f) {
            v /= fl;
        }
        std::array<float, 3> r{f[1] * c.up[2] - f[2] * c.up[1], f[2] * c.up[0] - f[0] * c.up[2], f[0] * c.up[1] - f[1] * c.up[0]};
        const float rl = std::max(1e-6f, std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]));
        for (float& v : r) {
            v /= rl;
        }
        const std::array<float, 3> u{r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
        const float k = distance * 2.0f * std::tan(fit.yfov * 0.5f) / std::max(1.0f, viewportHeight);
        for (int i = 0; i < 3; ++i) {
            target[i] += (-r[i] * dx + u[i] * dy) * k;
        }
    }
    void zoom(float notches) { distance = std::max(1e-4f, distance * std::pow(0.9f, notches)); }
};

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
