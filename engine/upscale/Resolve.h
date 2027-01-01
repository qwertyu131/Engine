#pragma once
// r.Upscaler.Mode and r.Upscaler.Quality (plan F9 Task 3): pure functions. One ratio per quality name for every upscaler, and
// every reason why an upscaler is off as text: the capability table shows them, so no other file contains one.
#include "Upscaler.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace eng::upscale {

enum class Mode : uint8_t { None, Fsr1, Fsr, Dlss, Xess, MetalFx, Auto };

std::optional<Mode> parseMode(std::string_view text); // the values of the cvars, without case
std::optional<Quality> parseQuality(std::string_view text);
std::string_view kindName(Kind kind); // as r.Upscaler.Mode writes it
std::string_view qualityName(Quality quality);

float ratio(Quality q);                             // output / render per axis: 3.0, 2.0, 1.7, 1.5, 1.3, 1.0
Size renderSize(Quality q, Size output);            // rounded up, at least 1
uint32_t jitterPhases(Quality q);                   // ceil(8 * ratio^2): 72, 32, 24, 18, 14, 8
// log2(render / output), DLSS, FSR and temporal MetalFX minus 1, never above 0; None: 0. `spatial`: IUpscaler::spatial().
float mipBias(Kind kind, Size render, Size output, bool spatial = false);

struct Choice {
    Kind kind = Kind::None;
    std::string reason; // why the requested mode is not used; empty when it is
};
// An explicit mode that is off, or does not offer the quality, gives None with the reason. Auto takes the first that works
// of: DLSS, XeSS on XMX units, FSR with machine learning, FSR, XeSS, FSR1; when none does, the reason is that of FSR1.
Choice choose(Mode mode, Quality quality, const StatusSet& set);

namespace reason {
// What the device alone rules out: the table of the plan first, then a software rasterizer. Empty: go on with the DLL, the
// extensions, the GPU, the driver and the start of the SDK, in this order, with the texts below.
std::string unsupportedDevice(Kind kind, const rhi::DeviceCaps& caps);
std::string unsupportedQuality(Kind kind, Quality quality); // empty: offered
std::string builtWithout(Kind kind);                        // Fsr, Dlss, Xess
std::string dllMissing(std::string_view dll);
std::string vulkanNeedsMissing(Kind kind);
std::string dlssGpu();
std::string dlssDriver(uint32_t major, uint32_t minor); // 0, 0: NGX did not say which
std::string metalFxPlatform();
std::string metalFxSimulator();
std::string metalFxNoSpatial(std::string_view device);
std::string metalFxNoTemporal(std::string_view device); // for Status::fallback
std::string failedToStart(Kind kind, std::string_view sdkResult);
std::string notChecked();                                            // see Provider::quickReason
// It was started; the frame or the size failed. A text that says the name of the upscaler itself gets it only once.
std::string failedToRender(Kind kind, std::string_view sdkResult);
} // namespace reason

} // namespace eng::upscale
