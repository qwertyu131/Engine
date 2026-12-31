// apps/android/BackendChoice.h (plan F11 Task 8).
#include "BackendChoice.h"

#include <doctest/doctest.h>

#include <vector>

using eng::rhi::Backend;

TEST_CASE("Vulkan first, then OpenGL ES with the reason") {
    using R = eng::Result<int>;
    std::vector<Backend> tried;
    const auto with = [&](std::vector<Backend> compiled, R vulkan, R gles) {
        tried.clear();
        return eng::viewer::chooseBackend<int>(compiled, [&](Backend b) {
            tried.push_back(b);
            return b == Backend::Vulkan ? vulkan : gles;
        });
    };
    const R missing = std::unexpected(eng::Error{3, "no Vulkan device"}), broken = std::unexpected(eng::Error{5, "device lost"});

    const auto first = with({Backend::GLES, Backend::Vulkan}, 1, 2);
    REQUIRE(first.has_value());
    CHECK((first->backend == Backend::Vulkan));
    CHECK(first->value == 1);
    CHECK(first->notice.empty());
    CHECK((tried == std::vector{Backend::Vulkan}));

    const auto second = with({Backend::Vulkan, Backend::GLES}, missing, 2);
    REQUIRE(second.has_value());
    CHECK((second->backend == Backend::GLES));
    CHECK(second->notice == "gles is used. vulkan: no Vulkan device");

    const auto only = with({Backend::GLES}, 1, 2);
    REQUIRE(only.has_value());
    CHECK(only->notice == "gles is used. vulkan: not in this build");

    const auto none = with({Backend::Vulkan}, missing, 2);
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error().exitCode == 3);
    CHECK(none.error().message == "vulkan: no Vulkan device; gles: not in this build");

    const auto error = with({Backend::Vulkan, Backend::GLES}, broken, 2); // not a reason to try another one
    REQUIRE_FALSE(error.has_value());
    CHECK(error.error().exitCode == 5);
}
