// The providers of this build and the status of every upscaler on a device (plan F9 Task 3).
#include "Resolve.h"
#include "Upscaler.h"

namespace eng::upscale {

std::span<const Provider>& detail::testProviders() {
    static std::span<const Provider> none;
    return none;
}

std::span<const Provider> providers() {
    if (!detail::testProviders().empty()) {
        return detail::testProviders();
    }
    static const Provider all[] = {detail::fsrProvider(), detail::dlssProvider(), detail::xessProvider()};
    return all;
}

StatusSet fixedStatus(rhi::IDevice& device) {
    StatusSet set;
    set[size_t(Kind::Fsr1)].available = true; // pixel passes: every tier
    set[size_t(Kind::Fsr1)].provider = kFsr1Provider;
    set[size_t(Kind::MetalFx)].reason = reason::unsupportedDevice(Kind::MetalFx, device.caps());
    return set;
}

StatusSet probeAll(rhi::IDevice& device, const Options& options) {
    StatusSet set = fixedStatus(device);
    for (const Provider& p : providers()) {
        set[size_t(p.kind)] = p.probe(device, options);
    }
    return set;
}

} // namespace eng::upscale
