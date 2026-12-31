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
#include <memory>
#include <vector>

namespace eng::upscale::test {

// Of the test program (test_main.cpp: from --backend). Validation on; D3D12 without GPU-based validation.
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
    Box,      // a plate with one box: also a glTF scene of ../renderer/test_upscale_pass.cpp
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
    bool reactiveMask = false; // Frame::reactive: 0.9 on that patch, 0 elsewhere; else a null handle
    bool jitter = true;        // false: every frame is drawn without an offset, for a spatial scaler
};

// The camera of the harness: Frame gets these, the pattern is a plane at kPlaneDistance.
inline constexpr float kZnear = 0.1f, kZfar = 100.0f, kYfov = 0.8f, kPlaneDistance = 5.0f, kFrameMs = 16.667f;
inline constexpr float kPlaneDepth = kZfar / (kZfar - kZnear) * (1.0f - kZnear / kPlaneDistance);

// Pattern::Box: the box in output pixels, before the movement, and the colours, linear. shaders/test/upscale_pattern.hlsl has
// the same values.
inline constexpr std::array<float, 4> kBox{70.3f, 90.6f, 151.8f, 140.2f}; // x0, y0, x1, y1
inline constexpr std::array<float, 3> kBoxColor{0.8f, 0.5f, 0.1f}, kPlateColor{0.05f, 0.1f, 0.3f};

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

// --- what every SDK upscaler must pass (plan F9 Tasks 5 to 7) -------------------------------------------
//
// In UpscaleContract.cpp, for the programs that define deviceDesc() (upscale_tests, renderer_metalfx_tests): it creates its
// devices from that.

// Factors and limits. The defaults are the start values of the plan; each SDK gives its own, half way between the measured
// right and wrong values.
struct ContractLimits {
    double constant = 0.02; // 1: rms against the constant
    double still = 0.8;     // 2: rms(out, truth) < still * rms(bilinear, truth)
    double jitter = 0.8;    // 3: rms(out, truth) < jitter * rms(out with the wrong sign, truth)
    double motion = 0.8;    // 4: the same for the motion
    double reset = 1.1;     // 5: rms(after a reset) <= reset * rms(fresh) < rms(without the reset)
    double sizes = 1.5;     // 6: rms(out, truth) < sizes * rms(bilinear, truth), after 16 frames
};

struct ContractOptions {
    ContractLimits limits;
    Options options;                          // the signs are set by the contract
    Quality quality = Quality::Performance;   // of the checks 1 to 5
    Size output{1280, 720};                   // of the checks 1 to 5, 8 and 9
    std::array<float, 2> pixelsPerFrame{3.25f, -1.5f}; // of check 4
    std::vector<int> checks{1, 2, 3, 4, 5, 6, 7, 8, 9};
    uint32_t resetFrames = 2; // of check 5: frames of pattern B
    uint32_t repeatSizes = 1; // how often check 6 goes through its sizes, with one upscaler
};

// Fails the running test case unless p.probe() says that the upscaler is available, and then for each of `checks`:
//   1 constant  grey 0.18, 32 frames: the output is that grey, and finite
//   2 still     32 + jitterPhases() frames: clearly better than one input scaled up
//   3 jitter    the same with the sign of the jitter flipped is clearly worse
//   4 motion    64 frames of a moving pattern; with the sign of the motion flipped it is clearly worse
//   5 reset     pattern A, then B with Frame::reset: as good as a fresh upscaler; without the reset it is not
//   6 sizes     Quality -> Performance -> 960 x 540 -> 64 x 64 -> back, with one upscaler
//   7 after     a quad drawn after record() has its colour (run() checks it at the end of every run of every check)
//   8 teardown  the feature is remade, then the upscaler and the device are destroyed, each with frames in flight
//   9 twice     two devices one after the other, then two at the same time
// Validation errors must be 0 on every device; live objects at the teardown of a D3D12 device fail the process (test_main.cpp).
// The measured values are printed.
void upscalerContract(const Provider& p, const ContractOptions& o = {});

// A device of deviceDesc() with what `p` needs of Vulkan.
std::unique_ptr<rhi::IDevice> makeDevice(const Provider& p);

} // namespace eng::upscale::test
