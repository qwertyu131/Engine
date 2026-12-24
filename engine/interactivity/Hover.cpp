#include "interactivity/Hover.h"

namespace eng::interactivity {

std::vector<uint32_t> eventPath(uint32_t node, std::optional<uint32_t> other, const ParentOf& parent) {
    const auto toRoot = [&](std::optional<uint32_t> n) {
        std::vector<uint32_t> path;
        for (; n; n = parent(*n)) {
            path.push_back(*n);
        }
        return path;
    };
    std::vector<uint32_t> path = toRoot(node);
    const std::vector<uint32_t> others = toRoot(other);
    for (auto o = others.rbegin(); o != others.rend() && !path.empty() && path.back() == *o; ++o) {
        path.pop_back();
    }
    return path;
}

} // namespace eng::interactivity
