// Intel XeSS (plan F9 Task 7). A stub until then, and in a build without the SDK.
#include "XessApi.h"
#include "upscale/Resolve.h"

namespace eng::upscale::detail {

Provider xessProvider() {
    return {
        .kind = Kind::Xess,
        .probe =
            [](rhi::IDevice&, const Options&) {
                Status s;
                s.reason = reason::builtWithout(Kind::Xess);
                return s;
            },
        .create = [](rhi::IDevice&, const Options&) -> Result<std::unique_ptr<IUpscaler>> {
            return std::unexpected(Error{2, reason::builtWithout(Kind::Xess)});
        },
        .vulkanNeeds = xessVulkanNeeds,
    };
}

} // namespace eng::upscale::detail
