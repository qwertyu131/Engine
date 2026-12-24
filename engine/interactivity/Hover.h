#pragma once
// Pointer input of a behaviour graph (plan F16 Task 5): KHR_node_hoverability and KHR_node_selectability.
//
// Hover and select use one hit test, as both extensions require; only the nodes that a ray passes through differ. The hit
// node receives the event first, then its ancestors:
//   event/onSelect    up to the root;
//   event/onHoverOut  from the old node up to, but not including, the lowest node whose subtree has both the old and the
//                     new one; then event/onHoverIn from the new node in the same way.
#include "scene/Picking.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace eng::interactivity {

struct PointerRay {
    scene::Ray ray;
    int32_t controller = 0;
};

enum class HitFilter : uint8_t {
    Hover, // passes through nodes that are not hoverable
    Select // passes through nodes that are not selectable
};

using HitTest = std::function<std::optional<scene::Hit>(const scene::Ray&, HitFilter)>;
using ParentOf = std::function<std::optional<uint32_t>(uint32_t node)>;

// `node` and its ancestors, lowest first, without the ones that are `other` or an ancestor of it.
std::vector<uint32_t> eventPath(uint32_t node, std::optional<uint32_t> other, const ParentOf& parent);

} // namespace eng::interactivity
