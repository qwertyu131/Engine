#pragma once
// Finds a changed device list by polling (plan F17 Task 7): miniaudio does not report one. Reading the list can take milliseconds,
// so AudioDevices.cpp reads it on the Worker and uses the two halves, `due` and `compare`; `tick` is both in one call.
#include <engine/audio/Types.h>

#include <functional>
#include <optional>
#include <vector>

namespace eng::audio {

class DevicePoll {
public:
    using List = std::vector<DeviceInfo>;

    void setInterval(double seconds) { interval_ = seconds; } // au.DevicePollSeconds; 0 = off

    // Calls `enumerate` each interval; a changed list, else nullopt. The first list is only remembered.
    std::optional<List> tick(double seconds, const std::function<List()>& enumerate);

    bool due(double seconds);                // has the interval passed? Then it starts again.
    std::optional<List> compare(List list);  // with the last one: ids, names, kinds, defaults and order

private:
    double interval_ = 1.0;
    double waited_ = 0;
    std::optional<List> last_;
};

} // namespace eng::audio
