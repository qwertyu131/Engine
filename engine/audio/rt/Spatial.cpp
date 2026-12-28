#include "audio/rt/Spatial.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <span>

namespace eng::audio::rt {
namespace {

// Double inside: the square of no float overflows there. Every result is finite, whatever comes in.
constexpr double kPi = std::numbers::pi;
constexpr double kNear = 0.01; // metres; closer than that a source has no direction
constexpr double kTiny = 1e-20;

using Vec3d = std::array<double, 3>;

Vec3d minus(const Vec3& a, const Vec3& b) noexcept {
    return {double{a[0]} - b[0], double{a[1]} - b[1], double{a[2]} - b[2]};
}
Vec3d wide(const Vec3& a) noexcept {
    return {a[0], a[1], a[2]};
}
double dot(const Vec3d& a, const Vec3d& b) noexcept {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
Vec3d cross(const Vec3d& a, const Vec3d& b) noexcept {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double length(const Vec3d& a) noexcept {
    return std::sqrt(dot(a, a));
}
// False, and v unchanged: it is shorter than `shortest` or not finite.
bool normalize(Vec3d& v, double shortest) noexcept {
    const double l = length(v);
    if (!(l >= shortest) || !std::isfinite(l)) {
        return false;
    }
    v = {v[0] / l, v[1] / l, v[2] / l};
    return true;
}
Vec3 narrow(const Vec3d& a) noexcept { // of a unit vector
    return {static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2])};
}

double clampTo(double x, double low, double high) noexcept { // NaN gives low
    return x > high ? high : x > low ? x : low;
}

struct Speaker {
    double degrees; // 0 = ahead, 90 = right
    uint32_t channel;
};
constexpr std::array<Speaker, 5> kSpeakers51{{{-110, 4}, {-30, 0}, {0, 2}, {30, 1}, {110, 5}}};
constexpr std::array<Speaker, 7> kSpeakers71{{{-150, 4}, {-90, 6}, {-30, 0}, {0, 2}, {30, 1}, {90, 7}, {150, 5}}};

void panRing(std::span<const Speaker> ring, double degrees, float* gains) noexcept {
    for (size_t i = ring.size(); i-- > 0;) { // from the last one: a direction exactly at a speaker finds the pair that starts there
        const Speaker& from = ring[i];
        const Speaker& to = ring[(i + 1) % ring.size()];
        const double span = to.degrees - from.degrees + (i + 1 == ring.size() ? 360 : 0);
        const double offset = degrees - from.degrees + (degrees < from.degrees ? 360 : 0);
        if (offset <= span) {
            gains[from.channel] = static_cast<float>(std::cos(offset / span * kPi / 2));
            gains[to.channel] = static_cast<float>(std::sin(offset / span * kPi / 2));
            return;
        }
    }
}

} // namespace

float attenuationGain(const Spatial& s, float distance) noexcept {
    if (s.attenuation == Attenuation::None) {
        return 1;
    }
    const double ref = s.refDistance > kTiny ? s.refDistance : kTiny;
    const double max = s.maxDistance > ref ? s.maxDistance : ref;
    const double rolloff = s.rolloff > 0 ? s.rolloff : 0;
    const double d = distance > max ? max : distance;
    if (d <= ref) {
        return 1;
    }
    double gain = 0;
    switch (s.attenuation) {
    case Attenuation::None: break;
    case Attenuation::Inverse: gain = ref / (ref + rolloff * (d - ref)); break;
    case Attenuation::Linear: gain = 1 - rolloff * (d - ref) / (max - ref); break;
    case Attenuation::Exponential: gain = std::pow(d / ref, -rolloff); break;
    }
    return static_cast<float>(clampTo(gain, 0, 1));
}

float coneGain(const Spatial& s, const Vec3& toListener) noexcept {
    Vec3d axis = wide(s.direction);
    Vec3d to = wide(toListener);
    if (!normalize(axis, kTiny) || !normalize(to, kNear)) {
        return 1;
    }
    const double angle = std::atan2(length(cross(axis, to)), dot(axis, to));
    const double inner = s.innerConeAngle / 2.0;
    const double outer = s.outerConeAngle / 2.0;
    if (angle <= inner) {
        return 1;
    }
    const double outerGain = clampTo(s.outerConeGain, 0, 1);
    if (!(angle < outer)) {
        return static_cast<float>(outerGain);
    }
    const double t = clampTo((angle - inner) / (outer - inner), 0, 1);
    return static_cast<float>(1 + (outerGain - 1) * t);
}

float dopplerPitch(const Spatial& s, const Listener& listener, float speedOfSound, float globalFactor) noexcept {
    const double c = speedOfSound;
    const double k = double{globalFactor} * s.dopplerFactor;
    Vec3d line = minus(listener.position, s.position);
    if (!(c > 0) || !(k > 0) || !normalize(line, kNear)) {
        return 1;
    }
    const double heard = c - k * dot(wide(listener.velocity), line);
    const double sent = c - k * dot(wide(s.velocity), line);
    if (heard > 0 && sent <= 0) {
        return 2; // faster than its own sound
    }
    const double pitch = heard / sent; // both below 0: listener and source fly together, faster than the sound
    return std::isnan(pitch) ? 1 : static_cast<float>(clampTo(pitch, 0.5, 2));
}

void panGains(const Vec3& direction, uint32_t channels, float* gains) noexcept {
    std::fill_n(gains, std::min(channels, kMaxChannels), 0.0f);
    if (channels == 1) {
        gains[0] = 1;
        return;
    }
    Vec3d d = wide(direction);
    if (!normalize(d, kTiny)) {
        d = {0, 0, -1};
    }
    if (channels == 6 || channels == 8) {
        const bool level = std::abs(d[0]) + std::abs(d[2]) > 1e-6; // else straight above or below: as ahead
        const double degrees = level ? std::atan2(d[0], -d[2]) * 180 / kPi : 0;
        panRing(channels == 6 ? std::span<const Speaker>(kSpeakers51) : std::span<const Speaker>(kSpeakers71), degrees, gains);
        return;
    }
    if (channels != 2) {
        return;
    }
    gains[0] = static_cast<float>(std::sqrt(std::max(0.0, (1 - d[0]) / 2)));
    gains[1] = static_cast<float>(std::sqrt(std::max(0.0, (1 + d[0]) / 2)));
}

Vec3 listenerDirection(const Listener& listener, const Vec3& position) noexcept {
    Vec3d to = minus(position, listener.position);
    Vec3d forward = wide(listener.forward);
    Vec3d up = wide(listener.up);
    if (!normalize(to, kNear) || !normalize(forward, kTiny) || !normalize(up, kTiny)) {
        return {};
    }
    Vec3d right = cross(forward, up);
    if (!normalize(right, 1e-5)) { // parallel
        return {};
    }
    return narrow({dot(to, right), dot(to, cross(right, forward)), -dot(to, forward)});
}

SpatialResult evaluateSpatial(const Spatial& s, const Listener& listener, const cmd::SetWorld& world, uint32_t channels) noexcept {
    const Vec3d line = minus(listener.position, s.position);
    // A float holds the distance, or it is too far away for one: the largest float then.
    const double distance = std::min(length(line), double{std::numeric_limits<float>::max()});
    const Vec3 toListener{static_cast<float>(clampTo(line[0], -1e30, 1e30)), static_cast<float>(clampTo(line[1], -1e30, 1e30)),
                          static_cast<float>(clampTo(line[2], -1e30, 1e30))};
    const double occlusion = clampTo(s.occlusion, 0, 1);
    SpatialResult r;
    r.gain = attenuationGain(s, static_cast<float>(distance)) * coneGain(s, toListener) * static_cast<float>(1 - 0.7 * occlusion);
    r.pitch = dopplerPitch(s, listener, world.speedOfSound, world.dopplerFactor);
    r.lowPassHz = static_cast<float>(20000 * std::pow(800.0 / 20000.0, occlusion)); // occlusion 0: exactly 20000
    r.direction = listenerDirection(listener, s.position);
    panGains(r.direction, channels, r.pan.data());
    return r;
}

std::optional<Pose> poseOfMatrix(const std::array<float, 16>& m) noexcept {
    if (!std::ranges::all_of(m, [](float v) { return std::isfinite(v); })) {
        return std::nullopt;
    }
    Pose pose;
    pose.position = {m[12], m[13], m[14]};
    Vec3d forward{-double{m[8]}, -double{m[9]}, -double{m[10]}};
    if (normalize(forward, kTiny)) {
        pose.forward = narrow(forward);
    }
    Vec3d up{m[4], m[5], m[6]};
    if (normalize(up, kTiny)) {
        pose.up = narrow(up);
    }
    return pose;
}

std::optional<Pose> poseOfLookAt(const Vec3& position, const Vec3& target, const Vec3& up) noexcept {
    Vec3d forward = minus(target, position);
    Vec3d upward = wide(up);
    if (!std::isfinite(length(forward)) || !std::isfinite(length(upward))) {
        return std::nullopt;
    }
    Pose pose;
    pose.position = position;
    if (normalize(forward, kTiny)) {
        pose.forward = narrow(forward);
    }
    if (normalize(upward, kTiny)) {
        pose.up = narrow(upward);
    }
    return pose;
}

Vec3 Motion::step(const Vec3& newPosition, double seconds) noexcept {
    Vec3 velocity{};
    if (known && seconds > 0) {
        const Vec3d way = minus(newPosition, position);
        if (length(way) / seconds < 1e30) { // else a jump; also NaN
            velocity = {static_cast<float>(way[0] / seconds), static_cast<float>(way[1] / seconds),
                        static_cast<float>(way[2] / seconds)};
        }
    }
    position = newPosition;
    known = true;
    return velocity;
}

} // namespace eng::audio::rt
