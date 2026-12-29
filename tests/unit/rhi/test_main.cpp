// RHI tests (plan F2 Task 2). One ctest entry per backend configuration:
//   rhi_unit_tests --rhi-backend=vulkan|d3d11|d3d11-warp|d3d11-fl10_0|d3d11-warp-fl10_0|d3d12|d3d12-warp|cross
//                  |gles-es300|gles-es320|webgpu
//                  [doctest options]
// `cross` (plan F2 Task 4, F7 Task 3) runs the backend-vs-backend suite rhi.cross and needs Vulkan, D3D11 and D3D12,
// the last two on hardware and WARP; OpenGL ES 3.2 (plan F10 Task 8) and WebGPU (plan F10 Task 10) when they are in the build.
// `d3d11-fl10_0` / `d3d11-warp-fl10_0` (plan F2 Task 7) cap the D3D11 feature level at 10_0 (T0) and run only
// suite rhi.t0: the FL11 suites use SM 5.0 shaders, which a T0 device rejects by design.
// `d3d12` / `d3d12-warp` (plan F7 Task 3) run suites rhi.device and rhi.d3d12.
// `d3d12-core` / `d3d12-warp-core` (plan F7 Task 2) run suite rhi.d3d12.core, `d3d12-removed` suite rhi.d3d12.removed
// (its own process: the test removes the device).
// `gles-es300` / `gles-es320` (plan F10 Task 2) cap the OpenGL ES version (tier 0 / tier 1) and run suites rhi.device and
// rhi.gles; `webgpu` runs rhi.device and rhi.webgpu.
// The backend is created once up front:
//   - created          -> "RHI backend: <name> (<adapter>, <api>)" is printed and the cases run;
//   - exit 3 (absent)  -> "SKIP: backend <name> not available: <reason>", exit 77 = ctest Skipped
//                         (visible in the ctest summary, never a silent pass);
//   - any other error  -> printed, exit 1 (a missing validation layer is exit 4 from createDevice and a
//                         failure here, plan F2 Global Constraints).
// Without --rhi-backend only the backend-independent suites run (rhi.shaderlib, rhi.layout, rhi.ibl, rhi.caps).
// --caps-json=<file> (plan F3 Task 1) runs only suite rhi.dumpcaps on that `headless --dump-caps` output.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "RhiTestEnv.h"
#include "../common/CrashReport.h"

namespace eng::rhi::test {
namespace {
BackendConfig g_backend;
std::string g_capsJson;
}
const BackendConfig& currentBackend() {
    return g_backend;
}
const std::string& capsJsonPath() {
    return g_capsJson;
}
} // namespace eng::rhi::test

int main(int argc, char** argv) {
    eng::test::installCrashReport(); // first-chance crash stack + minidump (tests/unit/common/CrashReport.h)
    using namespace eng::rhi;
    std::vector<char*> args;
    std::string backend;
    for (int i = 0; i < argc; ++i) {
        if (std::strncmp(argv[i], "--rhi-backend=", 14) == 0) {
            backend = argv[i] + 14;
        } else if (std::strncmp(argv[i], "--caps-json=", 12) == 0) {
            test::g_capsJson = argv[i] + 12;
        } else {
            args.push_back(argv[i]);
        }
    }
    doctest::Context ctx(static_cast<int>(args.size()), args.data());
    if (!test::g_capsJson.empty()) {
        ctx.setOption("test-suite", "rhi.dumpcaps");
    } else if (backend == "cross") {
        for (const char* name : {"vulkan", "d3d11", "d3d11-warp",
#if defined(ENG_RHI_HAS_GLES)
                                 "gles-es320",
#endif
#if defined(ENG_RHI_HAS_D3D12)
                                 "d3d12", "d3d12-warp",
#endif
#if defined(ENG_RHI_HAS_WEBGPU)
                                 "webgpu",
#endif
             }) {
            const std::string s = name;
            DeviceDesc d;
            d.backend = s == "vulkan"            ? Backend::Vulkan
                        : s == "webgpu"          ? Backend::WebGPU
                        : s.starts_with("d3d11") ? Backend::D3D11
                                                 : Backend::D3D12;
            d.warp = s.ends_with("-warp");
            if (s == "gles-es320") { // plan F10 Task 8
                d.backend = Backend::GLES;
                d.glesVersionCap = 320;
            }
            auto dev = createDevice(d);
            if (!dev) {
                if (dev.error().exitCode == kExitNoBackend) {
                    std::printf("SKIP: backend %s not available: %s\n", name, dev.error().message.c_str());
                    return 77;
                }
                std::printf("FAIL: backend %s: createDevice exit %d: %s\n", name, dev.error().exitCode,
                            dev.error().message.c_str());
                return 1;
            }
            std::printf("RHI backend: %s (adapter '%s', API %s)\n", name, (*dev)->caps().adapterName.c_str(),
                        (*dev)->caps().apiVersion.c_str());
        }
        std::fflush(stdout);
        ctx.setOption("test-suite", "rhi.cross");
    } else if (!backend.empty()) {
        test::BackendConfig& cfg = const_cast<test::BackendConfig&>(test::currentBackend());
        cfg.name = backend;
        if (backend == "vulkan") {
            cfg.desc.backend = Backend::Vulkan;
        } else if (backend == "d3d11" || backend == "d3d11-warp" || backend == "d3d11-fl10_0" ||
                   backend == "d3d11-warp-fl10_0") {
            cfg.desc.backend = Backend::D3D11;
            cfg.desc.warp = backend.rfind("d3d11-warp", 0) == 0;
            cfg.desc.d3d11FeatureLevelCap = backend.ends_with("-fl10_0") ? 0xa000 : 0;
        } else if (backend == "d3d12" || backend == "d3d12-warp" || backend == "d3d12-core" ||
                   backend == "d3d12-warp-core" || backend == "d3d12-removed") {
            cfg.desc.backend = Backend::D3D12;
            cfg.desc.warp = backend.starts_with("d3d12-warp");
        } else if (backend == "gles-es300" || backend == "gles-es320") {
            cfg.desc.backend = Backend::GLES;
            cfg.desc.glesVersionCap = backend == "gles-es300" ? 300 : 320;
        } else if (backend == "webgpu") {
            cfg.desc.backend = Backend::WebGPU;
        } else {
            std::printf("unknown --rhi-backend=%s\n", backend.c_str());
            return 2;
        }
        auto dev = createDevice(cfg.desc);
        if (!dev) {
            if (dev.error().exitCode == kExitNoBackend) {
                std::printf("SKIP: backend %s not available: %s\n", backend.c_str(), dev.error().message.c_str());
                return 77;
            }
            std::printf("FAIL: backend %s: createDevice exit %d: %s\n", backend.c_str(), dev.error().exitCode,
                        dev.error().message.c_str());
            return 1;
        }
        std::printf("RHI backend: %s (adapter '%s', API %s, tier %d)\n", backend.c_str(),
                    (*dev)->caps().adapterName.c_str(), (*dev)->caps().apiVersion.c_str(), (*dev)->caps().tier);
        std::fflush(stdout);
        // Only the suite(s) of this backend configuration.
        if (cfg.desc.d3d11FeatureLevelCap != 0) {
            ctx.setOption("test-suite", "rhi.t0");
        } else if (cfg.desc.backend == Backend::D3D12) {
            ctx.setOption("test-suite", backend == "d3d12-removed"    ? "rhi.d3d12.removed"
                                        : backend.ends_with("-core") ? "rhi.d3d12.core"
                                                                     : "rhi.device,rhi.d3d12");
        } else if (backend == "gles-es300") {
            ctx.setOption("test-suite", "rhi.device,rhi.gles");
            // Their shaders read storage buffers, which need OpenGL ES 3.2: unit.rhi.gles-es320 runs them.
            const char* const storage = "*test_compute.cpp,*test_dynamic_buffer.cpp";
            std::printf("not run on gles-es300: %s\n", storage);
            std::fflush(stdout);
            ctx.setOption("source-file-exclude", storage);
        } else if (cfg.desc.backend == Backend::GLES || cfg.desc.backend == Backend::WebGPU) {
            ctx.setOption("test-suite", cfg.desc.backend == Backend::GLES ? "rhi.device,rhi.gles" : "rhi.device,rhi.webgpu");
        } else {
            ctx.setOption("test-suite", ("rhi.device," + std::string(backend == "vulkan" ? "rhi.vulkan" : "rhi.d3d11")).c_str());
        }
    } else {
        // Plan F5 Task 3: an explicit --test-suite (ctest unit.rhi.caps) selects within the backend-independent suites.
        bool explicitSuite = false;
        for (const char* a : args) {
            explicitSuite = explicitSuite || std::strncmp(a, "--test-suite=", 13) == 0 || std::strncmp(a, "-ts=", 4) == 0;
        }
        if (!explicitSuite) {
            ctx.setOption("test-suite", "rhi.shaderlib,rhi.layout,rhi.ibl,rhi.caps");
        }
    }
    return ctx.run();
}
