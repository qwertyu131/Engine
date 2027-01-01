#pragma once
// main() of the renderer test binaries (plan F7 Task 5): the backend configurations of --backend=<name>, the probe that
// decides skip / failure, and the exit code.
// Plan F8 Task 1: every device gets the F8 pins (tests/golden/f08/pins.json, both lists) at CommandLine before the first
// test, so the probes and timings written before F8 see the renders they were made for. A test sets a pinned cvar at
// CommandLine or higher.
//   exit 0 pass, 1 a test failed, 2 usage, 4 every test passed but a D3D12 device left live objects behind, 77 the backend
//   is absent on this machine (ctest Skipped).
#include <engine/Renderer.h>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../common/CrashReport.h"
#include "../common/TeardownCheck.h"

namespace eng::test {

struct BackendConfig {
    std::string_view name;
    rhi::Backend backend;
    bool warp = false;
    int d3d11FeatureLevelCap = 0;
    int glesVersionCap = 0;
};
inline constexpr BackendConfig kBackendConfigs[] = {
    {"vulkan", rhi::Backend::Vulkan},
    {"d3d11", rhi::Backend::D3D11},
    {"d3d11-warp", rhi::Backend::D3D11, true},
    {"d3d11-fl10_0", rhi::Backend::D3D11, false, 0xa000}, // T0
    {"d3d12", rhi::Backend::D3D12},
    {"webgpu", rhi::Backend::WebGPU}, // plan F10 Task 13
    {"gles-es320", rhi::Backend::GLES, false, 0, 320}, // T1
    {"gles-es300", rhi::Backend::GLES, false, 0, 300}, // T0
    {"metal", rhi::Backend::Metal},
};

// Environment switches for D3D12 on a machine without a GPU (the GitHub runners); unset, nothing changes.
//   ENG_TEST_WARP=1       --backend=d3d12 uses the software rasterizer WARP, also on a machine with a GPU
//   ENG_TEST_D3D12_GBV=0  the debug layer without GPU-based validation: the pixel shader compiler of WARP crashes or
//                         removes the device when that validation patches the lit shaders
inline bool envIs(const char* name, char value) {
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996) // getenv: read before any thread starts
#endif
    const char* v = std::getenv(name);
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    return v && v[0] == value && v[1] == '\0';
}
inline void applyEnvironment(RendererDesc& desc) {
    if (desc.backend == rhi::Backend::D3D12) {
        desc.warp = desc.warp || envIs("ENG_TEST_WARP", '1');
        desc.gpuValidation = desc.gpuValidation && !envIs("ENG_TEST_D3D12_GBV", '0');
    }
}

// False (with a line on stdout) when the file or a cvar is missing. The renderer cvars exist: call it after a create().
inline bool applyPins(Settings& settings) {
    const std::string_view assets = ENG_TEST_ASSET_DIR;
    const auto file = std::filesystem::path(std::u8string(assets.begin(), assets.end())).parent_path() / "golden/f08/pins.json";
    std::ifstream in(file);
    const nlohmann::json pins = nlohmann::json::parse(in, nullptr, false);
    if (!pins.is_object() || !pins.contains("legacy") || !pins.contains("added")) {
        std::printf("FAIL: cannot read tests/golden/f08/pins.json\n");
        return false;
    }
    for (const char* list : {"legacy", "added"}) {
        for (const std::string pin : pins[list]) {
            const size_t eq = pin.find('=');
            if (eq == std::string::npos || !settings.set(pin.substr(0, eq), pin.substr(eq + 1), CVarSource::CommandLine)) {
                std::printf("FAIL: pin %s of tests/golden/f08/pins.json rejected\n", pin.c_str());
                return false;
            }
        }
    }
    return true;
}

// Creates a renderer of `desc` once and applies the pins: 0, 77 (absent backend) or 1. The device must be of the backend that was asked for.
inline int probeBackend(const RendererDesc& desc, std::string_view name) {
    const std::string n(name);
    prepareDevice();
    auto r = Renderer::create(desc);
    if (!r) {
        if (r.error().exitCode == rhi::kExitNoBackend) {
            std::printf("SKIP: backend %s not available: %s\n", n.c_str(), r.error().message.c_str());
            return 77;
        }
        std::printf("FAIL: backend %s: exit %d: %s\n", n.c_str(), r.error().exitCode, r.error().message.c_str());
        return 1;
    }
    const rhi::DeviceCaps& c = (*r)->caps();
    std::printf("renderer backend: %s (%s, %s, tier %d)%s\n", n.c_str(), c.adapterName.c_str(), c.apiVersion.c_str(), c.tier,
                desc.backend == rhi::Backend::D3D12 && !desc.gpuValidation ? ", no GPU-based validation" : "");
    std::fflush(stdout);
    if (c.backend != desc.backend || !name.starts_with(rhi::toString(c.backend))) {
        std::printf("FAIL: backend %s: the device is %s\n", n.c_str(), rhi::toString(c.backend));
        return 1;
    }
    return applyPins((*r)->settings()) ? 0 : 1;
}

inline int teardownExit(int rc) {
    if (const LiveObjects live = liveObjects(); live.count > 0) {
        std::printf("FAIL: %u live object(s) at D3D12 device teardown; first: %s\n", live.count, live.first.c_str());
        return rc != 0 ? rc : rhi::kExitValidation;
    }
    return rc;
}

// `allowed`: the --backend names of this binary. Fills the backend fields, shaderDir and assetDir of `desc`.
inline int rendererTestMain(int argc, char** argv, const char* exe, std::initializer_list<std::string_view> allowed,
                            RendererDesc& desc, std::string* backendName = nullptr) {
    installCrashReport(); // first-chance crash stack + minidump (CrashReport.h)
    std::vector<char*> args;
    std::string backend;
    for (int i = 0; i < argc; ++i) {
        if (std::strncmp(argv[i], "--backend=", 10) == 0) {
            backend = argv[i] + 10;
        } else {
            args.push_back(argv[i]);
        }
    }
    const BackendConfig* config = nullptr;
    std::string names;
    for (const std::string_view a : allowed) {
        names += (names.empty() ? "" : "|") + std::string(a);
        for (const BackendConfig& c : kBackendConfigs) {
            if (a == backend && c.name == a) {
                config = &c;
            }
        }
    }
    if (!config) {
        std::printf("usage: %s --backend=%s [doctest options]\n", exe, names.c_str());
        return 2;
    }
    const auto path = [](std::string_view s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); };
    desc.backend = config->backend;
    desc.warp = config->warp;
    desc.d3d11FeatureLevelCap = config->d3d11FeatureLevelCap;
    desc.glesVersionCap = config->glesVersionCap;
    desc.shaderDir = path(ENG_TEST_SHADER_LIB_DIR);
    desc.assetDir = path(ENG_TEST_ASSET_DIR);
    applyEnvironment(desc);
    if (backendName) {
        *backendName = backend;
    }
    if (const int rc = probeBackend(desc, backend); rc != 0) {
        return rc;
    }
    doctest::Context ctx(static_cast<int>(args.size()), args.data());
    return teardownExit(ctx.run());
}

} // namespace eng::test
