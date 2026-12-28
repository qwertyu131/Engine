// NVIDIA DLSS (plan F9 Task 6). A stub until then, and in a build without the SDK.
#include "NgxInstance.h"
#include "upscale/Resolve.h"

namespace eng::upscale::detail {

Provider dlssProvider() {
    return {
        .kind = Kind::Dlss,
        .probe =
            [](rhi::IDevice&, const Options&) {
                Status s;
                s.reason = reason::builtWithout(Kind::Dlss);
                return s;
            },
        .create = [](rhi::IDevice&, const Options&) -> Result<std::unique_ptr<IUpscaler>> {
            return std::unexpected(Error{2, reason::builtWithout(Kind::Dlss)});
        },
        .vulkanNeeds = dlssVulkanNeeds,
    };
}

} // namespace eng::upscale::detail
