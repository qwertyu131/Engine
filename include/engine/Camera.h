#pragma once
// Facade camera (spec K-D, plan F3 Task 4): a right-handed look-at camera in world space (+Y up, the glTF convention).
// Plan F4 Task 5 (glTF cameras, Renderer::sceneCamera): perspective (yfov, aspectRatio 0 = the render target's at draw
// time, zfar 0 = infinite) or orthographic (glTF 2.0 section 3.10.3: xmag / ymag = half the view width / height; as
// Sample-Renderer 1.1.0 gltfCamera.getProjectionMatrix, the target's aspect ratio is not applied).
// The values are not validated: a degenerate projection (yfov / znear <= 0, a non-zero zfar <= znear, xmag or ymag 0,
// non-finite values) renders undefined output (see Renderer::sceneCamera).
#include <array>
#include <cstdint>

namespace eng {

struct Camera {
    std::array<float, 3> position{0.0f, 0.0f, 1.0f};
    std::array<float, 3> target{0.0f, 0.0f, 0.0f};
    std::array<float, 3> up{0.0f, 1.0f, 0.0f};
    float yfov = 0.785398163f; // radians (45 deg, the Sample-Viewer fit camera)
    float znear = 0.01f;
    float zfar = 100.0f;
    enum class Projection : uint8_t { Perspective, Orthographic } projection{};
    float xmag = 1.0f, ymag = 1.0f; // orthographic
    float aspectRatio = 0.0f;       // perspective; 0 = the render target's
};

} // namespace eng
