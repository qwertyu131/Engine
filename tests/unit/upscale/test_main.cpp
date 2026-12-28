// main() of upscale_tests (plan F9 Task 3).
//   upscale_tests [--backend=vulkan|d3d11|d3d12] [--no-validation] [doctest options]
// Without --backend only the suites that need no GPU run (upscale.resolve). With it, the suite is upscale.harness, or the one
// given with --test-suite (Tasks 5 to 7: upscale.fsr, upscale.dlss, upscale.xess).
// The debug layer or the validation layer is on, except with --no-validation (only unit.upscale.fsr.vulkan: fsr.cmake). GPU-based validation is off on D3D12: it would instrument the shaders of the
// SDKs, and the setting holds for the whole process.
//   exit 0 pass, 1 a test failed, 2 usage, 4 every test passed but a D3D12 device left live objects behind, 77 the backend is
//   absent on this machine (ctest Skipped).
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "../common/CrashReport.h"
#include "../common/TeardownCheck.h"
#include "UpscaleHarness.h"

namespace {
eng::rhi::DeviceDesc g_desc;
}
const eng::rhi::DeviceDesc& eng::upscale::test::deviceDesc() {
    return g_desc;
}

int main(int argc, char** argv) {
    using namespace eng;
    eng::test::installCrashReport();
    std::vector<char*> args;
    std::string backend;
    bool suite = false;
    for (int i = 0; i < argc; ++i) {
        const std::string_view a = argv[i];
        if (a.starts_with("--backend=")) {
            backend = a.substr(10);
            continue;
        }
        if (a == "--no-validation") {
            g_desc.validation = false;
            continue;
        }
        suite = suite || a.starts_with("--test-suite=") || a.starts_with("-ts=");
        args.push_back(argv[i]);
    }
    if (!backend.empty()) {
        constexpr rhi::Backend kBackends[] = {rhi::Backend::Vulkan, rhi::Backend::D3D11, rhi::Backend::D3D12};
        const auto it = std::ranges::find(kBackends, backend, [](rhi::Backend b) { return std::string(rhi::toString(b)); });
        if (it == std::end(kBackends)) {
            std::printf("usage: upscale_tests [--backend=vulkan|d3d11|d3d12] [--no-validation] [doctest options]\n");
            return 2;
        }
        g_desc.backend = *it;
        g_desc.gpuValidation = false;
        const auto device = rhi::createDevice(g_desc);
        if (!device) {
            const bool absent = device.error().exitCode == rhi::kExitNoBackend;
            std::printf("%s: backend %s: exit %d: %s\n", absent ? "SKIP" : "FAIL", backend.c_str(), device.error().exitCode,
                        device.error().message.c_str());
            return absent ? 77 : 1;
        }
        std::printf("RHI backend: %s (%s, %s)\n", backend.c_str(), (*device)->caps().adapterName.c_str(),
                    (*device)->caps().apiVersion.c_str());
        std::fflush(stdout);
    }
    doctest::Context ctx(static_cast<int>(args.size()), args.data());
    if (!suite) {
        ctx.setOption("test-suite", backend.empty() ? "upscale.resolve" : "upscale.harness");
    }
    const int rc = ctx.run();
    if (const eng::test::LiveObjects live = eng::test::liveObjects(); live.count > 0) {
        std::printf("FAIL: %u live object(s) at D3D12 device teardown; first: %s\n", live.count, live.first.c_str());
        return rc != 0 ? rc : rhi::kExitValidation;
    }
    return rc;
}
