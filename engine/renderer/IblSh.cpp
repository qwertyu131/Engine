#include "IblSh.h"

#include "Ibl.h"
#include "core/Assert.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <numbers>
#include <utility>

namespace eng::renderer {

namespace {

std::array<double, 9> polynomials(double x, double y, double z) {
    return {1, y, z, x, x * y, y * z, 3 * z * z - 1, x * z, x * x - y * y};
}

// Solid angle of the part of a cube face between its centre and (s, t).
double faceArea(double s, double t) {
    return std::atan2(s * t, std::sqrt(s * s + t * t + 1));
}

} // namespace

ShIrradiance projectIrradiance(uint32_t size, std::span<const float> faces) {
    ENG_ASSERT_MSG(size > 0 && faces.size() == size_t(size) * size * 24, "projectIrradiance: not a cube");
    double sum[9][3]{};
    const float* texel = faces.data();
    for (int face = 0; face < 6; ++face) {
        for (uint32_t row = 0; row < size; ++row) {
            const double t0 = 2.0 * row / size - 1, t1 = 2.0 * (row + 1) / size - 1, t = (t0 + t1) / 2;
            for (uint32_t col = 0; col < size; ++col, texel += 4) {
                const double s0 = 2.0 * col / size - 1, s1 = 2.0 * (col + 1) / size - 1, s = (s0 + s1) / 2;
                const double area = faceArea(s1, t1) - faceArea(s0, t1) - faceArea(s1, t0) + faceArea(s0, t0);
                const double d[6][3] = {{1, -t, -s}, {-1, -t, s}, {s, 1, t}, {s, -1, -t}, {s, -t, 1}, {-s, -t, -1}};
                const double l = std::sqrt(1 + s * s + t * t);
                const std::array<double, 9> p = polynomials(d[face][0] / l, d[face][1] / l, d[face][2] / l);
                for (size_t i = 0; i < 9; ++i) {
                    for (size_t c = 0; c < 3; ++c) {
                        sum[i][c] += texel[c] * p[i] * area;
                    }
                }
            }
        }
    }
    // Per coefficient: the squared basis constant times the cosine lobe of the band (pi, 2 pi / 3, pi / 4) over pi.
    constexpr double kFactors[9] = {1.0 / 4, 1.0 / 2, 1.0 / 2, 1.0 / 2, 15.0 / 16, 15.0 / 16, 5.0 / 64, 15.0 / 16, 15.0 / 64};
    ShIrradiance out{};
    for (size_t i = 0; i < 9; ++i) {
        for (size_t c = 0; c < 3; ++c) {
            out[i][c] = static_cast<float>(sum[i][c] * kFactors[i] * std::numbers::inv_pi);
        }
    }
    return out;
}

std::array<float, 3> evaluateIrradiance(const ShIrradiance& sh, std::array<float, 3> n) {
    const std::array<double, 9> p = polynomials(n[0], n[1], n[2]);
    std::array<float, 3> out{};
    for (size_t c = 0; c < 3; ++c) {
        double v = 0;
        for (size_t i = 0; i < 9; ++i) {
            v += sh[i][c] * p[i];
        }
        out[c] = static_cast<float>(std::max(v, 0.0));
    }
    return out;
}

Result<ShIrradiance> irradianceOf(const std::filesystem::path& hdr, uint32_t size) {
    static std::mutex mutex;
    static std::map<std::pair<std::filesystem::path, uint32_t>, ShIrradiance> cache;
    const std::scoped_lock lock(mutex);
    if (const auto it = cache.find({hdr, size}); it != cache.end()) {
        return it->second;
    }
    const auto pano = ibl::loadHdr(hdr);
    if (!pano) {
        return std::unexpected(pano.error());
    }
    return cache[{hdr, size}] = projectIrradiance(size, ibl::panoramaToCube(*pano, size).levels[0]);
}

} // namespace eng::renderer
