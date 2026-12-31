#pragma once
// The camera that a user turns, moves and zooms around the model: desktop viewer and Android app.
#include <engine/Camera.h>

#include <algorithm>
#include <array>
#include <cmath>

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

} // namespace eng::viewer
