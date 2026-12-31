// RHI tests (plan F2 Task 2). One ctest entry per backend configuration:
//   rhi_unit_tests --rhi-backend=vulkan|d3d11|d3d11-warp|d3d11-fl10_0|d3d11-warp-fl10_0|d3d12|d3d12-warp|cross
//                  |gles-es300|gles-es320|webgpu
//                  |metal|metal-swapchain|metal-points|metal-no-layer
//                  [doctest options]
// `cross` (plan F2 Task 4, F7 Task 3) runs the backend-vs-backend suite rhi.cross and needs Vulkan, D3D11 and D3D12,
// the last two on hardware and WARP.
// `d3d11-fl10_0` / `d3d11-warp-fl10_0` (plan F2 Task 7) cap the D3D11 feature level at 10_0 (T0) and run only
// suite rhi.t0: the FL11 suites use SM 5.0 shaders, which a T0 device rejects by design.
// `d3d12` / `d3d12-warp` (plan F7 Task 3) run suites rhi.device and rhi.d3d12.
// `d3d12-core` / `d3d12-warp-core` (plan F7 Task 2) run suite rhi.d3d12.core, `d3d12-removed` suite rhi.d3d12.removed
// (its own process: the test removes the device).
// `gles-es300` / `gles-es320` (plan F10 Task 2) cap the OpenGL ES version (tier 0 / tier 1) and run suites rhi.device and
// rhi.gles; `webgpu` runs rhi.device and rhi.webgpu.
// `metal` (plan F13 Task 5) sets up the API validation layer and runs suites rhi.device and rhi.metal; `metal-no-layer` runs
// rhi.metal.nolayer without the layer, and creates no device up front. `metal-swapchain` (Task 7) and `metal-points` run the
// suites rhi.metal.swapchain and rhi.metal.points in processes of their own.
// The backend is created once up front:
//   - created          -> "RHI backend: <name> (<adapter>, <api>)" is printed and the cases run;
//   - exit 3 (absent)  -> "SKIP: backend <name> not available: <reason>", exit 77 = ctest Skipped
//                         (visible in the ctest summary, never a silent pass);
//   - any other error  -> printed, exit 1 (a missing validation layer is exit 4 from createDevice and a
//                         failure here, plan F2 Global Constraints).
// With --foreign (plan F9 Task 2) a backend runs only suite rhi.foreign.
// Without --rhi-backend only the backend-independent suites run (rhi.shaderlib, rhi.layout, rhi.ibl, rhi.caps,
// rhi.surface).
// --caps-json=<file> (plan F3 Task 1) runs only suite rhi.dumpcaps on that `headless --dump-caps` output.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "RhiTestEnv.h"
#include "../common/CrashReport.h"
#if defined(ENG_RHI_HAS_METAL)
#include "MetalValidation.h"
#endif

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
    bool foreign = false;
    for (int i = 0; i < argc; ++i) {
        if (std::strncmp(argv[i], "--rhi-backend=", 14) == 0) {
            backend = argv[i] + 14;
        } else if (std::strncmp(argv[i], "--caps-json=", 12) == 0) {
            test::g_capsJson = argv[i] + 12;
        } else if (std::strcmp(argv[i], "--foreign") == 0) {
            foreign = true;
        } else {
            args.push_back(argv[i]);
        }
    }
    doctest::Context ctx(static_cast<int>(args.size()), args.data());
#if defined(ENG_RHI_HAS_METAL)
    if (backend == "metal-no-layer") {
        ctx.setOption("test-suite", "rhi.metal.nolayer");
        return ctx.run();
    }
    eng::app::prepareMetalValidation(backend.starts_with("metal"));
#endif
    if (!test::g_capsJson.empty()) {
        ctx.setOption("test-suite", "rhi.dumpcaps");
    } else if (backend == "cross") {
        for (const char* name : {"vulkan", "d3d11", "d3d11-warp",
#if defined(ENG_RHI_HAS_D3D12)
                                 "d3d12", "d3d12-warp",
#endif
             }) {
            const std::string s = name;
            DeviceDesc d;
            d.backend = s == "vulkan" ? Backend::Vulkan : s.starts_with("d3d11") ? Backend::D3D11 : Backend::D3D12;
            d.warp = s.ends_with("-warp");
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
        } else if (backend == "metal" || backend == "metal-swapchain" || backend == "metal-points") {
            cfg.desc.backend = Backend::Metal;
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
        if (foreign) {
            ctx.setOption("test-suite", "rhi.foreign");
        } else if (cfg.desc.d3d11FeatureLevelCap != 0) {
            ctx.setOption("test-suite", "rhi.t0");
        } else if (cfg.desc.backend == Backend::D3D12) {
            ctx.setOption("test-suite", backend == "d3d12-removed"    ? "rhi.d3d12.removed"
                                        : backend.ends_with("-core") ? "rhi.d3d12.core"
                                                                     : "rhi.device,rhi.d3d12");
        } else if (cfg.desc.backend == Backend::GLES || cfg.desc.backend == Backend::WebGPU) {
            ctx.setOption("test-suite", cfg.desc.backend == Backend::GLES ? "rhi.device,rhi.gles" : "rhi.device,rhi.webgpu");
        } else if (cfg.desc.backend == Backend::Metal) {
            ctx.setOption("test-suite", backend == "metal-points"      ? "rhi.metal.points"
                                        : backend == "metal-swapchain" ? "rhi.metal.swapchain"
                                                                       : "rhi.device,rhi.metal");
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
            ctx.setOption("test-suite", "rhi.shaderlib,rhi.layout,rhi.ibl,rhi.caps,rhi.surface");
        }
    }
    return ctx.run();
}
