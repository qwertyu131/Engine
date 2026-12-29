#pragma once
// Which shaders the build of this host holds (ENG_RHI_SHADER_TARGETS in the top CMakeLists.txt): SPIR-V, DXBC and DXIL on
// Windows, SPIR-V elsewhere (plan F12 Task 4). Fixed per host instead of read from the build, so that a Windows build that
// lost a target fails its tests.
#include <engine/rhi/Types.h>

#include <array>

namespace eng::test {

#ifdef _WIN32
inline constexpr bool kD3DShaders = true;
inline constexpr std::array<const char*, 3> kShaderTargets = {"spirv", "dxbc", "dxil"};
#else
inline constexpr bool kD3DShaders = false;
inline constexpr std::array<const char*, 1> kShaderTargets = {"spirv"};
#endif

constexpr bool hasShaders(rhi::Backend b) {
    return b == rhi::Backend::Vulkan || kD3DShaders;
}

} // namespace eng::test
