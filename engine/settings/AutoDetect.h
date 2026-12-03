#pragma once
// Scalability auto-detect (plan F5 Task 6, spec §8 "Otomatik preset"): maps a GPU benchmark timing and the device's tier
// to one suggested level for every sg.* group (the facade value types are in include/engine/Settings.h). The host
// applies it (Settings::setAllScalability(level, CVarSource::UserIni)); Renderer::autoDetectScalability runs the
// benchmark (builtin:pbr-spheres, 1920 x 1080, 10 warm-up + 30 timed frames).
#include <engine/Settings.h>

#include <vector>

namespace eng::settings {

// The benchmark's median GPU milliseconds per frame on the reference machine (RTX 3070 Ti, Release, validation on);
// the value, its date and how it was measured are in AutoDetect.cpp.
extern const double kAutoDetectReferenceMs;

// Performance index PI = kAutoDetectReferenceMs / gpuMsPerFrame x 100 (100 = the reference machine).
//   PI >= 80 -> 3 (Epic), >= 50 -> 2 (High), >= 25 -> 1 (Medium), else 0 (Low). 4 (Cinematic) is never suggested.
//   A non-finite or <= 0 timing -> 1, reason "benchmark invalid".
//   Then the clamps (applied last, so they also cap an invalid timing): tier 0 -> at most 1; software (WARP) -> 0.
// Deterministic, never throws; `reason` names the rule that decided (and every clamp applied).
AutoDetectResult suggestLevel(const AutoDetectInput& in);

// The benchmark statistic: the median of the timed frames' GPU milliseconds (the mean of the middle two for an even
// count; 0 for no frames, which suggestLevel reads as "benchmark invalid"). A median, not a mean: the frames take about
// 0.15 ms here, so one 3 ms hiccup moved the mean by 0.1 ms and dropped a level (F5 Task 6 review).
double benchmarkMs(std::vector<double> frameMs);

} // namespace eng::settings
