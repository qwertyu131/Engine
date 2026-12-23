#include "Session.h"

#include <filesystem>
#include <string_view>

namespace eng::viewer {

SessionState captureSession(const Renderer& renderer, SceneHandle scene, const SessionState& base) {
    SessionState s = base;
    s.animations = renderer.activeAnimations(scene);
    s.variant = renderer.materialVariant(scene);
    s.lightsEnabled.clear();
    s.addedLights.clear();
    for (const LightInfo& l : renderer.lights(scene)) {
        s.lightsEnabled.push_back(l.enabled);
        if (!l.fromAsset) {
            s.addedLights.push_back(l);
        }
    }
    return s;
}

Result<SceneHandle> restoreSession(Renderer& renderer, const SessionState& state, AssetHandle* asset) {
    const auto a = renderer.loadAsset(std::filesystem::path(std::u8string(state.scene.begin(), state.scene.end())));
    if (!a) {
        return std::unexpected(a.error());
    }
    const auto scene = renderer.instantiate(*a);
    if (!scene) {
        return scene;
    }
    // A built-in scene has no animations, layers, variants or lights, and the setters reject it.
    if (!renderer.animations(*scene).empty()) {
        if (auto r = renderer.setActiveAnimations(*scene, state.animations); !r) {
            return std::unexpected(r.error());
        }
    }
    if (!state.layers.empty()) {
        if (auto r = renderer.setAnimationLayers(*scene, state.layers); !r) {
            return std::unexpected(r.error());
        }
    }
    if (state.variant >= 0) {
        if (auto r = renderer.setMaterialVariant(*scene, state.variant); !r) {
            return std::unexpected(r.error());
        }
    }
    for (const LightInfo& l : state.addedLights) { // after the asset's lights, in their old order
        if (auto i = renderer.addLight(*scene, l); !i) {
            return std::unexpected(i.error());
        }
    }
    for (size_t i = 0; i < state.lightsEnabled.size(); ++i) {
        (void)renderer.setLightEnabled(*scene, static_cast<uint32_t>(i), state.lightsEnabled[i]);
    }
    renderer.setTime(state.time);
    renderer.setCamera(state.camera.camera());
    if (state.gltfCamera >= 0) {
        const auto c = renderer.sceneCamera(*scene, static_cast<uint32_t>(state.gltfCamera));
        if (!c) {
            return std::unexpected(c.error());
        }
        renderer.setCamera(*c);
    }
    if (auto r = renderer.setVsync(state.vsync); !r) {
        return std::unexpected(r.error());
    }
    if (asset) {
        *asset = *a;
    }
    return scene;
}

} // namespace eng::viewer
