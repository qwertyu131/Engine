// Scalability auto-detect level mapping (plan F5 Task 6). See AutoDetect.h.
#include "AutoDetect.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

namespace eng::settings {

// Measured 2026-12-03 on the reference machine (NVIDIA GeForce RTX 3070 Ti, Windows 11, Release build, validation on),
// after the F5 Task 6 review fixes (the D3D11 wait is an ID3D11Fence event, the statistic is the median):
// Renderer::autoDetectScalability's median submit -> fence time of builtin:pbr-spheres at 1920 x 1080 over 30 frames
// after 10 warm-up frames; the median of 20 runs of headless --autodetect, 10 per backend, interleaved (Vulkan 0.1527 ..
// 0.1936, median 0.1684; D3D11 0.1895 .. 0.2024, median 0.1962 ms; build/f5_fix2/autodetect_ref.log, worklist f05.t06,
// docs/scalability.md). At this load the timing is dominated by submit / fence latency more than by shading, and a
// Debug build measures about 1.1 ms (level 0 on this machine): the constant is meant for Release hosts.
const double kAutoDetectReferenceMs = 0.1897;

namespace {
// The PI thresholds are compared with a 1e-9 slack, so a timing computed as reference x 100 / PI for PI = 80 / 50 / 25
// lands on its level despite rounding.
constexpr double kSlack = 1e-9;
} // namespace

AutoDetectResult suggestLevel(const AutoDetectInput& in) {
    AutoDetectResult r;
    r.gpuMsPerFrame = in.gpuMsPerFrame;
    if (!std::isfinite(in.gpuMsPerFrame) || in.gpuMsPerFrame <= 0.0) {
        r.level = 1;
        r.reason = std::format("benchmark invalid ({} ms) -> 1", in.gpuMsPerFrame);
    } else {
        const double pi = kAutoDetectReferenceMs / in.gpuMsPerFrame * 100.0;
        r.level = pi >= 80.0 - kSlack ? 3 : pi >= 50.0 - kSlack ? 2 : pi >= 25.0 - kSlack ? 1 : 0;
        r.reason = std::format("PI {:.1f} ({:.4f} ms vs reference {:.4f} ms) -> {}", pi, in.gpuMsPerFrame,
                               kAutoDetectReferenceMs, r.level);
    }
    if (in.tier <= 0 && r.level > 1) {
        r.level = 1;
        r.reason += "; tier 0 clamp -> 1";
    }
    if (in.software) {
        r.level = 0;
        r.reason += "; software rasterizer (WARP) -> 0";
    }
    return r;
}

double benchmarkMs(std::vector<double> frameMs) {
    if (frameMs.empty()) {
        return 0.0;
    }
    std::sort(frameMs.begin(), frameMs.end());
    const size_t n = frameMs.size();
    return n % 2 ? frameMs[n / 2] : (frameMs[n / 2 - 1] + frameMs[n / 2]) * 0.5;
}

} // namespace eng::settings
