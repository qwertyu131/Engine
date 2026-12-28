#pragma once
// Test harness of the upscalers (plan F9 Task 3): renders an analytic pattern with exactly the conventions of the renderer,
// runs an IUpscaler over some frames, and compares its output with the truth, the same pattern at output size with 64 samples
// per pixel.
//
// Conventions: a point that belongs at pixel p is drawn at p + jitter (renderer/Jitter.h), motion is uv(current) -
// uv(previous) without the jitter, depth is D32_FLOAT with 0 near and 1 far. The whole pattern moves by `pixelsPerFrame`
// output pixels each frame, x right, y down.
#include "rhi/Rhi.h"
#include "upscale/Resolve.h"
#include "upscale/Upscaler.h"

#include <array>
#include <cstdint>
#include <vector>

namespace eng::upscale::test {

// Set by test_main.cpp from --backend. Validation on; D3D12 without GPU-based validation.
const rhi::DeviceDesc& deviceDesc();

// Linear RGBA, rows top-down.
struct ImageF {
    uint32_t width = 0, height = 0;
    std::vector<std::array<float, 4>> pixels;
    const std::array<float, 4>& at(uint32_t x, uint32_t y) const { return pixels[size_t(y) * width + x]; }
};

enum class Pattern : uint8_t {
    Constant, // grey 0.18
    A,        // tiles of checker, thin lines, a gradient and a bright spot (40)
    B,        // the same in other places and colours: a different scene
};

struct Run {
    Quality quality = Quality::Quality;
    Size output{1280, 720};
    // Output pixels. A step of a whole or half render pixel keeps time with the jitter: some pixels never get a sample.
    std::array<float, 2> pixelsPerFrame{};
    uint32_t frames = 1;
    TestSigns signs; // for the maker of the upscaler (Options::signs); run() itself changes no sign
    bool reset = false; // Frame::reset of the first frame: the upscaler has a history of another run
    Pattern pattern = Pattern::A;
    bool flicker = false;      // a patch in every tile of A and B changes its brightness from frame to frame
    bool reactiveMask = false; // Frame::reactive: 1 on that patch, 0 elsewhere; else a null handle
};

// The camera of the harness: Frame gets these, the pattern is a plane at kPlaneDistance.
inline constexpr float kZnear = 0.1f, kZfar = 100.0f, kYfov = 0.8f, kPlaneDistance = 5.0f, kFrameMs = 16.667f;
inline constexpr float kPlaneDepth = kZfar / (kZfar - kZnear) * (1.0f - kZnear / kPlaneDistance);

// The last output, linear. Asks the upscaler for its render size and configures it, then for each frame: draws the inputs,
// leaves them in ComputeRead and the output (RGBA16_FLOAT, Storage) in ComputeWrite, calls record(), and draws a quad after
// it. An error of the upscaler, a validation error or a wrong colour of that quad (state left behind by foreign code) is the
// error of run(). The frame index starts at 0 in every run.
Result<ImageF> run(rhi::IDevice& device, IUpscaler& upscaler, const Run& r);

// On the CPU, from the same pattern. The last frame of `r`.
ImageF truth(const Run& r);
ImageF bilinear(const Run& r); // an unjittered input of renderSize(), scaled up
// One sample per pixel, as the input of `frame` is drawn.
ImageF sampled(const Run& r, uint32_t frame, Size size, std::array<float, 2> jitterPixels);

// Root mean square of the RGB difference after x / (1 + x), without a border of 16 pixels. Infinite for different sizes, for
// an image without anything inside the border, and for a pixel that is not finite.
double rms(const ImageF& a, const ImageF& b);

} // namespace eng::upscale::test
