// See AssetIbl.h.
#include "AssetIbl.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace eng::renderer {

uint32_t assetMips(const asset::ImageBasedLight& light) {
    return static_cast<uint32_t>(light.specular.size());
}

std::vector<float> assetRadiance(const asset::ModelData& model, const asset::ImageBasedLight& light, uint32_t mip) {
    static const std::array<float, 256> linear = [] {
        std::array<float, 256> t{};
        for (size_t i = 0; i < t.size(); ++i) {
            const double v = double(i) / 255.0;
            t[i] = static_cast<float>(v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4));
        }
        return t;
    }();
    const size_t size = light.specularSize >> mip;
    std::vector<float> out(6 * size * size * 4);
    float* o = out.data();
    for (const int face : light.specular[mip]) {
        const std::vector<uint8_t>& px = model.images[static_cast<size_t>(face)].rgba8;
        for (size_t row = size; row-- > 0;) {
            const uint8_t* p = px.data() + row * size * 4;
            for (size_t x = 0; x < size; ++x, p += 4, o += 4) {
                const float scale = 255.0f / static_cast<float>(std::max<uint8_t>(p[3], 1));
                for (size_t k = 0; k < 3; ++k) {
                    o[k] = linear[p[k]] * scale;
                }
                o[3] = 1.0f;
            }
        }
    }
    return out;
}

ShIrradiance assetIrradiance(const asset::ImageBasedLight& light) {
    constexpr double pi = std::numbers::pi;
    const double k1 = std::sqrt(3 / (4 * pi)), k2 = std::sqrt(15 / (4 * pi));
    const double constant[9] = {std::sqrt(1 / (4 * pi)), k1, k1, k1, k2, k2, std::sqrt(5 / (16 * pi)), k2, k2 / 2};
    ShIrradiance sh{};
    for (size_t i = 0; i < sh.size(); ++i) {
        for (size_t c = 0; c < 3; ++c) {
            sh[i][c] = static_cast<float>(light.irradiance[i][c] * constant[i] / pi);
        }
    }
    return sh;
}

scene::Mat4 assetRotation(const asset::ImageBasedLight& light) {
    scene::Mat4 m = scene::trs({0, 0, 0}, light.rotation, {1, 1, 1});
    for (int column = 0; column < 3; ++column) {
        m.at(2, column) = -m.at(2, column);
    }
    return m;
}

ibl::Cube assetSheen(const asset::ModelData& model, const asset::ImageBasedLight& light, uint32_t maxSize) {
    const uint32_t levels = std::max(assetMips(light), 2u);
    maxSize = std::max(maxSize, 1u << (levels - 1));
    ibl::Cube source = ibl::withBoxMips(light.specularSize, assetRadiance(model, light, 0));
    size_t skip = 0;
    while (source.size > maxSize) {
        source.size /= 2;
        ++skip;
    }
    source.levels.erase(source.levels.begin(), source.levels.begin() + static_cast<std::ptrdiff_t>(skip));
    ibl::Params p;
    p.textureSize = source.size;
    return ibl::cubeMapToSheenLevels(source, p, levels);
}

} // namespace eng::renderer
