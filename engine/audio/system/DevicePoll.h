#pragma once
// Finds a changed device list by polling (plan F17 Task 7).
#include <engine/audio/Types.h>

#include <functional>
#include <optional>
#include <vector>

namespace eng::audio {

class DevicePoll {
public:
    using List = std::vector<DeviceInfo>;
    // Calls `enumerate` each au.DevicePollSeconds; a changed list, else nullopt.
    std::optional<List> tick(double seconds, const std::function<List()>& enumerate);
};

} // namespace eng::audio
