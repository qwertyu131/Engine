#pragma once
// Diffuse environment light as spherical harmonics up to band 2 (plan F8 Task 9, r.IBL.DiffuseMode = SH; Ramamoorthi and
// Hanrahan 2001). The coefficients hold the basis constants, the cosine lobe and 1 / pi already, so with
//   P(n) = (1, y, z, x, xy, yz, 3zz - 1, xz, xx - yy)
// the sum of coefficient i times P_i(n) is irradiance / pi: the value the irradiance cube of Ibl.h holds.
#include "core/Result.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>

namespace eng::renderer {

using ShIrradiance = std::array<std::array<float, 4>, 9>; // rgb, 0: FrameCB::shIrradiance

// `faces` = 6 * size * size RGBA texels in the layout of ibl::Cube::levels.
ShIrradiance projectIrradiance(uint32_t size, std::span<const float> faces);
// The CPU twin of diffuseIrradiance() in shaders/common/brdf.hlsli; `n` normalized. Never below 0.
std::array<float, 3> evaluateIrradiance(const ShIrradiance& sh, std::array<float, 3> n);
// Of an .hdr file, through a cube of `size`. Cached per process.
Result<ShIrradiance> irradianceOf(const std::filesystem::path& hdr, uint32_t size);

} // namespace eng::renderer
