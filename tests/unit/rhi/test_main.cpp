// RHI tests (plan F2 Task 2). One ctest entry per backend configuration:
//   rhi_unit_tests --rhi-backend=vulkan|d3d11|d3d11-warp|d3d11-fl10_0|d3d11-warp-fl10_0|d3d12|d3d12-warp|cross
//                  |gles-es300|gles-es320|webgpu
//                  |metal|metal-swapchain|metal-points|metal-no-layer
//                  [doctest options]
// `cross` (plan F2 Task 4, F7 Task 3) runs the backend-vs-backend suite rhi.cross and needs Vulkan, D3D11 and D3D12,
// the last two on hardware and WARP; OpenGL ES 3.2 (plan F10 Task 8) and WebGPU (plan F10 Task 10) when they are in the build.
// Without an OpenGL ES 3.2 device only suite rhi.cross.gles is left out, with the reason: a cross case that uses OpenGL ES belongs
// there. --rhi-missing=<name> runs `cross` as on a machine without that backend.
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
// A case that a configuration cannot run is in kNotRun, with the reason, and the run prints it. A case that ends without one
// assertion fails the run: it showed nothing, so it may not count as passed (plan F10 Task 12b-G). Suite rhi.selftest has such a
// case for unit.rhi.no_assertion; nothing else selects it.
// With --foreign (plan F9 Task 2) a backend runs only suite rhi.foreign, Vulkan also rhi.foreign.vulkan.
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

// What a backend configuration does not run. `option`: the doctest option that leaves `filter` out; null: the cases are not in
// the program at all.
struct NotRun {
    std::string_view backend;
    const char* option;
    const char* filter;
    const char* reason;
};
constexpr NotRun kNotRun[] = {
    {"gles-es300", "source-file-exclude", "*test_compute.cpp", "compute shaders and storage buffers need OpenGL ES 3.2"},
    {"gles-es300", "source-file-exclude", "*test_dynamic_buffer.cpp", "its shader reads a storage buffer: OpenGL ES 3.2"},
    {"gles-es300", "test-case-exclude", "gles es320 caps*", "for OpenGL ES 3.2"},
    {"gles-es320", "test-case-exclude", "gles es300 caps*", "for OpenGL ES 3.0"},
    {"gles-es320", "test-case-exclude", "gles: a compute pipeline on ES 3.0*", "for OpenGL ES 3.0"},
#if defined(__EMSCRIPTEN__)
    {"gles-es300", "test-case-exclude", "gles: a texture that has the GL name of a destroyed one*",
     "Emscripten never gives a name out again"},
    {"gles-es300", nullptr, "gles: a window that has another size than the swapchain*",
     "the swapchain sets the size of its canvas"},
    {"gles-es300", nullptr, "gles: two windows*", "a WebGL2 context belongs to one canvas"},
    {"gles-es300", nullptr, "gles: the mips of an sRGB texture are those of D3D11", "no D3D11 in a browser"},
#endif
};

struct EmptyPasses final : doctest::IReporter {
    static inline std::vector<std::string> names;
    const char* current = "";
    explicit EmptyPasses(const doctest::ContextOptions&) {}
    void test_case_start(const doctest::TestCaseData& c) override { current = c.m_name; }
    void test_case_end(const doctest::CurrentTestCaseStats& s) override {
        if (s.numAssertsCurrentTest == 0) {
            names.emplace_back(current);
        }
    }
    void report_query(const doctest::QueryData&) override {}
    void test_run_start() override {}
    void test_run_end(const doctest::TestRunStats&) override {}
    void test_case_reenter(const doctest::TestCaseData&) override {}
    void test_case_exception(const doctest::TestCaseException&) override {}
    void subcase_start(const doctest::SubcaseSignature&) override {}
    void subcase_end() override {}
    void log_assert(const doctest::AssertData&) override {}
    void log_message(const doctest::MessageData&) override {}
    void test_case_skipped(const doctest::TestCaseData&) override {}
};
}
const BackendConfig& currentBackend() {
    return g_backend;
}
const std::string& capsJsonPath() {
    return g_capsJson;
}
} // namespace eng::rhi::test

REGISTER_LISTENER("empty-passes", 1, eng::rhi::test::EmptyPasses);

TEST_SUITE("rhi.selftest") {
TEST_CASE("a case without an assertion") {}
}

int main(int argc, char** argv) {
    eng::test::installCrashReport(); // first-chance crash stack + minidump (tests/unit/common/CrashReport.h)
    using namespace eng::rhi;
    std::vector<char*> args;
    std::string backend, missing;
    bool foreign = false;
    for (int i = 0; i < argc; ++i) {
        if (std::strncmp(argv[i], "--rhi-backend=", 14) == 0) {
            backend = argv[i] + 14;
        } else if (std::strncmp(argv[i], "--rhi-missing=", 14) == 0) {
            missing = argv[i] + 14;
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
        std::string suites = "rhi.cross,rhi.cross.gles";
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
            auto dev = s == missing ? Result<std::unique_ptr<IDevice>>(std::unexpected(Error{kExitNoBackend, "--rhi-missing"}))
                                    : createDevice(d);
            if (!dev) {
                if (dev.error().exitCode == kExitNoBackend && s == "gles-es320") {
                    // The comparisons of the other backends do not depend on it.
                    std::printf("not run: suite rhi.cross.gles, backend %s not available: %s\n", name, dev.error().message.c_str());
                    suites = "rhi.cross";
                    continue;
                }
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
        ctx.setOption("test-suite", suites.c_str());
    } else if (!backend.empty()) {
        test::BackendConfig& cfg = const_cast<test::BackendConfig&>(test::currentBackend());
        cfg.name = backend;
        if (backend == "vulkan" || backend == "vulkan-1.1") { // vulkan-1.1: as on a 1.1 device (plan F11 Task 5)
            cfg.desc.backend = Backend::Vulkan;
            cfg.desc.vulkanVersionCap = backend == "vulkan-1.1" ? 11 : 0;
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
            ctx.setOption("test-suite", cfg.desc.backend == Backend::Vulkan ? "rhi.foreign,rhi.foreign.vulkan" : "rhi.foreign");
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
            ctx.setOption("test-suite", ("rhi.device," + std::string(cfg.desc.backend == Backend::Vulkan ? "rhi.vulkan" : "rhi.d3d11")).c_str());
        }
        for (const test::NotRun& n : test::kNotRun) {
            if (n.backend == backend) {
                std::printf("not run on %s: \"%s\": %s\n", backend.c_str(), n.filter, n.reason);
                if (n.option) {
                    ctx.setOption(n.option, n.filter); // adds to the filters
                }
            }
        }
        std::fflush(stdout);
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
    const int result = ctx.run();
    for (const std::string& name : test::EmptyPasses::names) {
        std::printf("FAIL: no assertion ran in the case \"%s\"\n", name.c_str());
    }
    return result == 0 && !test::EmptyPasses::names.empty() ? 1 : result;
}
