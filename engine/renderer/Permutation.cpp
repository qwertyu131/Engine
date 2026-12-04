// Permutation keys (plan F5 Task 4). See Permutation.h.
#include "Permutation.h"

#include "core/Assert.h"

#include <charconv>
#include <vector>

namespace eng::renderer {

namespace {

struct Axis {
    std::string_view axis;   // compile_shaders.py axis name
    std::string_view prefix; // KEY_NAMES
    uint8_t bit;             // FeatureGroup (0: TIER)
};
constexpr Axis kAxes[] = {
    {"TIER", "T", 0},
    {"FG_SKIN", "SKIN", FG_SKIN},
    {"FG_MORPH", "MORPH", FG_MORPH},
    {"FG_UNLIT", "UNLIT", FG_UNLIT},
};

const Axis* findAxis(std::string_view name) {
    for (const Axis& a : kAxes) {
        if (a.axis == name) {
            return &a;
        }
    }
    return nullptr;
}

} // namespace

std::string PermutationKey::name(std::span<const std::string_view> axes) const {
    std::string out;
    uint8_t named = 0;
    for (const std::string_view axisName : axes) {
        const Axis* a = findAxis(axisName);
        ENG_ASSERT_MSG(a != nullptr, "PermutationKey::name: unknown axis");
        if (!a) {
            continue;
        }
        if (!out.empty()) {
            out += '_';
        }
        out += a->prefix;
        if (a->bit == 0) {
            out += std::to_string(tier);
        } else {
            out += (groups & a->bit) ? '1' : '0';
            named |= a->bit;
        }
    }
    ENG_ASSERT_MSG((groups & ~named) == 0, "PermutationKey::name: a group outside the shader's axes is set");
    return out;
}

PermutationKey permutationFor(int tier, const DeformPlan& plan, bool skinned, bool morphed,
                              const MaterialKeyBits& material) {
    ENG_ASSERT_MSG(!(material.unlit && (material.layer || material.transmission)),
                   "permutationFor: FG_UNLIT excludes the lit feature groups");
    PermutationKey k;
    k.tier = static_cast<uint8_t>(tier);
    if (skinned && plan.skin != DeformPath::Cpu) {
        k.groups |= FG_SKIN;
    }
    if (morphed && plan.morph != DeformPath::Cpu) {
        k.groups |= FG_MORPH;
    }
    if (material.unlit) {
        k.groups |= FG_UNLIT; // plan F6 Task 3
    }
    return k;
}

std::optional<PermutationKey> parsePermutationKey(std::string_view key, std::span<const std::string_view> axes) {
    std::vector<std::string_view> parts;
    for (size_t pos = 0;;) {
        const size_t end = key.find('_', pos);
        parts.push_back(key.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos));
        if (end == std::string_view::npos) {
            break;
        }
        pos = end + 1;
    }
    if (parts.size() != axes.size()) {
        return std::nullopt;
    }
    PermutationKey k;
    for (size_t i = 0; i < axes.size(); ++i) {
        const Axis* a = findAxis(axes[i]);
        if (!a || !parts[i].starts_with(a->prefix)) {
            return std::nullopt;
        }
        const std::string_view digits = parts[i].substr(a->prefix.size());
        unsigned v = 0;
        const auto [p, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), v);
        if (digits.size() != 1 || ec != std::errc() || p != digits.data() + digits.size() || v > (a->bit ? 1u : 2u)) {
            return std::nullopt;
        }
        if (a->bit == 0) {
            k.tier = static_cast<uint8_t>(v);
        } else if (v) {
            k.groups |= a->bit;
        }
    }
    return k;
}

} // namespace eng::renderer
