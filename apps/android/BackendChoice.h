#pragma once
// Which backend the app draws with (plan F11 Task 8): Vulkan, else OpenGL ES with the reason. No Android header: tested on every
// platform (tests/unit/platform/test_backend_choice.cpp).
#include <engine/Result.h>
#include <engine/rhi/Types.h>

#include <algorithm>
#include <span>
#include <string>
#include <utility>

namespace eng::viewer {

template <class T>
struct ChosenBackend {
    T value;
    rhi::Backend backend{};
    std::string notice; // why it is not the first choice; empty when it is
};

// `create(backend)` returns Result<T>. Error{3} (the device or the build has no such backend) goes on to the next one, any other
// error ends the choice. Error{3} with every reason when there is none.
template <class T, class Create>
Result<ChosenBackend<T>> chooseBackend(std::span<const rhi::Backend> compiled, Create&& create) {
    std::string why;
    for (const rhi::Backend b : {rhi::Backend::Vulkan, rhi::Backend::GLES}) {
        const std::string name = rhi::toString(b);
        std::string reason = "not in this build";
        if (std::find(compiled.begin(), compiled.end(), b) != compiled.end()) {
            Result<T> made = create(b);
            if (made) {
                return ChosenBackend<T>{std::move(*made), b, why.empty() ? std::string() : name + " is used. " + why};
            }
            if (made.error().exitCode != rhi::kExitNoBackend) {
                return std::unexpected(made.error());
            }
            reason = made.error().message;
        }
        why += (why.empty() ? "" : "; ") + name + ": " + reason;
    }
    return std::unexpected(Error{rhi::kExitNoBackend, why});
}

} // namespace eng::viewer
