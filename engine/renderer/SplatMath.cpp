// KHR_gaussian_splatting math (plan F6b Task 3). See SplatMath.h.
#include "SplatMath.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <utility>

// The sort key is defined by its exact float32 operations.
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#elif defined(_MSC_VER)
#pragma fp_contract(off)
#endif

namespace eng::renderer {

namespace {

// Relative world position of one axis: ((m0 * x + m1 * y) + m2 * z) + m3, minus the camera.
float keyAxis(const scene::Mat4& m, int row, const asset::Vec3& p, float camera) {
    const float a = m.at(row, 0) * p[0];
    const float b = m.at(row, 1) * p[1];
    const float c = m.at(row, 2) * p[2];
    const float ab = a + b;
    const float abc = ab + c;
    const float w = abc + m.at(row, 3);
    return w - camera;
}

// README "Calculating color from Spherical Harmonics" (Appendix A), direction d in the splat's frame.
scene::Vec3 shColor(const asset::Vec3* c, int degree, const scene::Vec3& d) {
    const float x = d[0], y = d[1], z = d[2];
    std::array<float, 16> b{};
    b[0] = 0.2820947917738781f;
    if (degree >= 1) {
        b[1] = -0.4886025119029199f * y;
        b[2] = 0.4886025119029199f * z;
        b[3] = -0.4886025119029199f * x;
    }
    if (degree >= 2) {
        b[4] = 1.092548430592079f * (x * y);
        b[5] = -1.092548430592079f * (y * z);
        b[6] = 0.3153915652525200f * (2.0f * z * z - x * x - y * y);
        b[7] = -1.092548430592079f * (x * z);
        b[8] = 0.5462742152960395f * (x * x - y * y);
    }
    if (degree >= 3) {
        b[9] = -0.5900435899266435f * (y * (3.0f * x * x - y * y));
        b[10] = 2.890611442640554f * (x * y * z);
        b[11] = -0.4570457994644657f * (y * (4.0f * z * z - x * x - y * y));
        b[12] = 0.3731763325901154f * (z * (2.0f * z * z - 3.0f * x * x - 3.0f * y * y));
        b[13] = -0.4570457994644657f * (x * (4.0f * z * z - x * x - y * y));
        b[14] = 1.445305721320277f * (z * (x * x - y * y));
        b[15] = -0.5900435899266435f * (x * (x * x - 3.0f * y * y));
    }
    scene::Vec3 out{0.5f, 0.5f, 0.5f};
    const int n = (degree + 1) * (degree + 1);
    for (int i = 0; i < n; ++i) {
        for (int k = 0; k < 3; ++k) {
            out[k] += b[i] * c[i][k];
        }
    }
    return out;
}

} // namespace

uint32_t splatKey(const scene::Mat4& world, const asset::Vec3& position, const scene::Vec3& camera) {
    const float dx = keyAxis(world, 0, position, camera[0]);
    const float dy = keyAxis(world, 1, position, camera[1]);
    const float dz = keyAxis(world, 2, position, camera[2]);
    const float xx = dx * dx;
    const float yy = dy * dy;
    const float zz = dz * dz;
    const float xy = xx + yy;
    const float d2 = xy + zz;
    if (!std::isfinite(d2)) {
        return kSplatNoKey;
    }
    return 0x7FFFFFFFu - std::bit_cast<uint32_t>(d2 < std::numeric_limits<float>::min() ? 0.0f : d2);
}

SplatKeyFrame splatKeyFrame(const scene::Mat4& world, const SplatCamera& camera) {
    if (!camera.orthographic) {
        return {world, camera.position};
    }
    SplatKeyFrame f;
    f.world.m.fill(0.0f);
    f.camera = {0.0f, 0.0f, 0.0f};
    const scene::Mat4 viewWorld = camera.view * world;
    for (int c = 0; c < 4; ++c) {
        f.world.at(0, c) = -viewWorld.at(2, c);
    }
    return f;
}

SplatInstance splatInstance(const scene::Mat4& world, const SplatCamera& camera) {
    SplatInstance s{};
    s.world = world;
    s.drawable = true;
    scene::Mat4 columns;
    for (int c = 0; c < 3; ++c) {
        const float length = std::hypot(world.at(0, c), world.at(1, c), world.at(2, c));
        s.drawable = s.drawable && length > 0.0f && std::isfinite(length);
        for (int r = 0; r < 3; ++r) {
            columns.at(r, c) = world.at(r, c) / length;
        }
    }
    s.determinant = s.drawable ? scene::determinant3(columns) : 0.0f;
    s.drawable = s.drawable && s.determinant != 0.0f && std::isfinite(s.determinant);
    const scene::Mat4 rotation = s.drawable ? scene::inverse(columns) : scene::Mat4::identity();
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            s.shRotation[r * 3 + c] = rotation.at(r, c);
            s.viewWorld[r * 3 + c] = camera.view.at(r, 0) * world.at(0, c) + camera.view.at(r, 1) * world.at(1, c) +
                                     camera.view.at(r, 2) * world.at(2, c);
        }
    }
    return s;
}

SplatView splatView(const asset::SplatCloud& cloud, uint32_t index, const SplatInstance& in, const SplatCamera& camera,
                    int shDegree) {
    SplatView culled{};
    const float opacity = cloud.opacity[index];
    if (!in.drawable || !(opacity > 0.0f)) {
        return culled;
    }
    const scene::Vec3 p = scene::transformPoint(in.world, cloud.position[index]);
    float v[3]; // view space, looking down -Z
    for (int r = 0; r < 3; ++r) {
        v[r] = camera.view.at(r, 0) * p[0] + camera.view.at(r, 1) * p[1] + camera.view.at(r, 2) * p[2] +
               camera.view.at(r, 3);
    }
    if (!(-v[2] >= camera.znear)) {
        return culled;
    }
    const float w = camera.orthographic ? 1.0f : -v[2];
    SplatView out{};
    out.center[0] = (camera.proj.at(0, 0) * v[0] + camera.proj.at(0, 2) * v[2] + camera.proj.at(0, 3)) / w;
    out.center[1] = (camera.proj.at(1, 1) * v[1] + camera.proj.at(1, 2) * v[2] + camera.proj.at(1, 3)) / w;
    out.center[2] = (camera.proj.at(2, 2) * v[2] + camera.proj.at(2, 3)) / w;
    // T = J * W (2 x 3), pixels, y up: d(pixel) / d(local). J = [fx / w, 0, fx * x / w^2; 0, fy / w, fy * y / w^2]
    // (w = -z); orthographic: [fx, 0, 0; 0, fy, 0].
    const float fx = camera.proj.at(0, 0) * camera.width * 0.5f / w;
    const float fy = camera.proj.at(1, 1) * camera.height * 0.5f / w;
    const float jx = camera.orthographic ? 0.0f : fx * (v[0] / w);
    const float jy = camera.orthographic ? 0.0f : fy * (v[1] / w);
    float tx[3], ty[3];
    for (int c = 0; c < 3; ++c) {
        tx[c] = fx * in.viewWorld[c] + jx * in.viewWorld[6 + c];
        ty[c] = fy * in.viewWorld[3 + c] + jy * in.viewWorld[6 + c];
    }
    const std::array<float, 6>& s = cloud.covariance[index]; // xx, xy, xz, yy, yz, zz
    const auto apply = [&s](const float t[3], float o[3]) {
        o[0] = s[0] * t[0] + s[1] * t[1] + s[2] * t[2];
        o[1] = s[1] * t[0] + s[3] * t[1] + s[4] * t[2];
        o[2] = s[2] * t[0] + s[4] * t[1] + s[5] * t[2];
    };
    float sx[3], sy[3];
    apply(tx, sx);
    apply(ty, sy);
    const float xx = tx[0] * sx[0] + tx[1] * sx[1] + tx[2] * sx[2] + kSplatLowPass;
    const float xy = ty[0] * sx[0] + ty[1] * sx[1] + ty[2] * sx[2];
    const float yy = ty[0] * sy[0] + ty[1] * sy[1] + ty[2] * sy[2] + kSplatLowPass;
    // Eigenvectors of Sigma': the ellipse axes. The sum without cancellation gives the major direction.
    const float half = (xx - yy) * 0.5f;
    const float largest = std::max(std::abs(half), std::abs(xy)); // scaled: the squares of a huge splat overflow
    const float hs = largest > 0.0f ? half / largest : 0.0f;
    const float os = largest > 0.0f ? xy / largest : 0.0f;
    const float rs = std::sqrt(hs * hs + os * os);
    const float radius = largest * rs;
    const float mid = (xx + yy) * 0.5f;
    float ux = hs >= 0.0f ? hs + rs : os;
    float uy = hs >= 0.0f ? os : rs - hs;
    const float length = std::sqrt(ux * ux + uy * uy);
    ux = length > 0.0f ? ux / length : 1.0f;
    uy = length > 0.0f ? uy / length : 0.0f;
    const float major = std::sqrt(mid + radius);
    const float minor = std::sqrt(std::max(mid - radius, kSplatLowPass)); // never below the low-pass
    const float toX = 2.0f / camera.width, toY = 2.0f / camera.height;
    out.axes[0] = ux * major * toX;
    out.axes[1] = uy * major * toY;
    out.axes[2] = -uy * minor * toX;
    out.axes[3] = ux * minor * toY;
    // SH: the direction from the camera to the splat, in the splat's frame.
    const scene::Vec3 d = camera.orthographic
                              ? scene::Vec3{-camera.view.at(2, 0), -camera.view.at(2, 1), -camera.view.at(2, 2)}
                              : scene::normalize(scene::sub(p, camera.position));
    scene::Vec3 local;
    for (int r = 0; r < 3; ++r) {
        local[r] = in.shRotation[r * 3] * d[0] + in.shRotation[r * 3 + 1] * d[1] + in.shRotation[r * 3 + 2] * d[2];
    }
    const size_t coefficients = static_cast<size_t>((cloud.shDegree + 1) * (cloud.shDegree + 1));
    const scene::Vec3 rgb = shColor(&cloud.sh[index * coefficients], std::clamp(shDegree, 0, cloud.shDegree),
                                    scene::normalize(local));
    for (int k = 0; k < 3; ++k) {
        out.color[k] = std::clamp(rgb[k], 0.0f, 65504.0f); // the largest finite half: the target is RGBA16_FLOAT
    }
    const bool finite = std::isfinite(out.center[0]) && std::isfinite(out.center[1]) && std::isfinite(out.center[2]) &&
                        std::isfinite(out.axes[0]) && std::isfinite(out.axes[1]) && std::isfinite(out.axes[2]) &&
                        std::isfinite(out.axes[3]) && std::isfinite(rgb[0] + rgb[1] + rgb[2]);
    if (!finite) {
        return culled;
    }
    out.opacity = opacity;
    return out;
}

SplatView splatView(const asset::SplatCloud& cloud, uint32_t index, const scene::Mat4& world, const SplatCamera& camera,
                    int shDegree) {
    return splatView(cloud, index, splatInstance(world, camera), camera, shDegree);
}

void sortByKey(std::span<const uint32_t> keys, std::span<uint32_t> order) {
    const size_t n = std::min(keys.size(), order.size());
    std::iota(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(n), 0u);
    std::vector<uint32_t> other(n);
    std::span<uint32_t> from = order.first(n), to = other; // four passes: the result ends in `order`
    for (int shift = 0; shift < 32; shift += 8) {
        std::array<size_t, 256> at{};
        for (size_t i = 0; i < n; ++i) {
            ++at[(keys[i] >> shift) & 0xFFu];
        }
        size_t sum = 0;
        for (size_t& a : at) {
            sum += std::exchange(a, sum);
        }
        for (const uint32_t v : from) {
            to[at[(keys[v] >> shift) & 0xFFu]++] = v;
        }
        std::swap(from, to);
    }
}

std::vector<SplatRef> selectSplats(std::span<const asset::SplatCloud* const> instances, uint32_t budget) {
    uint64_t total = 0;
    for (const asset::SplatCloud* c : instances) {
        total += c->count;
    }
    std::vector<uint32_t> quota(instances.size());
    uint64_t given = 0;
    for (size_t i = 0; i < instances.size(); ++i) {
        const uint64_t count = instances[i]->count;
        quota[i] = static_cast<uint32_t>(total <= budget ? count : uint64_t(budget) * count / total); // < 2^64
        given += quota[i];
    }
    // The remainder is below the number of instances: one round is enough.
    uint64_t left = std::min<uint64_t>(total, budget) - given;
    for (size_t i = 0; i < instances.size() && left > 0; ++i) {
        if (quota[i] < instances[i]->count) {
            ++quota[i];
            --left;
        }
    }
    std::vector<SplatRef> out;
    out.reserve(static_cast<size_t>(std::min<uint64_t>(total, budget)));
    // Instances of one cloud share at most two quotas: select once per (cloud, quota).
    std::map<std::pair<const asset::SplatCloud*, uint32_t>, std::vector<uint32_t>> chosen;
    for (size_t i = 0; i < instances.size(); ++i) {
        const asset::SplatCloud& c = *instances[i];
        if (quota[i] == 0) {
            continue;
        }
        if (quota[i] >= c.count) {
            for (uint32_t s = 0; s < c.count; ++s) {
                out.push_back({static_cast<uint32_t>(i), s});
            }
            continue;
        }
        auto [it, fresh] = chosen.try_emplace({&c, quota[i]});
        if (fresh) {
            std::vector<uint32_t> index(c.count);
            std::iota(index.begin(), index.end(), 0u);
            std::nth_element(index.begin(), index.begin() + quota[i], index.end(), [&c](uint32_t a, uint32_t b) {
                return c.importance[a] != c.importance[b] ? c.importance[a] > c.importance[b] : a < b;
            });
            index.resize(quota[i]);
            index.shrink_to_fit();
            std::sort(index.begin(), index.end());
            it->second = std::move(index);
        }
        for (const uint32_t s : it->second) {
            out.push_back({static_cast<uint32_t>(i), s});
        }
    }
    return out;
}

} // namespace eng::renderer
