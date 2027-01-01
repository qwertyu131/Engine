#pragma once
// The --layer option syntax of apps/headless and apps/viewer, header-only so every host parses it the same way through the
// facade:
//
//   anim=<i|name>[,time=<s>][,weight=<w>][,root=<node i|name>]...[,exclude=<node i|name>]...[,loop=0|1]
//
// anim is required; time defaults to 0 (seconds, finite), weight to 1 ([0, 1]), loop to 1. root / exclude may repeat
// (AnimationLayer::maskRoots / maskExclude; no root = a full-body layer). A value of decimal digits only is an
// index, anything else a name (the first animation / node with that name, Renderer::findNode).
//
// Thread: parseLayerSpec any thread, resolveLayerSpec the render thread (it asks the Renderer). Errors are messages for the
// user (std::string), not eng::Error. An unknown scene has no animations: "anim=<v>: no such animation (0 animations)".
#include <engine/Renderer.h>

#include <charconv>
#include <clocale>
#include <cmath>
#include <cstdlib>
#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <vector>

#if defined(__APPLE__)
#include <xlocale.h> // strtod_l
#endif

namespace eng {

struct LayerSpec {
    std::string anim;
    double time = 0.0;
    float weight = 1.0f;
    bool loop = true;
    std::vector<std::string> roots, excludes;
};

namespace layer_spec_detail {
inline bool isIndex(std::string_view v) {
    if (v.empty() || v.size() > 9) {
        return false;
    }
    for (const char c : v) {
        if (c < '0' || c > '9') {
            return false;
        }
    }
    return true;
}

// The whole of `s` as a number, as std::from_chars reads it, but without "inf" and "nan", which parseLayerSpec refuses anyway.
// The locale of the process has no effect. false leaves `v` as it is.
inline bool parseNumberFallback(std::string_view s, auto& v) {
    if (s.starts_with('+') || s.find_first_not_of("0123456789.eE+-") != std::string_view::npos) {
        return false;
    }
#if defined(_WIN32)
    static const _locale_t c = _create_locale(LC_ALL, "C");
#elif defined(__APPLE__)
    const locale_t c = LC_C_LOCALE;
#else
    static const locale_t c = newlocale(LC_ALL_MASK, "C", locale_t{});
#endif
    const std::string text(s); // the functions of C need a terminator
    char* end = nullptr;
    auto n = v;
    if constexpr (sizeof(v) == sizeof(float)) {
#if defined(_WIN32)
        n = _strtof_l(text.c_str(), &end, c);
#else
        n = strtof_l(text.c_str(), &end, c);
#endif
    } else {
#if defined(_WIN32)
        n = _strtod_l(text.c_str(), &end, c);
#else
        n = strtod_l(text.c_str(), &end, c);
#endif
    }
    // A number that is too large gives infinity, and one that is too small zero although it has a digit other than 0.
    const std::string_view digits = s.substr(0, s.find_first_of("eE"));
    if (text.empty() || end != text.c_str() + text.size() || !std::isfinite(n) ||
        (n == 0 && digits.find_first_of("123456789") != std::string_view::npos)) {
        return false;
    }
    v = n;
    return true;
}
} // namespace layer_spec_detail

// Parses one spec. The error is the message without the host's "--layer <n>: " prefix.
inline std::expected<LayerSpec, std::string> parseLayerSpec(std::string_view spec) {
    // The whole of `s` as a number. libc++ of Xcode 16.4 has std::from_chars only for integers.
    const auto parseNumber = [](std::string_view s, auto& v) {
        if constexpr (requires { std::from_chars(s.data(), s.data(), v); }) {
            const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
            return !s.empty() && ec == std::errc() && p == s.data() + s.size();
        } else {
            return layer_spec_detail::parseNumberFallback(s, v);
        }
    };
    LayerSpec out;
    bool haveAnim = false;
    size_t pos = 0;
    while (pos <= spec.size()) {
        const size_t comma = spec.find(',', pos);
        const std::string_view item = spec.substr(pos, comma == std::string_view::npos ? std::string_view::npos
                                                                                      : comma - pos);
        pos = comma == std::string_view::npos ? spec.size() + 1 : comma + 1;
        const size_t eq = item.find('=');
        if (eq == std::string_view::npos || eq == 0) {
            return std::unexpected(std::format("expected key=value (got '{}')", item));
        }
        const std::string_view key = item.substr(0, eq), val = item.substr(eq + 1);
        if (key == "anim") {
            if (val.empty()) {
                return std::unexpected(std::string("bad value '' for anim"));
            }
            out.anim = std::string(val);
            haveAnim = true;
        } else if (key == "time") {
            double t = 0.0;
            if (!parseNumber(val, t) || !std::isfinite(t)) {
                return std::unexpected(std::format("bad value '{}' for time (a finite number of seconds)", val));
            }
            out.time = t;
        } else if (key == "weight") {
            float w = 0.0f;
            if (!parseNumber(val, w) || !(w >= 0.0f && w <= 1.0f)) {
                return std::unexpected(std::format("bad value '{}' for weight (a number in [0, 1])", val));
            }
            out.weight = w;
        } else if (key == "loop") {
            if (val != "0" && val != "1") {
                return std::unexpected(std::format("bad value '{}' for loop (0 or 1)", val));
            }
            out.loop = val == "1";
        } else if (key == "root" || key == "exclude") {
            if (val.empty()) {
                return std::unexpected(std::format("bad value '' for {}", key));
            }
            (key == "root" ? out.roots : out.excludes).emplace_back(val);
        } else {
            return std::unexpected(std::format("unknown key '{}' (anim, time, weight, root, exclude, loop)", key));
        }
    }
    if (!haveAnim) {
        return std::unexpected(std::string("anim is required"));
    }
    return out;
}

// Resolves the animation and node names / indices of `spec` on `scene`. The error names the field ("anim=<v>: no such
// animation (<n> animations)", "root=<v>: no such node", "exclude=<v>: no such node").
inline std::expected<AnimationLayer, std::string> resolveLayerSpec(const Renderer& renderer, SceneHandle scene,
                                                                   const LayerSpec& spec) {
    AnimationLayer l;
    const std::vector<AnimationInfo> anims = renderer.animations(scene);
    bool found = false;
    if (layer_spec_detail::isIndex(spec.anim)) {
        const auto i = static_cast<uint32_t>(std::stoul(spec.anim));
        found = i < anims.size();
        l.animation = i;
    } else {
        for (size_t i = 0; i < anims.size() && !found; ++i) {
            if (anims[i].name == spec.anim) {
                l.animation = static_cast<uint32_t>(i);
                found = true;
            }
        }
    }
    if (!found) {
        return std::unexpected(std::format("anim={}: no such animation ({} animations)", spec.anim, anims.size()));
    }
    const size_t nodeCount = renderer.nodes(scene).size();
    for (const auto& [key, names, list] : {std::tuple<const char*, const std::vector<std::string>*,
                                                      std::vector<uint32_t>*>{"root", &spec.roots, &l.maskRoots},
                                           {"exclude", &spec.excludes, &l.maskExclude}}) {
        for (const std::string& v : *names) {
            if (layer_spec_detail::isIndex(v)) {
                const auto i = static_cast<uint32_t>(std::stoul(v));
                if (i >= nodeCount) {
                    return std::unexpected(std::format("{}={}: no such node ({} nodes)", key, v, nodeCount));
                }
                list->push_back(i);
            } else if (auto n = renderer.findNode(scene, v)) {
                list->push_back(*n);
            } else {
                return std::unexpected(std::format("{}={}: no such node", key, v));
            }
        }
    }
    l.time = spec.time;
    l.weight = spec.weight;
    l.loop = spec.loop;
    return l;
}

} // namespace eng
