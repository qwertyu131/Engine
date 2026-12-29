#pragma once
// Which shaders the build of this host holds (ENG_RHI_SHADER_TARGETS in the top CMakeLists.txt): SPIR-V, DXBC and DXIL on
// Windows, MSL on macOS (plan F13 Task 4b), SPIR-V elsewhere (plan F12 Task 4). Fixed per host instead of read from the
// build, so that a Windows build that lost a target fails its tests.
#include <engine/rhi/Types.h>

#include <array>

namespace eng::test {

#ifdef _WIN32
inline constexpr bool kD3DShaders = true;
inline constexpr std::array<const char*, 3> kShaderTargets = {"spirv", "dxbc", "dxil"};
#elif defined(__APPLE__)
inline constexpr bool kD3DShaders = false;
inline constexpr std::array<const char*, 1> kShaderTargets = {"msl"};
#else
inline constexpr bool kD3DShaders = false;
inline constexpr std::array<const char*, 1> kShaderTargets = {"spirv"};
#endif

// The backend of a test that needs any one library.
#ifdef __APPLE__
inline constexpr rhi::Backend kHostBackend = rhi::Backend::Metal;
#else
inline constexpr rhi::Backend kHostBackend = rhi::Backend::Vulkan;
#endif

constexpr bool hasShaders(rhi::Backend b) {
#ifdef __APPLE__
    return b == rhi::Backend::Metal;
#else
    return b == rhi::Backend::Vulkan || (kD3DShaders && (b == rhi::Backend::D3D11 || b == rhi::Backend::D3D12));
#endif
}

} // namespace eng::test
