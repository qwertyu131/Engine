#include "audio/system/DevicePoll.h"

#include <algorithm>
#include <utility>

namespace eng::audio {

std::optional<DevicePoll::List> DevicePoll::tick(double seconds, const std::function<List()>& enumerate) {
    return due(seconds) ? compare(enumerate()) : std::nullopt;
}

bool DevicePoll::due(double seconds) {
    if (interval_ <= 0) {
        waited_ = 0;
        return false;
    }
    waited_ += seconds;
    if (waited_ < interval_) {
        return false;
    }
    waited_ = 0; // a long pause is one poll, not many
    return true;
}

std::optional<DevicePoll::List> DevicePoll::compare(List list) {
    const auto same = [](const DeviceInfo& a, const DeviceInfo& b) {
        return a.id == b.id && a.name == b.name && a.kind == b.kind && a.isDefault == b.isDefault;
    };
    const bool changed = last_ && !std::ranges::equal(*last_, list, same);
    last_ = std::move(list);
    return changed ? last_ : std::nullopt;
}

} // namespace eng::audio
