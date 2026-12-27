#include "audio/system/DevicePoll.h"

namespace eng::audio {

// Neutral body: F17 Task 7 replaces it.
std::optional<DevicePoll::List> DevicePoll::tick(double, const std::function<List()>&) {
    return std::nullopt;
}

} // namespace eng::audio
