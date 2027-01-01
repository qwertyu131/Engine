// headless: offscreen render -> PNG (spec §10, plan F0 Task 5).
//
//   headless --backend <name> --scene <path|builtin:...> --out <png>
//            [--width N=256] [--height N=256] [--cvar name=value]... [--bench <frames>]
//            [--warp] [--adapter <index>] [--shader-dir <dir>] [--asset-dir <dir>]
//            [--d3d11-feature-level 10_0|10_1|11_0|11_1] [--vulkan-version 1.1|1.2|1.3] [--gles-version 300|320]
//            [--dump-caps <json>] [--png-channels 3|4]
//            [--light <spec>]... [--time <seconds>] [--frames <n>] [--time-step <seconds>] [--animations default|all|none|<i,j,...>]
//            [--gltf-camera <index>] [--layer <spec>]... [--variant <name|index>] [--interact <script.json>]
//            [--config-dir <dir>] [--user-dir <dir>] [--ini <file>]... [--sg <0..4>|<Group>=<0..4>]...
//            [--dump-cvars <json>] [--no-validation] [--no-gpu-validation] [--autodetect]
//
// Backends:
//   cpu     F0: `--scene builtin:test-pattern` (deterministic CPU pattern, see TestPattern.h).
//   vulkan  F2: through engine/rhi, with validation (VK_LAYER_KHRONOS_validation + sync validation).
//   d3d11   F2: through engine/rhi, with the debug layer; --warp = WARP software rasterizer.
//   d3d12   F7: through engine/rhi, with the debug layer, GPU-based validation and the live-object report at device
//           teardown (a live object is a validation message, exit 4); --warp = WARP software rasterizer.
//   gles    F10: through engine/rhi, OpenGL ES 3.2 (tier 1) or 3.0 (tier 0) of the driver (ENG_RHI_GLES=ON), WebGL2 (tier 0)
//           in the browser; GL errors are validation errors. The highest version of the driver, or --gles-version.
//   webgpu  F10: through engine/rhi, native Dawn (ENG_RHI_WEBGPU=ON) or the browser; uncaptured errors are validation errors.
//   metal   F13 (macOS): through engine/rhi, with the Metal API validation layer; an assertion of it is exit 4.
// GPU scenes through the library facade (include/engine, spec K-D, plan F3 Task 4): builtin:triangle,
// builtin:textured-cube, builtin:pbr-spheres, or a .gltf / .glb file (fit camera of its default scene, rest pose).
// --adapter selects the adapter by index
// (default: the backend's default). --shader-dir is the shader library of the `shaders` build step
// (default: the build tree's, compiled in). --asset-dir is the test asset root (default: the source
// tree's tests/assets, compiled in).
//
// --d3d11-feature-level  caps the D3D11 feature level (DeviceDesc::d3d11FeatureLevelCap; 10_x = T0, plan F2
//          Task 7). Default: the highest the adapter offers.
// --vulkan-version  uses nothing newer than that Vulkan version (RendererDesc::vulkanVersionCap), as on a device that has no
//          more; 1.1 also selects render passes in place of dynamic rendering (plan F11 Task 5). Default: no limit.
// --gles-version  300 = OpenGL ES 3.0 (T0), 320 = OpenGL ES 3.2 (T1), not lower: exit 3 when the device has not got it
//          (RendererDesc::glesVersionCap, plan F10 Task 13). Default: the highest of the driver.
// --dump-caps  writes the device's DeviceCaps as JSON (rhi::capsToJson, with a "note" on where the values
//          come from) and prints `caps: <backend> tier <n> (<apiVersion>, <adapter>) -> <json>`. With
//          --dump-caps, --scene and --out are optional (both or neither): without them nothing is rendered.
// --light  (plan F3 Task 8: the Sponza bench) adds a punctual light to the glTF scene (Renderer::addLight), world
//          space: "type=directional|point|spot:pos=x,y,z:dir=x,y,z:color=r,g,b:intensity=I:range=R:inner=deg:outer=deg:
//          name=text" (items separated by ':', so the spec passes through shells and CMake lists unquoted) (every key but type optional: pos 0,0,0, dir 0,0,-1, colour 1,1,1, intensity 1, range 0 =
//          infinite, cones 0 / 45 deg). A malformed spec is a usage error.
// --time   (plan F4 Task 3) poses glTF scenes at <seconds> (Renderer::setTime; r.Animation.Loop wraps or clamps it):
//          a finite number, else a usage error "--time must be a finite number". Default 0.
// --animations  (plan F4 Task 3) the played animations: default (the Sample-Viewer set), all (every animation in index
//          order, a later one overriding the same property), none (rest pose) or a comma-separated index list. An index
//          the asset does not have is a usage error.
// --gltf-camera  (plan F4 Task 5) renders through the asset's glTF camera <index> (Renderer::sceneCamera at --time,
//          with the played animations: node transform and KHR_animation_pointer camera values; perspective with its
//          aspectRatio when set and an infinite far plane for zfar 0, or orthographic) instead of the fit camera.
//          Not an integer is a usage error; an index the asset does not have exits 2. Prints
//          `[info] camera <index>: perspective|orthographic`. With --frames and --time-step each frame gets the camera of its
//          own time (plan F9 Task 9); --bench keeps the one of --time.
// --variant  (plan F6 Task 8) selects a KHR_materials_variants variant by name or index (Renderer::setMaterialVariant)
//          before the first frame. A name or index the asset does not have exits 2
//          `--variant: no variant <x> (have: <names>)`. Prints `[info] variant <index>: <name>`.
// --layer  (plan F4 Task 7) an animation layer (Renderer::setAnimationLayers), repeatable, bottom first:
//          anim=<i|name>[,time=<s>][,weight=<w>][,root=<node i|name>]...[,exclude=<node i|name>]...[,loop=0|1]
//          (include/engine/LayerSpec.h; time defaults to 0, weight to 1, loop to 1). Exclusive with --animations
//          ("--layer and --animations are exclusive"). A malformed spec, or an animation / node the asset does
//          not have, is exit 2 naming the layer and the field ("--layer <n>: ...").
// --interact  (plan F16 Task 6) starts the behaviour graph of the scene (KHR_interactivity) and runs a script before the
//          frame is rendered:
//            { "step": 0.0166666667, "duration": 2.0, "variables": ["count"],
//              "actions": [ {"t": 0.1, "pointer": [128, 128]}, {"t": 0.5, "select": [128, 128]}, {"t": 0.6, "pointer": null},
//                           {"t": 0.7, "send": {"id": "reset", "args": {"amount": {"type": "float", "value": 1.5}}}} ],
//              "expect": [ {"variable": "count", "equals": 1}, {"event": "opened", "count": 1}, {"noEvent": "failed"},
//                          {"hovered": null} ] }
//          Every key is optional (step 1/60, duration 0). The graph ticks at 0, step, 2 * step, ... <= duration; an action
//          runs before the first tick at or after its t. pointer / select: pixels from the top left corner (the centre of
//          the first pixel is 0.5, 0.5), null = the pointer leaves. Types of an argument: bool, int, float, float2,
//          float3, float4, float2x2, float3x3, float4x4 (more than one number: an array, matrices column by column).
//          equals: a bool, a number, or an array; compared exactly. hovered: a node index or null, at the last tick.
//          Each event of the graph, log line and listed variable is one line on stdout:
//            interact: t=<s> event "<id>" {"<argument>": <value>, ...}   interact: t=<s> log <severity> "<text>"
//            interact: variable "<name>" = <value>
//          Exit 2: an unreadable or malformed script (an unknown key, a wrong type, a step that is not positive, more than
//          1000000 ticks, an action after the last tick), an asset without a valid graph, a variable or event that the
//          graph does not have, and a failed expectation ("interact: expect failed: <entry> (got <value>)"; the image is
//          still written). Exclusive with --animations, --layer, --time and --bench. Needs a GPU backend.
// Settings (plan F5 Task 2, spec §8). No ini is read unless one of these options names it (no implicit ini):
// --config-dir <dir>  the project / platform layers: <dir>/Default*.ini (ProjectIni), <dir>/Windows/Windows*.ini
//          (PlatformIni) (Settings::loadConfig).
// --user-dir <dir>    the user layer <dir>/Engine.ini (UserIni).
// --ini <file>        one more ini at UserIni (repeatable, in order, after --config-dir / --user-dir).
// --sg <0..4> | <Group>=<0..4>  sets every scalability group, or one (Group = ShadowQuality, LightingQuality,
//          PostProcessQuality, TextureQuality, EffectsQuality, AntiAliasingQuality, ResolutionQuality), at
//          CommandLine, in order; anything else is exit 2 "--sg expects 0..4 or <Group>=0..4".
//          The ini layers and --sg apply before the renderer is created (a cvar it registers later takes the
//          deferred value); an unreadable ini or one over 1 MiB is exit 2.
// --dump-cvars <json> writes every cvar as {name: {value, source, flags, pending}} after the renderer is created
//          and every option (including --cvar) is applied. With --dump-caps / --dump-cvars, --scene and --out are
//          optional (both or neither).
// --cvar   applied with CVarSource::CommandLine, in order. An unknown cvar or a rejected value is
//          a usage error (a test gate must not silently run with a typo'd setting).
// --bench  renders r.Bench.WarmupFrames untimed frames, then N timed frames, and prints
//          `frame_ms_avg=<float> frame_ms_p95=<float>` on stdout (p95 = nearest rank).
//          The PNG written is the last frame. GPU backends (plan F2 Task 8) first print
//          `bench: <backend> <scene> <W>x<H>, <N> timed frames after <M> warm-up, one offscreen target, ...`:
//          the scene and one target are created once; a timed frame = record + submit + GPU wait
//          (renderFrameInto, frames serialised, validation on as in every gate run), no readback; the last
//          frame is read back once after the timing.
//          Plan F4 Task 7: on a glTF scene with animations every frame (warm-up and timed) advances the time to
//          --time + i / 60 (i = the frame's index; with --layer every layer's time= advances the same way), and a second
//          line `anim_cpu_ms_avg=<float>` gives the average Renderer::frameStats().animationCpuMs of the timed frames
//          (pose, CPU deformation, bounds, dynamic buffer writes). A static scene keeps --time (the F3 bench).
//          Plan F5 Task 5: a GPU bench always prints a third line, the averages of Renderer::frameStats() over the
//          timed frames: `frame_stats draws=<n> shadow_tiles=<n> shadow_tiles_drawn=<n> shadow_draws=<n>
//          cpu_record_ms=<f> gpu_wait_ms=<f> transmission_ms=<f>` (counts rounded to the nearest integer; plan F6
//          Task 7 appends transmission_ms, FrameStats::transmissionMs: the CPU span up to the end of the transmission
//          pass, shadow recording and main-pass preparation included; 0 without the pass; plan F7 Task 4
//          appends gpu_frame_ms=<f>, FrameStats::gpuFrameMs: the GPU's timestamps, 0 without timestamp queries; plan F6b
//          Task 3 appends ` splats_drawn=<n> splat_cpu_ms=<f>`, FrameStats::splatsDrawn / splatCpuMs).
// Every glTF scene on a GPU backend prints one line on stdout: `instantiate_ms=<f> ibl=<f> textures=<f> geometry=<f>
//          pipelines=<f>`, the milliseconds of Renderer::instantiate and of its stages (InstantiateStats; plan F8 Task 12).
// --no-validation  (plan F5 Task 5, owner decision: a bounded diagnostic) creates the device without validation
//          layers / debug layer (RendererDesc::validation = false). Accepted only together with --bench (otherwise
//          exit 2 "--no-validation needs --bench"); prints `bench: validation off (diagnostic)`. Used only for the
//          K-E absolute-target check and the shadow diagnosis; gate numbers and every golden run keep validation on
//          (scripts/run_golden.py never passes it).
// --no-gpu-validation  (plan F9 Task 9) d3d12 only, else exit 2: the debug layer stays on, without GPU-based validation
//          (RendererDesc::gpuValidation = false). For scripts/upscaler_check.py: it would instrument the shaders of the SDK,
//          which are not ours and take minutes to compile that way.
// --autodetect  (plan F5 Task 6) runs Renderer::autoDetectScalability after the renderer is created (builtin:pbr-spheres
//          in its own 1920 x 1080 target, 10 + 30 frames), prints `autodetect: level=<n> gpu_ms=<f> reason=<text>` and
//          applies the level to every sg.* group at CVarSource::UserIni before anything is rendered (a --sg /
//          --cvar value, CommandLine, still wins). Needs a GPU backend.
//
// Exit codes: 0 = image written, 2 = usage / IO error, 3 = backend not available in this build or on
// this machine, 4 = validation error (also: validation layer missing), 5 = device lost / GPU error.
// All path arguments are UTF-8 (on Windows they are taken from the wide command line).

#include "InteractScript.h"
#include "TestPattern.h"

#include "FromChars.h"
#include "Image.h"
#include "InstallPaths.h"
#if defined(ENG_HEADLESS_METAL)
#include "MetalValidation.h"
#endif
#include "Utf8.h"

#include <engine/LayerSpec.h>
#include <engine/Renderer.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr int kExitOk = 0;
constexpr int kExitError = 2;
constexpr int kExitNoBackend = 3;
constexpr int kExitValidation = 4;

constexpr std::string_view kBuiltinTestPattern = "builtin:test-pattern";
constexpr int kMaxBenchFrames = 1'000'000;

void printUsage(std::ostream& os) {
    os << "usage:\n"
          "  headless --backend <name> --scene <path|builtin:...> --out <png>\n"
          "           [--width N=256] [--height N=256] [--cvar name=value]... [--bench <frames>]\n"
          "           [--warp] [--adapter <index>] [--shader-dir <dir>] [--asset-dir <dir>]\n"
          "           [--d3d11-feature-level 10_0|10_1|11_0|11_1] [--vulkan-version 1.1|1.2|1.3] [--gles-version 300|320]\n"
          "           [--dump-caps <json>] [--png-channels 3|4]\n"
          "           [--light type=directional|point|spot:pos=x,y,z:dir=x,y,z:color=r,g,b:intensity=I:range=R:"
          "inner=deg:outer=deg]...\n"
          "           [--time <seconds>] [--animations default|all|none|<i,j,...>] [--gltf-camera <index>]\n"
          "           [--layer anim=<i|name>[,time=<s>][,weight=<w>][,root=<node>]...[,exclude=<node>]...[,loop=0|1]]...\n"
          "           [--variant <name|index>] [--interact <script.json>]\n"
          "           [--config-dir <dir>] [--user-dir <dir>] [--ini <file>]... [--sg <0..4>|<Group>=<0..4>]...\n"
          "           [--dump-cvars <json>] [--no-validation (with --bench only)] [--autodetect]\n"
          "           [--no-gpu-validation (d3d12)]\n"
          "  headless --backend <gpu> --dump-caps <json> [--warp] [--adapter <index>] [--d3d11-feature-level ...]\n"
          "           [--gles-version 300|320]\n"
          "  headless --backend <gpu> --dump-cvars <json> [settings options]\n"
          "backends in this build: cpu";
    for (const eng::rhi::Backend b : eng::Renderer::compiledBackends()) {
        os << ", " << eng::rhi::toString(b);
    }
    os << "\nscenes: builtin:test-pattern (cpu), builtin:triangle, builtin:textured-cube, builtin:pbr-spheres, "
          "<file>.gltf / .glb (gpu)\n"
          "exit codes: 0 = ok, 2 = usage / IO error, 3 = backend not available, 4 = validation error,\n"
          "            5 = device lost / GPU error\n";
}

struct Options {
    std::string backend;
    std::string scene;
    std::string out;
    int width = 256;
    int height = 256;
    std::vector<std::string> cvars;
    int pngChannels = 4; // --png-channels: 3 = RGB (alpha dropped), as the Sample-Viewer references
    std::optional<int> benchFrames;
    bool warp = false;
    bool noValidation = false; // --no-validation (plan F5 Task 5): bench-only diagnostic
    bool noGpuValidation = false; // --no-gpu-validation (plan F9 Task 9)
    bool autodetect = false;   // --autodetect (plan F5 Task 6)
    int adapter = -1;
    std::string shaderDir;
    std::string assetDir;
    int d3d11FeatureLevel = 0; // 0 = highest; 0xa000 = 10_0 ...
    std::string featureLevelName;
    int vulkanVersion = 0; // 0 = highest; 11 = 1.1 ...
    int glesVersion = 0; // --gles-version (plan F10 Task 13): 0 = highest, 300 or 320
    std::string dumpCaps;
    std::vector<eng::LightInfo> lights; // --light
    double time = 0.0;                  // --time (plan F4 Task 3)
    std::optional<int> frames;          // --frames (plan F8 Task 4): render this many, write the last
    std::optional<double> timeStep;     // --time-step: added to the time (and to every layer's) from frame to frame
    bool timeGiven = false;             // --time on the command line (exclusive with --interact)
    std::optional<eng::headless::InteractScript> interact; // --interact (plan F16 Task 6)
    std::string animations = "default"; // --animations: default | all | none | list (animationList)
    std::vector<uint32_t> animationList;
    int gltfCamera = -1; // --gltf-camera (plan F4 Task 5); -1 = the fit camera
    std::string variant; // --variant (plan F6 Task 8); empty = the default materials
    bool animationsGiven = false;       // --animations on the command line (exclusive with --layer)
    std::vector<eng::LayerSpec> layers; // --layer (plan F4 Task 7), bottom first
    // Plan F5 Task 2: settings.
    std::string configDir;
    std::string userDir;
    std::vector<std::string> inis;
    std::vector<std::pair<int, int>> sg; // (group index, or -1 = every group; level)
    std::string dumpCvars;
};

// "--sg" value: "<0..4>" (every group) or "<Group>=<0..4>"; nullopt otherwise.
std::optional<std::pair<int, int>> parseSg(const std::string& v) {
    const size_t eq = v.find('=');
    const std::string level = eq == std::string::npos ? v : v.substr(eq + 1);
    if (level.size() != 1 || level[0] < '0' || level[0] > '4') {
        return std::nullopt;
    }
    if (eq == std::string::npos) {
        return std::pair{-1, level[0] - '0'};
    }
    const std::string group = v.substr(0, eq);
    for (int g = 0; g < eng::kScalabilityGroupCount; ++g) {
        if (group == eng::scalabilityGroupName(static_cast<eng::ScalabilityGroup>(g))) {
            return std::pair{g, level[0] - '0'};
        }
    }
    return std::nullopt;
}

// "i,j,..." -> indices (each a non-negative integer); nullopt otherwise.
std::optional<std::vector<uint32_t>> parseIndexList(const std::string& s) {
    std::vector<uint32_t> out;
    size_t pos = 0;
    while (pos <= s.size()) {
        const size_t end = std::min(s.find(',', pos), s.size());
        uint32_t v = 0;
        const char* b = s.data() + pos;
        const char* e = s.data() + end;
        const auto [p, ec] = std::from_chars(b, e, v);
        if (b == e || ec != std::errc() || p != e) {
            return std::nullopt;
        }
        out.push_back(v);
        if (end >= s.size()) {
            break;
        }
        pos = end + 1;
    }
    return out;
}

// "x,y,z" -> 3 finite floats.
std::optional<std::array<float, 3>> parseVec3(const std::string& s) {
    std::array<float, 3> v{};
    size_t pos = 0;
    for (int k = 0; k < 3; ++k) {
        const size_t end = k < 2 ? s.find(',', pos) : s.size();
        if (end == std::string::npos) {
            return std::nullopt;
        }
        const char* b = s.data() + pos;
        const char* e = s.data() + end;
        const auto [p, ec] = eng::compat::fromChars(b, e, v[k]);
        if (ec != std::errc() || p != e || !std::isfinite(v[k])) {
            return std::nullopt;
        }
        pos = end + 1;
    }
    return v;
}

std::optional<float> parseFloat(const std::string& s) {
    float f = 0.0f;
    const auto [p, ec] = eng::compat::fromChars(s.data(), s.data() + s.size(), f);
    if (ec != std::errc() || p != s.data() + s.size() || !std::isfinite(f)) {
        return std::nullopt;
    }
    return f;
}

// --light spec (see the header comment); nullopt (after printing why) when malformed.
std::optional<eng::LightInfo> parseLight(const std::string& spec) {
    eng::LightInfo l;
    l.name = "headless --light";
    bool haveType = false;
    size_t pos = 0;
    while (pos <= spec.size()) {
        const size_t end = std::min(spec.find(':', pos), spec.size());
        const std::string item = spec.substr(pos, end - pos);
        pos = end + 1;
        if (item.empty()) {
            if (end >= spec.size()) {
                break;
            }
            continue;
        }
        const size_t eq = item.find('=');
        if (eq == std::string::npos) {
            std::cerr << "headless: --light item '" << item << "' is not key=value\n";
            return std::nullopt;
        }
        const std::string k = item.substr(0, eq), v = item.substr(eq + 1);
        bool ok = true;
        if (k == "type") {
            haveType = true;
            if (v == "directional") {
                l.type = eng::LightType::Directional;
            } else if (v == "point") {
                l.type = eng::LightType::Point;
            } else if (v == "spot") {
                l.type = eng::LightType::Spot;
            } else {
                ok = false;
            }
        } else if (k == "pos" || k == "dir" || k == "color") {
            auto x = parseVec3(v);
            ok = x.has_value();
            if (ok) {
                (k == "pos" ? l.position : k == "dir" ? l.direction : l.color) = *x;
            }
        } else if (k == "intensity" || k == "range" || k == "inner" || k == "outer") {
            auto x = parseFloat(v);
            ok = x.has_value();
            if (ok) {
                constexpr float kDeg = 3.14159265358979f / 180.0f;
                if (k == "intensity") {
                    l.intensity = *x;
                } else if (k == "range") {
                    l.range = *x;
                } else if (k == "inner") {
                    l.innerConeAngle = *x * kDeg;
                } else {
                    l.outerConeAngle = *x * kDeg;
                }
            }
        } else if (k == "name") {
            l.name = v;
        } else {
            std::cerr << "headless: --light: unknown key '" << k << "'\n";
            return std::nullopt;
        }
        if (!ok) {
            std::cerr << "headless: --light: bad value '" << v << "' for " << k << "\n";
            return std::nullopt;
        }
        if (end >= spec.size()) {
            break;
        }
    }
    if (!haveType) {
        std::cerr << "headless: --light needs type=directional|point|spot\n";
        return std::nullopt;
    }
    return l;
}

// "10_0" -> 0xa000 ... "11_1" -> 0xb100; 0 for anything else.
int parseFeatureLevel(const std::string& s) {
    if (s == "10_0") {
        return 0xa000;
    }
    if (s == "10_1") {
        return 0xa100;
    }
    if (s == "11_0") {
        return 0xb000;
    }
    if (s == "11_1") {
        return 0xb100;
    }
    return 0;
}

std::optional<int> parseInt(const std::string& s, int min, int max) {
    int v = 0;
    const char* end = s.data() + s.size();
    const auto [ptr, ec] = std::from_chars(s.data(), end, v);
    if (ec != std::errc() || ptr != end || v < min || v > max) {
        return std::nullopt;
    }
    return v;
}

// Returns nullopt (after printing why) on unknown options, missing values or invalid numbers.
std::optional<Options> parseArgs(const std::vector<std::string>& args) {
    Options o;
    bool haveBackend = false;
    bool haveScene = false;
    bool haveOut = false;
    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& key = args[i];
        if (key == "--warp") { // flag, no value
            o.warp = true;
            continue;
        }
        if (key == "--no-validation") { // flag, no value (plan F5 Task 5)
            o.noValidation = true;
            continue;
        }
        if (key == "--no-gpu-validation") { // flag, no value (plan F9 Task 9)
            o.noGpuValidation = true;
            continue;
        }
        if (key == "--autodetect") { // flag, no value (plan F5 Task 6)
            o.autodetect = true;
            continue;
        }
        if (i + 1 >= args.size()) {
            std::cerr << "headless: option '" << key << "' needs a value (or is unknown)\n";
            return std::nullopt;
        }
        const std::string& val = args[++i];
        if (key == "--backend") {
            o.backend = val;
            haveBackend = true;
        } else if (key == "--scene") {
            o.scene = val;
            haveScene = true;
        } else if (key == "--out") {
            o.out = val;
            haveOut = true;
        } else if (key == "--width" || key == "--height") {
            auto v = parseInt(val, 1, eng::kMaxTestPatternSize);
            if (!v) {
                std::cerr << "headless: " << key << " must be an integer in [1, " << eng::kMaxTestPatternSize
                          << "] (got '" << val << "')\n";
                return std::nullopt;
            }
            (key == "--width" ? o.width : o.height) = *v;
        } else if (key == "--adapter") {
            auto v = parseInt(val, 0, 64);
            if (!v) {
                std::cerr << "headless: --adapter must be an integer in [0, 64] (got '" << val << "')\n";
                return std::nullopt;
            }
            o.adapter = *v;
        } else if (key == "--shader-dir") {
            o.shaderDir = val;
        } else if (key == "--asset-dir") {
            o.assetDir = val;
        } else if (key == "--d3d11-feature-level") {
            o.d3d11FeatureLevel = parseFeatureLevel(val);
            if (o.d3d11FeatureLevel == 0) {
                std::cerr << "headless: --d3d11-feature-level must be one of 10_0, 10_1, 11_0, 11_1 (got '" << val
                          << "')\n";
                return std::nullopt;
            }
            o.featureLevelName = val;
        } else if (key == "--vulkan-version") {
            if (val != "1.1" && val != "1.2" && val != "1.3") {
                std::cerr << "headless: --vulkan-version must be one of 1.1, 1.2, 1.3 (got '" << val << "')\n";
                return std::nullopt;
            }
            o.vulkanVersion = 10 + (val[2] - '0');
        } else if (key == "--gles-version") {
            if (val != "300" && val != "320") {
                std::cerr << "headless: --gles-version must be 300 or 320 (got '" << val << "')\n";
                return std::nullopt;
            }
            o.glesVersion = val == "300" ? 300 : 320;
        } else if (key == "--dump-caps") {
            o.dumpCaps = val;
        } else if (key == "--dump-cvars") {
            o.dumpCvars = val;
        } else if (key == "--config-dir") {
            o.configDir = val;
        } else if (key == "--user-dir") {
            o.userDir = val;
        } else if (key == "--ini") {
            o.inis.push_back(val);
        } else if (key == "--sg") {
            auto sg = parseSg(val);
            if (!sg) {
                std::cerr << "headless: --sg expects 0..4 or <Group>=0..4 (got '" << val << "')\n";
                return std::nullopt;
            }
            o.sg.push_back(*sg);
        } else if (key == "--cvar") {
            o.cvars.push_back(val);
        } else if (key == "--light") {
            auto l = parseLight(val);
            if (!l) {
                return std::nullopt;
            }
            o.lights.push_back(*l);
        } else if (key == "--time" || key == "--time-step") {
            double t = 0.0;
            const auto [p, ec] = eng::compat::fromChars(val.data(), val.data() + val.size(), t);
            if (val.empty() || ec != std::errc() || p != val.data() + val.size() || !std::isfinite(t)) {
                std::cerr << "headless: " << key << " must be a finite number (got '" << val << "')\n";
                return std::nullopt;
            }
            if (key == "--time") {
                o.time = t;
                o.timeGiven = true;
            } else {
                o.timeStep = t;
            }
        } else if (key == "--frames") {
            auto v = parseInt(val, 1, kMaxBenchFrames);
            if (!v) {
                std::cerr << "headless: --frames must be an integer in [1, " << kMaxBenchFrames << "] (got '" << val
                          << "')\n";
                return std::nullopt;
            }
            o.frames = *v;
        } else if (key == "--layer") {
            auto spec = eng::parseLayerSpec(val);
            if (!spec) {
                std::cerr << "headless: --layer " << o.layers.size() + 1 << ": " << spec.error() << "\n";
                return std::nullopt;
            }
            o.layers.push_back(std::move(*spec));
        } else if (key == "--animations") {
            o.animationsGiven = true;
            if (val == "default" || val == "all" || val == "none") {
                o.animations = val;
            } else if (auto list = parseIndexList(val)) {
                o.animations = "list";
                o.animationList = std::move(*list);
            } else {
                std::cerr << "headless: --animations must be default, all, none or a list of indices i,j,... (got '"
                          << val << "')\n";
                return std::nullopt;
            }
        } else if (key == "--interact") { // plan F16 Task 6
            auto script = eng::headless::loadInteractScript(eng::golden::fromUtf8(val));
            if (!script) {
                std::cerr << "headless: --interact " << val << ": " << script.error() << "\n";
                return std::nullopt;
            }
            o.interact = std::move(*script);
        } else if (key == "--variant") { // plan F6 Task 8 (resolved against the asset after it loads)
            if (val.empty()) {
                std::cerr << "headless: --variant needs a name or an index\n";
                return std::nullopt;
            }
            o.variant = val;
        } else if (key == "--gltf-camera") {
            auto v = parseInt(val, 0, 1 << 20);
            if (!v) {
                std::cerr << "headless: --gltf-camera must be an integer in [0, " << (1 << 20) << "] (got '" << val
                          << "')\n";
                return std::nullopt;
            }
            o.gltfCamera = *v;
        } else if (key == "--png-channels") {
            if (val != "3" && val != "4") {
                std::cerr << "headless: --png-channels must be 3 or 4 (got '" << val << "')\n";
                return std::nullopt;
            }
            o.pngChannels = val == "3" ? 3 : 4;
        } else if (key == "--bench") {
            auto v = parseInt(val, 1, kMaxBenchFrames);
            if (!v) {
                std::cerr << "headless: --bench must be an integer in [1, " << kMaxBenchFrames << "] (got '" << val
                          << "')\n";
                return std::nullopt;
            }
            o.benchFrames = *v;
        } else {
            std::cerr << "headless: unknown option '" << key << "'\n";
            return std::nullopt;
        }
    }
    if (!o.layers.empty() && o.animationsGiven) {
        std::cerr << "headless: --layer and --animations are exclusive\n";
        return std::nullopt;
    }
    if (o.interact) {
        for (const auto& [given, name] : {std::pair{o.animationsGiven, "--animations"}, std::pair{!o.layers.empty(), "--layer"},
                                          std::pair{o.timeGiven, "--time"}, std::pair{o.benchFrames.has_value(), "--bench"},
                                          std::pair{o.frames.has_value(), "--frames"}}) {
            if (given) {
                std::cerr << "headless: --interact and " << name << " are exclusive\n";
                return std::nullopt;
            }
        }
    }
    if (o.frames && o.benchFrames) {
        std::cerr << "headless: --frames and --bench are exclusive\n";
        return std::nullopt;
    }
    if (o.timeStep && !o.frames) {
        std::cerr << "headless: --time-step needs --frames\n";
        return std::nullopt;
    }
    const bool capsOnly = (!o.dumpCaps.empty() || !o.dumpCvars.empty()) && !haveScene && !haveOut;
    if (!haveBackend || (!capsOnly && (!haveScene || !haveOut))) {
        std::cerr << "headless: --backend, --scene and --out are required (--scene / --out are optional with "
                     "--dump-caps / --dump-cvars)\n";
        return std::nullopt;
    }
    return o;
}

bool applyCVars(eng::Settings& reg, const std::vector<std::string>& cvars) {
    for (const std::string& kv : cvars) {
        const size_t eq = kv.find('=');
        if (eq == std::string::npos || eq == 0) {
            std::cerr << "headless: --cvar expects name=value (got '" << kv << "')\n";
            return false;
        }
        const std::string_view name(kv.data(), eq);
        const std::string_view value(kv.data() + eq + 1, kv.size() - eq - 1);
        if (reg.find(name) == nullptr) {
            std::cerr << "headless: unknown cvar '" << name << "'\n";
            return false;
        }
        if (!reg.set(name, value, eng::CVarSource::CommandLine)) {
            std::cerr << "headless: cvar '" << name << "' rejected value '" << value << "'\n";
            return false;
        }
        std::cerr << "[info] cvar " << name << " = " << value << " (CommandLine)\n";
    }
    return true;
}

// `frame_ms_avg=<float> frame_ms_p95=<float>` (p95 = nearest rank) on stdout.
void printBenchLine(const std::vector<double>& ms) {
    double sum = 0.0;
    for (const double v : ms) {
        sum += v;
    }
    std::vector<double> sorted = ms;
    std::sort(sorted.begin(), sorted.end());
    const auto rank = static_cast<size_t>(std::ceil(0.95 * static_cast<double>(sorted.size())));
    const double p95 = sorted[std::max<size_t>(rank, 1) - 1];
    char line[128];
    std::snprintf(line, sizeof(line), "frame_ms_avg=%.6f frame_ms_p95=%.6f", sum / static_cast<double>(ms.size()), p95);
    std::cout << line << "\n";
}

// Where the numbers come from, written into every caps JSON (plan F2 Task 7).
std::string capsNote(const eng::rhi::DeviceCaps& c, const Options& o) {
    const std::string warp = c.software ? " (WARP software rasterizer)" : "";
    std::string n;
    if (c.backend == eng::rhi::Backend::D3D11) {
        if (o.d3d11FeatureLevel != 0) {
            n = "D3D11 device created with its feature level capped at " + o.featureLevelName + " on '" + c.adapterName +
                "'" + warp +
                ": these are the API limits (Windows SDK constants of that feature level) and the format / feature "
                "support this driver reports at that feature level, NOT measurements of real FL" +
                o.featureLevelName + " hardware.";
        } else {
            n = "D3D11 device at the adapter's highest feature level (" + c.apiVersion + ") on '" + c.adapterName + "'" +
                warp +
                ": limits are the Windows SDK constants of that feature level; format and feature support as the "
                "driver reports it.";
        }
    } else if (c.backend == eng::rhi::Backend::D3D12) {
        n = "D3D12 device (feature level " + c.apiVersion + ") on '" + c.adapterName + "'" + warp +
            ": limits are the Windows SDK constants, bindings per stage follow the resource binding tier (1000000 = the "
            "whole descriptor heap); format and feature support as the driver reports it.";
    } else if (c.backend == eng::rhi::Backend::GLES) {
        n = "OpenGL ES " + c.apiVersion + " context" +
            (o.glesVersion != 0 ? ", capped by --gles-version " + std::to_string(o.glesVersion) + "," : ",") + " on '" +
            c.adapterName +
            "': limits as glGetIntegerv gives them (at most 16 textures and samplers per stage), formats and features by the "
            "tables of the specification of that version and the extensions.";
    } else if (c.backend == eng::rhi::Backend::WebGPU) {
        n = c.apiVersion + " device on '" + c.adapterName +
            "': the limits of the device, created with the default limits; formats and features by the specification and the "
            "features of the device.";
    } else if (c.backend == eng::rhi::Backend::Metal) {
        std::string machine;
#if defined(ENG_HEADLESS_METAL)
        if (c.adapterName == "Apple Paravirtual device") {
            machine = std::string(" Apple Paravirtual device of a ") +
                      (std::getenv("GITHUB_ACTIONS") ? "GitHub runner" : "virtual machine") + "; not Apple hardware.";
        }
#endif
        n = "Metal device '" + c.adapterName + "' (" + c.apiVersion +
            "): limits and format features are the entries of Apple's Metal Feature Set Tables for the families the device "
            "reports; BC, 32-bit float filtering, sample counts and ray tracing are queried." +
            machine;
    } else {
        n = "Vulkan physical device '" + c.adapterName + "' (API " + c.apiVersion +
            "): limits, formats and features the device SUPPORTS (vkGetPhysicalDevice*); the RHI enables "
            "dynamicRendering, the texture compression features the device has (plan F3 Task 3) and "
            "VK_KHR_maintenance5 when present (point lists, plan F3 Task 4).";
        if (o.vulkanVersion != 0) {
            n += " Capped with --vulkan-version: the limits are this device's, not those of an older one.";
        }
    }
    return n + " Written by headless --dump-caps (plan F2 Task 7).";
}

int dumpCaps(const eng::rhi::DeviceCaps& c, const Options& o) {
    const fs::path path = eng::golden::fromUtf8(o.dumpCaps);
    std::error_code ec;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);
    }
    std::ofstream f(path, std::ios::binary);
    f << eng::rhi::capsToJson(c, capsNote(c, o));
    f.close();
    if (!f) {
        std::cerr << "headless: cannot write '" << o.dumpCaps << "'\n";
        return kExitError;
    }
    std::cout << "caps: " << eng::rhi::toString(c.backend) << " tier " << c.tier << " (" << c.apiVersion << ", "
              << c.adapterName << ") -> " << o.dumpCaps << "\n";
    return kExitOk;
}

// The text of a cvar value as an ini writes it: bool 0 / 1, int, float, string.
std::string cvarText(const eng::CVarValue& v) {
    if (const bool* b = std::get_if<bool>(&v)) {
        return *b ? "1" : "0";
    }
    if (const int32_t* i = std::get_if<int32_t>(&v)) {
        return std::to_string(*i);
    }
    if (const float* f = std::get_if<float>(&v)) {
        return std::format("{}", *f);
    }
    return std::get<std::string>(v);
}

std::string jsonString(std::string_view s) {
    std::string out = "\"";
    for (const char ch : s) {
        const auto u = static_cast<unsigned char>(ch);
        if (ch == '"' || ch == '\\') {
            out += '\\';
            out += ch;
        } else if (u < 0x20) {
            out += std::format("\\u{:04x}", unsigned(u));
        } else {
            out += ch;
        }
    }
    return out + "\"";
}

// Plan F5 Task 2: --dump-cvars, one cvar per line in name order:
//   "name": {"value": "...", "source": "...", "flags": [...], "pending": null | "..."}
int dumpCvars(eng::Settings& settings, const Options& o) {
    std::string text = "{\n";
    bool first = true;
    settings.forEach([&](const eng::CVar& c) {
        std::string flags;
        const std::pair<eng::CVarFlags, const char*> names[] = {
            {eng::CVarFlags::ReadOnly, "ReadOnly"},
            {eng::CVarFlags::RequiresRestart, "RequiresRestart"},
            {eng::CVarFlags::RequiresPipelineRebuild, "RequiresPipelineRebuild"},
            {eng::CVarFlags::Cheat, "Cheat"}};
        for (const auto& [f, n] : names) {
            if (eng::hasFlag(c.flags(), f)) {
                flags += (flags.empty() ? "" : ", ") + jsonString(n);
            }
        }
        text += std::format("{}  {}: {{\"value\": {}, \"source\": {}, \"flags\": [{}], \"pending\": {}}}",
                            first ? "" : ",\n", jsonString(c.name()), jsonString(cvarText(c.value())),
                            jsonString(eng::cvarSourceName(c.source())), flags,
                            c.pendingValue() ? jsonString(cvarText(*c.pendingValue())) : std::string("null"));
        first = false;
    });
    text += "\n}\n";
    const fs::path path = eng::golden::fromUtf8(o.dumpCvars);
    if (path.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(path.parent_path(), ec);
    }
    std::ofstream f(path, std::ios::binary);
    f.write(text.data(), static_cast<std::streamsize>(text.size()));
    f.close();
    if (!f) {
        std::cerr << "headless: cannot write '" << o.dumpCvars << "'\n";
        return kExitError;
    }
    std::cout << "cvars: -> " << o.dumpCvars << "\n";
    return kExitOk;
}

// Plan F5 Task 2: the ini layers, then --sg, before the renderer exists (a cvar registered later takes the deferred
// value).
int applySettingsOptions(eng::Settings& settings, const Options& o) {
    const auto report = [](const eng::Result<eng::ConfigReport>& r) {
        if (!r) {
            std::cerr << "headless: " << r.error().message << "\n";
            return false;
        }
        for (const std::string& f : r->filesLoaded) {
            std::cerr << "[info] ini: loaded " << f << "\n";
        }
        return true;
    };
    if (!o.configDir.empty() || !o.userDir.empty()) {
        eng::ConfigPaths paths;
        paths.configDir = o.configDir.empty() ? fs::path() : eng::golden::fromUtf8(o.configDir);
        paths.userDir = o.userDir.empty() ? fs::path() : eng::golden::fromUtf8(o.userDir);
        if (!report(settings.loadConfig(paths))) {
            return kExitError;
        }
    }
    for (const std::string& ini : o.inis) {
        if (!report(settings.loadIni(eng::golden::fromUtf8(ini), eng::CVarSource::UserIni))) {
            return kExitError;
        }
    }
    for (const auto& [group, level] : o.sg) {
        if (group < 0) {
            settings.setAllScalability(level, eng::CVarSource::CommandLine);
            std::cerr << "[info] sg: every group = " << level << " (CommandLine)\n";
            continue;
        }
        const auto g = static_cast<eng::ScalabilityGroup>(group);
        if (!settings.setScalability(g, level, eng::CVarSource::CommandLine)) {
            std::cerr << "headless: --sg " << eng::scalabilityGroupName(g) << "=" << level << " rejected\n";
            return kExitError;
        }
        std::cerr << "[info] sg." << eng::scalabilityGroupName(g) << " = " << level << " (CommandLine)\n";
    }
    return kExitOk;
}

int run(const std::vector<std::string>& args) {
    if (args.size() == 2 && (args[1] == "--help" || args[1] == "-h")) {
        printUsage(std::cout);
        return kExitOk;
    }
#if defined(ENG_HEADLESS_METAL) && !defined(NDEBUG)
    // Debug builds only, not in the usage text (plan F13 Task 5): the negative test of the validation exit code.
    if (args.size() == 2 && args[1] == "--metal-validation-selftest") {
        eng::app::prepareMetalValidation(true);
        return eng::app::metalValidationSelfTest();
    }
#endif
    auto opts = parseArgs(args);
    if (!opts) {
        printUsage(std::cerr);
        return kExitError;
    }

    std::optional<eng::rhi::Backend> gpu;
    for (const eng::rhi::Backend b : eng::Renderer::compiledBackends()) {
        if (opts->backend == eng::rhi::toString(b)) {
            gpu = b;
        }
    }
    if (opts->backend != "cpu" && !gpu) {
        std::cerr << "backend '" << opts->backend << "' not available in this build\n";
        return kExitNoBackend;
    }
    if (!gpu && !opts->lights.empty()) {
        std::cerr << "headless: --light needs a GPU backend and a glTF scene\n";
        return kExitError;
    }
    if (!gpu && !opts->variant.empty()) {
        std::cerr << "headless: --variant needs a GPU backend and a glTF scene\n";
        return kExitError;
    }
    if (!gpu && opts->interact) {
        std::cerr << "headless: --interact needs a GPU backend and a glTF scene\n";
        return kExitError;
    }
    if (opts->noValidation && !opts->benchFrames) {
        std::cerr << "headless: --no-validation needs --bench\n";
        return kExitError;
    }
    if (opts->noGpuValidation && gpu != eng::rhi::Backend::D3D12) {
        std::cerr << "headless: --no-gpu-validation needs --backend d3d12\n";
        return kExitError;
    }
    if (!gpu && opts->autodetect) {
        std::cerr << "headless: --autodetect needs a GPU backend\n";
        return kExitError;
    }
    if (!gpu && (opts->warp || opts->adapter >= 0 || !opts->dumpCaps.empty() || !opts->dumpCvars.empty())) {
        std::cerr << "headless: --warp / --adapter / --dump-caps / --dump-cvars need a GPU backend\n";
        return kExitError;
    }
    if (opts->d3d11FeatureLevel != 0 && gpu != eng::rhi::Backend::D3D11) {
        std::cerr << "headless: --d3d11-feature-level needs --backend d3d11\n";
        return kExitError;
    }
    if (opts->vulkanVersion != 0 && gpu != eng::rhi::Backend::Vulkan) {
        std::cerr << "headless: --vulkan-version needs --backend vulkan\n";
        return kExitError;
    }
    if (opts->glesVersion != 0 && gpu != eng::rhi::Backend::GLES) {
        std::cerr << "headless: --gles-version needs --backend gles\n";
        return kExitError;
    }
    const bool capsOnly = opts->scene.empty();

    eng::Settings settings;
    eng::CVar* warmup = settings.registry().registerInt(
        "r.Bench.WarmupFrames", 0, "Untimed frames rendered before --bench timing starts", eng::CVarFlags::None, 0,
        1000);
    // Plan F7 Task 8: explicit option, else the install, else the build tree.
#if defined(ENG_DEFAULT_SHADER_DIR)
    const char* const buildShaderDir = ENG_DEFAULT_SHADER_DIR;
#else
    const char* const buildShaderDir = nullptr;
#endif
#if defined(ENG_DEFAULT_ASSET_DIR)
    const char* const buildAssetDir = ENG_DEFAULT_ASSET_DIR;
#else
    const char* const buildAssetDir = nullptr;
#endif
    const std::optional<fs::path> installed = gpu ? eng::app::installRoot() : std::nullopt;
    const fs::path shaderDir = eng::app::dataDir(opts->shaderDir, installed, "shaders", buildShaderDir);
    const fs::path assetDir = eng::app::dataDir(opts->assetDir, installed, "assets", buildAssetDir);
    if (installed) {
        std::cerr << "[info] headless: install root " << eng::golden::toUtf8(*installed) << "\n";
        if (eng::app::useBuiltinEnvironment(settings, assetDir)) {
            std::cerr << "[info] headless: no " << eng::golden::toUtf8(assetDir / "environments")
                      << ": r.IBL.Environment = builtin (ProjectIni)\n";
        }
    }
    if (const int rc = applySettingsOptions(settings, *opts); rc != kExitOk) {
        return rc;
    }
    if (!gpu && !applyCVars(settings, opts->cvars)) {
        return kExitError;
    }
    if (!gpu && opts->scene != kBuiltinTestPattern) {
        std::cerr << "headless: scene '" << opts->scene << "' not supported in this build (only " << kBuiltinTestPattern
                  << ")\n";
        return kExitError;
    }

#if defined(ENG_HEADLESS_METAL)
    if (gpu == eng::rhi::Backend::Metal) { // before the first MTLDevice
        eng::app::prepareMetalValidation(!opts->noValidation);
    }
#endif
    // GPU: everything through the facade (spec K-D, plan F3 Task 4).
    std::unique_ptr<eng::Renderer> renderer;
    eng::SceneHandle benchScene{}; // the scene rendered (plan F4 Task 7: --bench)
    uint32_t failedExpects = 0;    // plan F16 Task 6: --interact
    if (gpu) {
        if (!capsOnly && opts->scene.rfind("builtin:", 0) == 0) {
            bool known = false;
            std::string names;
            for (const std::string_view n : eng::Renderer::builtinScenes()) {
                known = known || opts->scene == n;
                names += (names.empty() ? "" : ", ") + std::string(n);
            }
            if (!known) {
                std::cerr << "headless: scene '" << opts->scene << "' not supported on backend " << opts->backend
                          << " in this build (" << names << ", or a .gltf / .glb file)\n";
                return kExitError;
            }
        }
        eng::RendererDesc rd;
        rd.backend = *gpu;
        rd.warp = opts->warp;
        rd.validation = !opts->noValidation;
        rd.gpuValidation = !opts->noGpuValidation;
        rd.adapterIndex = opts->adapter;
        rd.d3d11FeatureLevelCap = opts->d3d11FeatureLevel;
        rd.vulkanVersionCap = opts->vulkanVersion;
        rd.glesVersionCap = opts->glesVersion;
        rd.width = static_cast<uint32_t>(opts->width);
        rd.height = static_cast<uint32_t>(opts->height);
        if (!capsOnly && shaderDir.empty()) {
            std::cerr << "headless: --shader-dir is required (no shader library in this build)\n";
            return kExitError;
        }
        rd.shaderDir = shaderDir;
        rd.assetDir = assetDir;
        // Plan F9 Task 8: a Vulkan device is made with what the upscaler needs. The cvar registers in create(); applyCVars below
        // reports a value that it rejects.
        for (const std::string& kv : opts->cvars) {
            if (kv.starts_with("r.Upscaler.Mode=")) {
                (void)settings.registry().setOrDefer("r.Upscaler.Mode", kv.substr(kv.find('=') + 1), eng::CVarSource::CommandLine);
            }
        }
        auto r = eng::Renderer::create(rd);
        if (!r) {
            // Only device creation's exit 3 is "backend not available" (cmake/TestSkip.cmake skips on that text).
            std::cerr << "headless: " << (r.error().exitCode == kExitNoBackend ? "backend not available: " : "")
                      << r.error().message << "\n";
            return r.error().exitCode;
        }
        renderer = std::move(*r);
        std::cerr << "[info] backend " << opts->backend << ": " << renderer->caps().adapterName << " (API "
                  << renderer->caps().apiVersion << ")\n";
        if (opts->autodetect) { // plan F5 Task 6: before --cvar, so a command-line cvar still wins over the rows
            auto ad = renderer->autoDetectScalability();
            if (!ad) {
                std::cerr << "headless: --autodetect: " << ad.error().message << "\n";
                return ad.error().exitCode;
            }
            char line[96];
            std::snprintf(line, sizeof(line), "autodetect: level=%d gpu_ms=%.6f reason=", ad->level, ad->gpuMsPerFrame);
            std::cout << line << ad->reason << "\n";
            settings.setAllScalability(ad->level, eng::CVarSource::UserIni);
        }
        if (!applyCVars(settings, opts->cvars)) { // after create: the renderer registers its cvars there
            return kExitError;
        }
        if (!opts->dumpCaps.empty()) {
            if (const int rc = dumpCaps(renderer->caps(), *opts); rc != kExitOk) {
                return rc;
            }
        }
        if (!opts->dumpCvars.empty()) {
            if (const int rc = dumpCvars(settings, *opts); rc != kExitOk) {
                return rc;
            }
        }
        if (capsOnly) {
            if (auto f = renderer->finish(); !f) { // the device's own teardown (plan F7 Task 5)
                std::cerr << "headless: " << f.error().message << "\n";
                return f.error().exitCode;
            }
            return kExitOk;
        }
        // Plan F9 Task 8: the same frame time for an upscaler in every run.
        if (settings.find("r.Upscaler.FrameTimeMs")->source() == eng::CVarSource::Default) {
            (void)settings.set("r.Upscaler.FrameTimeMs", "16.667", eng::CVarSource::Code);
        }
        auto asset = renderer->loadAsset(eng::golden::fromUtf8(opts->scene));
        if (!asset) {
            std::cerr << "headless: " << asset.error().message << "\n";
            return asset.error().exitCode;
        }
        auto scene = renderer->instantiate(*asset);
        if (!scene) {
            std::cerr << "headless: " << scene.error().message << "\n";
            return scene.error().exitCode;
        }
        benchScene = *scene;
        if (!renderer->assetInfo(*asset)->builtin) { // plan F8 Task 12
            const eng::InstantiateStats& t = renderer->instantiateStats();
            std::cout << std::format("instantiate_ms={:.3f} ibl={:.3f} textures={:.3f} geometry={:.3f} pipelines={:.3f}\n",
                                     t.iblMs + t.textureMs + t.geometryMs + t.pipelineMs + t.otherMs, t.iblMs, t.textureMs,
                                     t.geometryMs, t.pipelineMs);
        }
        renderer->setCamera(renderer->fitCamera(*scene, float(opts->width) / float(opts->height)));
        // Animation (plan F4 Task 3): the played set and the time (glTF scenes; a built-in scene ignores the set).
        if (opts->animations != "default" && !renderer->assetInfo(*asset)->builtin) {
            std::vector<uint32_t> set = opts->animationList;
            if (opts->animations == "all") {
                set.clear();
                for (uint32_t i = 0; i < renderer->animations(*scene).size(); ++i) {
                    set.push_back(i);
                }
            } else if (opts->animations == "none") {
                set.clear();
            }
            if (auto sa = renderer->setActiveAnimations(*scene, set); !sa) {
                std::cerr << "headless: --animations: " << sa.error().message << "\n";
                return sa.error().exitCode;
            }
        }
        renderer->setTime(opts->time);
        if (!opts->variant.empty()) { // plan F6 Task 8: a variant name, else an index
            const std::vector<std::string> names = renderer->materialVariants(*scene);
            int index = -1;
            for (size_t i = 0; i < names.size(); ++i) {
                if (names[i] == opts->variant) {
                    index = static_cast<int>(i);
                    break;
                }
            }
            if (index < 0) {
                if (auto v = parseInt(opts->variant, 0, 1 << 20); v && static_cast<size_t>(*v) < names.size()) {
                    index = *v;
                }
            }
            if (index < 0) {
                std::string have;
                for (const std::string& n : names) {
                    have += (have.empty() ? "" : ", ") + n;
                }
                std::cerr << "headless: --variant: no variant " << opts->variant << " (have: "
                          << (have.empty() ? std::string("none") : have) << ")\n";
                return kExitError;
            }
            if (auto sv = renderer->setMaterialVariant(*scene, index); !sv) {
                std::cerr << "headless: --variant: " << sv.error().message << "\n";
                return sv.error().exitCode;
            }
            std::cerr << "[info] variant " << index << ": " << names[static_cast<size_t>(index)] << "\n";
        }
        if (!opts->layers.empty()) { // plan F4 Task 7: layered mode
            std::vector<eng::AnimationLayer> layers;
            for (size_t i = 0; i < opts->layers.size(); ++i) {
                auto l = eng::resolveLayerSpec(*renderer, *scene, opts->layers[i]);
                if (!l) {
                    std::cerr << "headless: --layer " << i + 1 << ": " << l.error() << "\n";
                    return kExitError;
                }
                layers.push_back(std::move(*l));
            }
            if (auto sl = renderer->setAnimationLayers(*scene, layers); !sl) {
                std::cerr << "headless: --layer: " << sl.error().message << "\n";
                return sl.error().exitCode;
            }
            std::cerr << "[info] " << layers.size() << " animation layer(s)\n";
        }
        if (opts->gltfCamera >= 0) { // plan F4 Task 5: the glTF camera at --time
            auto cam = renderer->sceneCamera(*scene, static_cast<uint32_t>(opts->gltfCamera));
            if (!cam) {
                std::cerr << "headless: --gltf-camera: " << cam.error().message << "\n";
                return cam.error().exitCode;
            }
            renderer->setCamera(*cam);
            std::cerr << "[info] camera " << opts->gltfCamera << ": "
                      << (cam->projection == eng::Camera::Projection::Orthographic ? "orthographic" : "perspective")
                      << "\n";
        }
        // Plan F4 Task 4: how skinning / morph targets run (SceneInfo::features).
        for (const eng::FeatureStatus& f : renderer->sceneInfo(*scene).features) {
            std::cerr << "[info] feature " << f.feature << ": "
                      << (f.state == eng::FeatureState::On ? "ON" : f.state == eng::FeatureState::Fallback ? "FALLBACK" : "OFF")
                      << " (" << f.detail << ")" << std::endl;
        }
        for (const eng::LightInfo& l : opts->lights) {
            if (auto li = renderer->addLight(*scene, l); !li) {
                std::cerr << "headless: --light: " << li.error().message << "\n";
                return li.error().exitCode;
            }
        }
        if (!opts->lights.empty()) {
            std::cerr << "[info] " << opts->lights.size() << " light(s) added; the scene has "
                      << renderer->lights(*scene).size() << "\n";
        }
        if (opts->interact) { // plan F16 Task 6
            auto failed = eng::headless::runInteractScript(*renderer, *scene, *opts->interact, opts->gltfCamera, std::cout,
                                                           std::cerr);
            if (!failed) {
                std::cerr << "headless: --interact: " << failed.error().message << "\n";
                return failed.error().exitCode;
            }
            failedExpects = *failed;
        }
    }

    int gpuError = kExitOk;
    std::string gpuMessage;
    // One frame: the CPU pattern, or a GPU frame (record + submit + GPU wait, no readback).
    const auto gpuFrame = [&]() {
        if (gpuError != kExitOk) {
            return;
        }
        if (auto r = renderer->renderFrame(); !r) {
            gpuError = r.error().exitCode;
            gpuMessage = r.error().message;
        }
    };
    eng::Image8 frame;
    // Plan F4 Task 7: an animated bench advances the time by 1/60 s per frame. Plan F8 Task 4: --frames by --time-step.
    std::vector<eng::AnimationLayer> benchLayers;
    bool animatedBench = false;
    const double timeStep = opts->timeStep.value_or(0.0); // of --frames
    if (renderer && (opts->benchFrames || opts->frames)) {
        animatedBench = opts->frames ? timeStep != 0.0 : !renderer->animations(benchScene).empty();
        benchLayers = renderer->animationLayers(benchScene);
    }
    int benchIndex = 0;
    const auto advance = [&]() {
        if (!animatedBench) {
            return;
        }
        // --bench keeps the division of plan F4: a product with 1.0 / 60.0 differs from it in the last bit.
        const double dt = opts->frames ? benchIndex * timeStep : benchIndex / 60.0;
        ++benchIndex;
        renderer->setTime(opts->time + dt);
        if (!benchLayers.empty()) {
            std::vector<eng::AnimationLayer> at = benchLayers;
            for (eng::AnimationLayer& l : at) {
                l.time += dt;
            }
            (void)renderer->setAnimationLayers(benchScene, at); // validated at the first call (same values + dt)
        }
        if (opts->frames && opts->gltfCamera >= 0) { // plan F9 Task 9: a camera on a path; the index was checked above
            if (auto cam = renderer->sceneCamera(benchScene, static_cast<uint32_t>(opts->gltfCamera)); cam) {
                renderer->setCamera(*cam);
            }
        }
    };
    double animMs = 0.0;
    if (opts->benchFrames) {
        if (renderer) {
            std::cout << "bench: " << opts->backend << " " << opts->scene << " " << opts->width << "x" << opts->height
                      << ", " << *opts->benchFrames << " timed frames after " << warmup->getInt()
                      << " warm-up, one offscreen target, frame = record + submit + GPU wait (no readback), validation "
                      << (opts->noValidation ? "off" : "on") << " (" << renderer->caps().adapterName << ")\n";
            if (opts->noValidation) {
                std::cout << "bench: validation off (diagnostic)\n";
            }
        }
        for (int i = 0; i < warmup->getInt(); ++i) {
            if (renderer) {
                advance();
                gpuFrame();
            } else {
                frame = eng::makeTestPattern(opts->width, opts->height);
            }
        }
        std::vector<double> ms;
        ms.reserve(static_cast<size_t>(*opts->benchFrames));
        // Plan F5 Task 5: Renderer::frameStats() summed over the timed frames.
        double cpuRecordMs = 0.0, gpuWaitMs = 0.0, draws = 0.0, tiles = 0.0, tilesDrawn = 0.0, shadowDraws = 0.0;
        double transmissionMs = 0.0; // plan F6 Task 7
        double gpuFrameMs = 0.0;     // plan F7 Task 4
        double splatsDrawn = 0.0, splatCpuMs = 0.0; // plan F6b Task 3
        for (int i = 0; i < *opts->benchFrames; ++i) {
            if (renderer) {
                advance(); // outside the timed span (a host call, not frame work)
            }
            const auto t0 = std::chrono::steady_clock::now();
            if (renderer) {
                gpuFrame();
                const eng::FrameStats fs = renderer->frameStats();
                animMs += fs.animationCpuMs;
                cpuRecordMs += fs.cpuRecordMs;
                gpuWaitMs += fs.gpuWaitMs;
                draws += fs.drawCalls;
                tiles += fs.shadowTiles;
                tilesDrawn += fs.shadowTilesDrawn;
                shadowDraws += fs.shadowDraws;
                transmissionMs += fs.transmissionMs;
                gpuFrameMs += fs.gpuFrameMs;
                splatsDrawn += fs.splatsDrawn;
                splatCpuMs += fs.splatCpuMs;
            } else {
                frame = eng::makeTestPattern(opts->width, opts->height);
            }
            const auto t1 = std::chrono::steady_clock::now();
            ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        }
        printBenchLine(ms);
        if (animatedBench) {
            char line[64];
            std::snprintf(line, sizeof(line), "anim_cpu_ms_avg=%.6f", animMs / static_cast<double>(ms.size()));
            std::cout << line << "\n";
        }
        if (renderer) {
            const double n = static_cast<double>(ms.size());
            char line[320];
            std::snprintf(line, sizeof(line),
                          "frame_stats draws=%.0f shadow_tiles=%.0f shadow_tiles_drawn=%.0f shadow_draws=%.0f "
                          "cpu_record_ms=%.6f gpu_wait_ms=%.6f transmission_ms=%.6f gpu_frame_ms=%.6f "
                          "splats_drawn=%.0f splat_cpu_ms=%.6f",
                          draws / n, tiles / n, tilesDrawn / n, shadowDraws / n, cpuRecordMs / n, gpuWaitMs / n,
                          transmissionMs / n, gpuFrameMs / n, splatsDrawn / n, splatCpuMs / n);
            std::cout << line << "\n";
        }
    } else if (renderer) {
        for (int i = 0; i < opts->frames.value_or(1); ++i) {
            advance();
            gpuFrame();
        }
    } else {
        frame = eng::makeTestPattern(opts->width, opts->height);
    }
    if (renderer && gpuError == kExitOk) {
        if (auto img = renderer->readback(); img) {
            frame.width = static_cast<int>(img->width);
            frame.height = static_cast<int>(img->height);
            frame.channels = 4;
            frame.rgba8 = std::move(img->rgba8);
        } else {
            gpuError = img.error().exitCode;
            gpuMessage = img.error().message;
        }
    }
    if (renderer) {
        if (auto r = renderer->finish(); !r && gpuError == kExitOk) { // releases the scene, runs the deferred destruction
            gpuError = r.error().exitCode;
            gpuMessage = r.error().message;
        }
    }
    if (gpuError != kExitOk) {
        std::cerr << "headless: " << gpuMessage << "\n";
        return gpuError;
    }
    if (renderer && renderer->validationErrorCount() > 0) {
        std::cerr << "headless: " << renderer->validationErrorCount() << " validation message(s)\n";
        return kExitValidation;
    }

    const fs::path out = eng::golden::fromUtf8(opts->out);
    if (out.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(out.parent_path(), ec);
    }
    frame.channels = opts->pngChannels;
    if (!eng::golden::savePng(out, frame)) {
        std::cerr << "headless: cannot write '" << opts->out << "'\n";
        return kExitError;
    }
    std::cerr << "[info] wrote " << opts->out << " (" << opts->width << "x" << opts->height << ", "
              << opts->pngChannels << " channels, backend "
              << opts->backend << ", scene " << opts->scene << ")\n";
    return failedExpects == 0 ? kExitOk : kExitError; // --interact: reported by runInteractScript
}

int guardedRun(const std::vector<std::string>& args) {
    try {
        return run(args);
    } catch (const std::exception& e) {
        std::cerr << "headless: error: " << e.what() << "\n";
    } catch (...) {
        std::cerr << "headless: unknown error\n";
    }
    return kExitError;
}

} // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> args;
    try {
        for (int i = 0; i < argc; ++i) {
            args.push_back(eng::golden::toUtf8(fs::path(argv[i]))); // UTF-16 -> UTF-8, ANSI codepage independent
        }
    } catch (const std::exception& e) {
        std::cerr << "headless: cannot decode command line: " << e.what() << "\n";
        return kExitError;
    }
    return guardedRun(args);
}
#else
int main(int argc, char** argv) {
    return guardedRun(std::vector<std::string>(argv, argv + argc));
}
#endif
