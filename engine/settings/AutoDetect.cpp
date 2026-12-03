// Scalability auto-detect level mapping (plan F5 Task 6). See AutoDetect.h.
#include "AutoDetect.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace eng::settings {

// Measured 2026-12-03 on the reference machine (NVIDIA GeForce RTX 3070 Ti, Windows 11, Release build, validation on):
// Renderer::autoDetectScalability's mean submit -> fence time of builtin:pbr-spheres at 1920 x 1080 over 30 frames after
// 10 warm-up frames; the median of 10 runs of headless --autodetect (Vulkan 0.1406 / 0.1483 / 0.1560 / 0.1578 / 0.1563,
// D3D11 0.1620 / 0.1559 / 0.1451 / 0.1466 / 0.1535 ms; build/f5_t6/autodetect_ref_on.log, worklist f05.t06,
// docs/scalability.md). At this load the timing is dominated by submit / fence latency more than by shading, and a
// Debug build measures about 1.1 ms (level 0 on this machine): the constant is meant for Release hosts.
const double kAutoDetectReferenceMs = 0.1547;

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

} // namespace eng::settings
