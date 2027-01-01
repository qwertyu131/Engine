// The engine as an app loads it: one shared library with the public facade inside (tests/android/CMakeLists.txt). Building it
// is the check; nothing runs it yet.
#include <engine/Renderer.h>
#include <engine/Version.h>

#include <cstdint>

extern "C" __attribute__((visibility("default"))) int engLinkCheck() {
    eng::RendererDesc desc;
    desc.backend = eng::rhi::Backend::Vulkan;
    const auto renderer = eng::Renderer::create(desc);
    return renderer ? 0 : renderer.error().exitCode;
}
