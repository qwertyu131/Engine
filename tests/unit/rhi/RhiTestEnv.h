#pragma once
// Environment of the RHI tests: the shader library directory (written by the `shaders` build step,
// UTF-8 compile definition) and the backend configurations a test binary run covers.
#include "rhi/Rhi.h"
#include "rhi/ShaderLibrary.h"

#include <filesystem>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace eng::rhi::test {

inline std::filesystem::path shaderLibDir() {
    return pathFromUtf8(ENG_TEST_SHADER_LIB_DIR);
}

// The key of a shader without permutations: every glsl-es300 output is a "-t0" one (rhi::tierKey). The other tier 0 device,
// D3D11 at FL10_x, keeps "default": not every shader has "default-t0" there.
inline const char* defaultKey(const DeviceCaps& caps) {
    return caps.backend == Backend::GLES && caps.tier == 0 ? "default-t0" : "default";
}

// tests/assets of the source tree (cube_faces.png: plan F2 Task 3).
inline std::filesystem::path assetDir() {
    return pathFromUtf8(ENG_TEST_ASSET_DIR);
}

// <temp>/<stem>_<process id>: two build trees may run the same test at once, and a fixed name lets one process remove the
// other's files.
inline std::filesystem::path perProcessTempDir(const std::string& stem) {
#if defined(_WIN32)
    const int pid = _getpid();
#else
    const int pid = static_cast<int>(getpid());
#endif
    return std::filesystem::temp_directory_path() / (stem + "_" + std::to_string(pid));
}

struct BackendConfig {
    std::string name; // vulkan | d3d11 | d3d11-warp | d3d12-core | gles-es300 | ... (test_main.cpp)
    DeviceDesc desc;
};

// Set by test_main.cpp from --rhi-backend=<name> (one ctest entry per backend configuration).
const BackendConfig& currentBackend();

// Set by test_main.cpp from --caps-json=<file> (suite rhi.dumpcaps, plan F3 Task 1): a JSON file written by
// `headless --dump-caps`. Empty otherwise.
const std::string& capsJsonPath();

} // namespace eng::rhi::test
