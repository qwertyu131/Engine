// The AMD FSR SDK (plan F9 Task 5). A stub until then, and in a build without the SDK.
#include "FsrApi.h"
#include "upscale/Resolve.h"

namespace eng::upscale::detail {

Provider fsrProvider() {
    return {
        .kind = Kind::Fsr,
        .probe =
            [](rhi::IDevice&, const Options&) {
                Status s;
                s.reason = reason::builtWithout(Kind::Fsr);
                return s;
            },
        .create = [](rhi::IDevice&, const Options&) -> Result<std::unique_ptr<IUpscaler>> {
            return std::unexpected(Error{2, reason::builtWithout(Kind::Fsr)});
        },
        .vulkanNeeds = fsrVulkanNeeds,
    };
}

} // namespace eng::upscale::detail
