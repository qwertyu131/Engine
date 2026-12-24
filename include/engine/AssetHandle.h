#pragma once
// Facade handles (spec K-D): plain ids issued by one eng::Renderer and unknown to every other; 0 = null. A released id is
// never issued again. What a function does with an unknown handle: engine/Renderer.h.
#include <cstdint>

namespace eng {

// A loaded asset: a glTF file (.gltf / .glb) or a built-in scene ("builtin:<name>").
struct AssetHandle {
    uint32_t id = 0;
    explicit operator bool() const { return id != 0; }
    friend bool operator==(AssetHandle, AssetHandle) = default;
};

// An instantiated scene of an asset (one glTF scene, or a built-in one).
struct SceneHandle {
    uint32_t id = 0;
    explicit operator bool() const { return id != 0; }
    friend bool operator==(SceneHandle, SceneHandle) = default;
};

} // namespace eng
