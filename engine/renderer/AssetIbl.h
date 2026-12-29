#pragma once
// The light of EXT_lights_image_based as the renderer uses it (plan F8 Task 9, r.IBL.AssetLight). The extension does not say
// how a texel holds radiance or which constants are in the coefficients; the reading here is the one of the plan (Task 9
// Step 1, answer A), and each of its rules stands in one function.
#include "Ibl.h"
#include "IblSh.h"
#include "asset/ModelData.h"
#include "scene/Math.h"

#include <cstdint>

namespace eng::renderer {

// Mip 0 is specularSize texels wide, the last one belongs to roughness 1.
uint32_t assetMips(const asset::ImageBasedLight& light);
// The radiance of one mip: rgb decoded from sRGB and divided by alpha. The images show their faces upside down, so row y of
// an image is row size - 1 - y of the face. Layout of a level of ibl::Cube, alpha 1. No intensity.
std::vector<float> assetRadiance(const asset::ModelData& model, const asset::ImageBasedLight& light, uint32_t mip);
// Coefficient i times its basis constant over pi, in the order and form of IblSh.h. No intensity.
ShIrradiance assetIrradiance(const asset::ImageBasedLight& light);
// The lookup direction of world direction d is assetRotation * d: turned by `rotation`, then z negated, because the frame of a
// cube map is left-handed and that of glTF right-handed. As Babylon.js 8.0.0 in a right-handed scene (plan F8, question Q3).
scene::Mat4 assetRotation(const asset::ImageBasedLight& light);
// The Charlie cube of mip 0, one level per mip of the light (at least 2) and at most `maxSize` wide where that has room for
// the levels.
ibl::Cube assetSheen(const asset::ModelData& model, const asset::ImageBasedLight& light, uint32_t maxSize);

} // namespace eng::renderer
