// viewer: windowed renderer with an RHI-drawn ImGui (plan F2 Task 6; spec K-G).
//
//   viewer [--backend vulkan|d3d11|d3d12|metal] [--warp] [--adapter <index>] [--scene builtin:...|<file.gltf|.glb>] [--cvar n=v]...
//          [--frames N] [--screenshot <png>] [--size WxH] [--shader-dir <dir>] [--gpu-validation]
//          [--script <action>[;<action>]...]...
//          [--asset-dir <dir>] [--time <s>] [--play] [--layer <spec>]... [--config-dir <dir>] [--user-dir <dir>]
//          [--ini <file>]... [--sg <0..4>|<Group>=<0..4>]... [--no-autodetect] [--no-interact] [--marked-input]
//          [--audio] [<file.gltf|.glb>]
//   viewer --compare <backendA>,<backendB> [--compare-out <png>] [the options above but --backend, --screenshot, --script]
//
//   <file>           (plan F3 Task 8) the asset to show, as --scene. A .gltf / .glb dropped onto the window replaces the
//                    scene (the previous one is released); the viewer logs "viewer: dropped <path>".
//                    Files load in the background (plan F7 Task 7): the old scene (none at the start) goes on rendering
//                    under a "Loading <name>" line, logged "viewer: loading <path>" and "viewer: loaded <path> after <n>
//                    frames". A new drop cancels the running one ("viewer: cancelled loading <path>").
//   Camera (glTF scenes): orbit around the fit camera's target. Left mouse drag = rotate, right mouse drag = pan,
//                    wheel = zoom, F = fit (Sample-Viewer resetView). Input over a panel goes to the panel.
//   Panels: Device, Frame time, CVars (left), Asset (extensions used: loaded / ignored with the reason; plan F4 Task 7:
//                    SceneInfo::features), Lights (per-light toggles, sg.ShadowQuality / sg.LightingQuality,
//                    r.ReferenceMode[.Punctual]) and (plan F4 Task 7, glTF scenes with animations) Animation: the
//                    active-set checkboxes, Play / Pause, a time slider (scrubbing pauses), Loop (r.Animation.Loop),
//                    the current time and the Layers section (right).
//   Space            play / pause the animation clock (plan F4 Task 7).
//   Debug UI (plan F5 Task 7): the CVar panel keeps r.Viewer.ShowUI on top and has the tabs CVars (default), Console
//                    (Enter runs Settings::execute, Up / Down = the last 32 lines, F1 focuses it; logged as
//                    "viewer: console: <line>" and "viewer: console> <answer>"), Scalability (seven 0..4 group sliders and
//                    All at CVarSource::Console, logged "viewer: sg <Group>=<n>"; Auto detect; Save =
//                    Settings::saveUserConfig, logged "viewer: saved <path>"; the pending restart values), Capabilities
//                    (Renderer::capabilityTable of the scene: feature | state | detail | cvar, "used by scene only", a
//                    filter; logged "viewer: capabilities <n> rows" and one "viewer: capability ..." line per row when the
//                    count changes) and Frame (frame-time graph, min / avg / p95 / max, the last FrameStats).
//                    Plan F6b Task 5: a scene with KHR_gaussian_splatting logs "viewer: splats <n> primitives, <m>
//                    splats" when it is loaded, and the CVar panel then has the tab Splats.
//                    Plan F8 Task 13: the Frame tab begins with the post effects (r.TAA.Enable, r.Bloom.Quality,
//                    r.ScreenPercentage, r.AO.Mode), then the render size and the frame graph's passes, barriers and transient
//                    textures, logged "viewer: frame tab render <w>x<h> of <w>x<h>, graph <p> passes, <b> barriers, <t>
//                    transient textures, <c> culled" when the tab opens and when the size or the passes change.
//                    Plan F9 Task 10: its section "upscaler" (closed at first) changes r.Upscaler.Mode and r.Upscaler.Quality and
//                    lists the five upscalers: used, available, off with the reason, or not checked. DLSS is not asked by
//                    opening it: NVIDIA's driver contacts NVIDIA only after a click on "Check DLSS" or with the mode DLSS or
//                    Auto. Logged as Panels.h says; "viewer: upscaler=<kind> render=<w>x<h>" is the line for tests.
//   Behaviour graph (plan F16 Task 7, docs/interactivity.md): the KHR_interactivity graph of a scene starts with the scene.
//                    The pointer over the image hovers; a left click (at most 4 pixels of movement) selects; more movement
//                    is the orbit drag. The Interact tab of the CVar panel (only for a scene with a valid graph) starts,
//                    stops and restarts the graph, shows the hovered node, the variables and the last 100 events and log
//                    lines, and sends an event without arguments. While the graph runs it owns the animations: the
//                    Animation panel's active set and layers are disabled. The graph's time is the animation clock; it
//                    stands still while the viewer is paused, and does not go back when the slider does. A backend
//                    switch starts a running graph again from its beginning. Logged as
//                    "viewer: interact start | stop | restart | hover <node|none> | select (<x>, <y>) | send <id> |
//                    event <id> <name>=<value>... | log <severity> <text> | tab shown | error: <text>".
//   Sound (plan F17 Task 17, docs/audio.md; only a build with ENG_AUDIO=ON): the Audio tab of the CVar panel: output device,
//                    volume, mute, levels, a sound file on a node of the scene, and the microphone, which opens only by a click
//                    on "Record"; a red mark is in the window while it is open. An interactive run has the tab; the library starts
//                    when it is opened for the first time. Recordings: Saved/Recordings/<yyyymmdd-hhmmss>.wav. Logged as
//                    "viewer: audio tab shown | play <file> on node <n> <name> | sound ended | recorded <path> (<s> s, <n> frames
//                    lost) | error: <text>" and "viewer: microphone OPEN | CLOSED".
//
// Settings (plan F5 Task 7, spec 8): the ini layers load before the renderer exists (Settings::loadConfig), then --ini
// (UserIni) and --sg (CommandLine), as headless.
//   --config-dir <dir>  project / platform layers (default: <install>/Config, else the source tree's Config/)
//   --user-dir <dir>    user layer <dir>/Engine.ini and the "Save" target (default: <cwd>/Saved/Config)
//   An explicit --config-dir / --user-dir is always loaded. The defaults are loaded only by an interactive run (no
//   --frames and no --screenshot), so test runs never read an implicit ini (plan F5 Global Constraints); "Save" always
//   writes the user dir.
//   --backend           when absent: r.RHI.PreferredBackend (RequiresRestart; e.g. from the user ini) when set, else usage
//                       error.
//   First-run auto-detect: an interactive run without <userDir>/Engine.ini and without --no-autodetect runs
//   Renderer::autoDetectScalability, applies the level to every group at UserIni, sets r.Scalability.AutoDetected=1 and
//   saves the user ini ("viewer: autodetect level=<n> gpu_ms=<f> reason=<text>", "viewer: saved <path>").
//   Every cvar change is logged "[info] cvar <name> = <value> (<source>)" (ini values included).
//
//   --frames N       renders N frames and exits 0 (fixed 1/60 s animation step, so runs are repeatable);
//                    without it the viewer runs until the window is closed (real-time animation).
//                    With --frames or --screenshot the first frame waits for the scene, and the last frame for a dropped
//                    file that still loads, so the images are repeatable.
//   --time <s>       (plan F4 Task 7) the clock's start time; the clock then starts paused unless --play is given.
//                    Without --time the clock starts at 0 and plays (the F2 spinning cube).
//   --play           start playing (with --frames: +1/60 s before each frame, so --play --frames 60 from 0 shows 1.0).
//   --layer <spec>   (plan F4 Task 7) an animation layer, repeatable, bottom first, the headless syntax
//                    (include/engine/LayerSpec.h); each layer plays at its time= + the clock. A dropped file clears the
//                    layers.
//   --no-interact    (plan F16 Task 7) does not start the behaviour graph; the Interact tab can. --layer does the same: the
//                    layers and a graph cannot both own the pose.
//   --audio          (plan F17 Task 17, ENG_AUDIO=ON) starts the sound library at once, and gives a run with --frames or
//                    --screenshot the Audio tab too. Without a usable sound system the viewer logs why and goes on.
//   --screenshot     saves the last frame (read back from the swapchain back buffer before present). When it has no back buffer
//                    (a Wayland compositor that is slow, or hides the window) it is drawn again, for at most 10 s.
//   --script resize  drives the window over 60 frames: 800x600 -> 1x1 -> minimise -> restore -> 1280x720
//                    (12 frames each) and logs the client size the window really got at every step.
//   --script switch:<backend>@<frame>  (plan F7 Task 6, repeatable) switches the backend before that frame, as the
//                    Backend combo of the Device panel does: the window is recreated at the same rectangle, the scene and
//                    its state are restored (Session.h), logged "viewer: backend <old> -> <new>". A target that cannot be
//                    created or cannot show the scene is logged and the old backend comes back.
//   --script shot:<png>@<frame>        (plan F7 Task 6, repeatable) saves that frame, as --screenshot the last one.
//   --script key:<name>@<frame>, click:<x>,<y>@<frame>, drag:<x0>,<y0>,<x1>,<y1>@<frame>  (plan F12 Task 9) input without a
//                    message to the window: the events join those of the window, one per frame from that frame on, as a user
//                    makes them. key: a name of eng::platform::Key, pressed and released (2 frames; no character is typed);
//                    click: the left button (move, press, release); drag: the same with 6 moves in between (9 frames).
//                    Positions are client pixels.
//   --script rightdrag:<x0>,<y0>,<x1>,<y1>@<frame>, wheel:<x>,<y>,<notches>@<frame>, type:<text>@<frame>  (plan F12 Task 10)
//                    the right button; the wheel (2 frames; notches > 0 zoom in); characters without keys, printable ASCII,
//                    one per frame.
//   --script drop:<file>@<frame>       (plan F12 Task 9) as if the file were dropped onto the window.
//                    Several actions go into one --script with ';' between them.
//   --marked-input   (tests) takes only the mouse messages that the test marks (WindowDesc::markedMouseOnly), so the real
//                    mouse cursor over the window has no effect. Windows only.
//   --gpu-validation (plan F7 D6) GPU-based validation on D3D12 (slow); the debug layer is always on.
//   --compare <A>,<B>  (plan F8 Task 13, Compare.h) both backends in one process draw the same scene, time and camera
//                    offscreen at --size; the window shows A, B and the FLIP value of the two, which is computed when the
//                    picture stands still (32 frames after the last change). D = a third column with the FLIP difference; the
//                    camera, Space and dropped files work as above. The clock stands
//                    still at --time (default 0) without --play or Space. No panels and no behaviour graph; the r.VSync cvar has no
//                    effect; --adapter and --warp hold for both. An unknown backend is exit 2, one that is not in this build
//                    or not on this machine exit 3; a validation message on either side is exit 4. With an r.Upscaler.Mode
//                    (plan F9 Task 10) a second line of the title says which upscaler the side uses, or why none, logged
//                    "viewer: compare upscaler <backend>: ON | OFF, render <w>x<h>, <provider and quality, or reason>". While
//                    DLSS is in use a third line has the attribution to NVIDIA.
//   --compare-out <png>  image A left of image B at full size, after --frames frames (default 1; with TAA give 32 or more),
//                    then the viewer ends. Logged with or without it: "viewer: compare <A> <B> flip <mean> psnr <dB>".
//   F12              saves Saved/Screenshots/<backend>-<yyyymmdd-hhmmss>.png (relative to the working dir).
// CVars: r.VSync (default 1), r.Viewer.ShowUI (default 1); --cvar uses CVarSource::CommandLine, the CVar
// panel CVarSource::Console. Default scene: builtin:textured-cube spinning at 45 deg/s. Everything GPU goes through
// the library facade (include/engine, spec K-D, plan F3 Task 4): window from engine/Window.h, eng::Renderer with the
// window handle and its Dear ImGui overlay (beginUi + ImGui:: calls, drawn by renderFrame).
//
// Exit codes (plan F2 Global Constraints): 0 ok, 2 usage / IO, 3 backend not available, 4 validation error,
// 5 device lost / GPU error. On exit it prints the frame count, the average fps of the rendered frames and
// the validation message count. All path arguments are UTF-8 (on Windows from the wide command line).
//
// Linux (plan F12 Task 9): the Vulkan backend in an X11 or Wayland window; the environment variable ENG_WINDOW_SYSTEM (x11 |
// wayland) chooses (engine/Window.h). The window of --compare is an X11 window. What depends on the system is in Host.h.
// macOS (plan F13 Task 9): the Metal backend in a Cocoa window, started from a terminal; an assertion of the Metal API
// validation is exit code 4 (apps/common/MetalValidation.h).
#if defined(ENG_VIEWER_AUDIO)
#include "AudioPanel.h"
#endif
#include "Compare.h"
#include "Host.h"
#include "InteractPanel.h"
#include "Panels.h"
#include "Session.h"

#include "FromChars.h"
#include "Image.h"
#include "InstallPaths.h"
#include "Utf8.h"

#include <engine/LayerSpec.h>
#include <engine/Renderer.h>
#include <engine/Window.h>

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <exception>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr int kExitOk = 0;
constexpr int kExitError = 2;
using eng::rhi::kExitNoBackend;
using eng::rhi::kExitValidation;

// --script steps (plan F7 Task 6): `switch:<backend>@<frame>` and `shot:<png>@<frame>`, at the start / end of that frame;
// `drop:<file>@<frame>` (plan F12 Task 9).
struct ScriptStep {
    enum class Kind { Switch, Shot, Drop };
    Kind kind = Kind::Switch;
    std::string value; // the backend's name, the PNG path or the file
    int frame = 0;
};
// One event of `key:`, `click:`, `drag:` (plan F12 Task 9), `rightdrag:`, `wheel:` or `type:` (Task 10).
struct ScriptInput {
    int frame = 0;
    eng::platform::InputEvent event;
};

struct Options {
    std::string backend;
    bool warp = false;
    int adapter = -1;
    std::string scene{"builtin:textured-cube"};
    std::vector<std::string> cvars;
    std::optional<int> frames;
    std::string screenshot;
    bool scriptResize = false;
    std::vector<ScriptStep> script;
    std::vector<ScriptInput> scriptInput;
    bool gpuValidation = false; // --gpu-validation (plan F7 D6)
    uint32_t width = 1280, height = 720;
    std::string shaderDir, assetDir;
    std::optional<double> time;         // --time (plan F4 Task 7)
    bool play = false;                  // --play
    std::vector<eng::LayerSpec> layers; // --layer
    // Plan F5 Task 7: settings options (as headless).
    std::string configDir, userDir;
    std::vector<std::string> inis;
    std::vector<std::pair<int, int>> sg; // (group or -1 = every group, level)
    bool noAutodetect = false;
    bool noInteract = false; // plan F16 Task 7
    bool markedInput = false;
    bool audio = false; // --audio (plan F17 Task 17)
    std::string compare, compareOut; // --compare, --compare-out (plan F8 Task 13)
};

void printUsage(std::ostream& os) {
    os << "usage:\n"
          "  viewer [--backend vulkan|d3d11|d3d12|metal] [--warp] [--adapter <index>] [--scene builtin:...] [--cvar n=v]...\n"
          "         [--frames N] [--screenshot <png>] [--size WxH] [--shader-dir <dir>] [--gpu-validation]\n"
          "         [--script <action>[;<action>]...]...\n"
          "         [--asset-dir <dir>] [--time <s>] [--play] [--layer <spec>]... [--config-dir <dir>]\n"
          "         [--user-dir <dir>] [--ini <file>]... [--sg <0..4>|<Group>=<0..4>]... [--no-autodetect]\n"
          "         [--no-interact] [--marked-input] "
#if defined(ENG_VIEWER_AUDIO)
          "[--audio] "
#endif
          "[<file.gltf|.glb>]\n"
          "  viewer --compare <backendA>,<backendB> [--compare-out <png>] [options without --backend, --screenshot, --script]\n"
          "script actions: resize, switch:<backend>@<frame>, shot:<png>@<frame>, key:<name>@<frame>, click:<x>,<y>@<frame>,\n"
          "                drag:<x0>,<y0>,<x1>,<y1>@<frame>, rightdrag:<x0>,<y0>,<x1>,<y1>@<frame>,\n"
          "                wheel:<x>,<y>,<notches>@<frame>, type:<text>@<frame>, drop:<file>@<frame>\n"
          "--gpu-validation adds GPU-based validation to the D3D12 debug layer (slow)\n"
          "--backend defaults to r.RHI.PreferredBackend (ini / user ini) when that is set\n"
          "scenes: builtin:triangle, builtin:textured-cube (default), builtin:pbr-spheres, <file>.gltf / .glb\n"
          "exit codes: 0 = ok, 2 = usage / IO error, 3 = backend not available, 4 = validation error,\n"
          "            5 = device lost / GPU error\n";
}

std::optional<int> parseInt(const std::string& s, int min, int max) {
    int v = 0;
    const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc() || p != s.data() + s.size() || v < min || v > max) {
        return std::nullopt;
    }
    return v;
}

// "--sg" value: "<0..4>" (every group, -1) or "<Group>=<0..4>"; nullopt otherwise (as headless).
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

// The names of eng::platform::Key, for `--script key:`.
constexpr std::pair<std::string_view, eng::platform::Key> kKeyNames[] = {
#define ENG_KEY(name) {#name, eng::platform::Key::name}
    ENG_KEY(Tab), ENG_KEY(Left), ENG_KEY(Right), ENG_KEY(Up), ENG_KEY(Down), ENG_KEY(PageUp), ENG_KEY(PageDown),
    ENG_KEY(Home), ENG_KEY(End), ENG_KEY(Insert), ENG_KEY(Delete), ENG_KEY(Backspace), ENG_KEY(Space), ENG_KEY(Enter),
    ENG_KEY(Escape), ENG_KEY(A), ENG_KEY(C), ENG_KEY(V), ENG_KEY(X), ENG_KEY(Y), ENG_KEY(Z), ENG_KEY(F12), ENG_KEY(Ctrl),
    ENG_KEY(Shift), ENG_KEY(Alt), ENG_KEY(F), ENG_KEY(F1),
#undef ENG_KEY
};

// `count` integers with commas between them; empty when `s` is something else.
std::vector<int> parseInts(std::string_view s, size_t count) {
    std::vector<int> out;
    for (size_t from = 0; from <= s.size();) {
        const size_t comma = std::min(s.find(',', from), s.size());
        const auto v = parseInt(std::string(s.substr(from, comma - from)), -16384, 16384);
        if (!v) {
            return {};
        }
        out.push_back(*v);
        from = comma + 1;
    }
    return out.size() == count ? out : std::vector<int>{};
}

// The actions of one --script value. A ';' ends an action only when another one follows, so that a path may have one.
std::vector<std::string> splitScript(const std::string& v) {
    const auto isAction = [](std::string_view s) {
        for (const std::string_view kind : {"switch:", "shot:", "key:", "click:", "drag:", "rightdrag:", "wheel:", "type:", "drop:", "resize;"}) {
            if (s.starts_with(kind)) {
                return true;
            }
        }
        return s == "resize" || s.empty(); // a ';' at the end
    };
    std::vector<std::string> out;
    size_t from = 0;
    for (size_t i = v.find(';'); i != std::string::npos; i = v.find(';', i + 1)) {
        if (isAction(std::string_view(v).substr(i + 1))) {
            out.push_back(v.substr(from, i - from));
            from = i + 1;
        }
    }
    if (from == 0 || from < v.size()) {
        out.push_back(v.substr(from));
    }
    return out;
}

// One action of --script; false (with a message) when it is none.
bool parseScriptAction(const std::string& action, Options& o) {
    using eng::platform::InputEvent;
    if (action == "resize") {
        o.scriptResize = true;
        return true;
    }
    const auto fail = [&action](const std::string& why) {
        std::cerr << "viewer: unknown --script '" << action << "' (" << why << ")\n";
        return false;
    };
    const char* const kActions = "resize, switch:<backend>@<frame>, shot:<png>@<frame>, key:<name>@<frame>, click:<x>,<y>@<frame>, "
                                 "drag:<x0>,<y0>,<x1>,<y1>@<frame>, rightdrag:<x0>,<y0>,<x1>,<y1>@<frame>, "
                                 "wheel:<x>,<y>,<notches>@<frame>, type:<text>@<frame>, drop:<file>@<frame>";
    const size_t colon = action.find(':'), at = action.rfind('@');
    const std::string kind = colon == std::string::npos ? std::string() : action.substr(0, colon);
    const auto frame = at == std::string::npos ? std::nullopt : parseInt(action.substr(at + 1), 0, 10'000'000);
    if (kind.empty() || !frame || at <= colon + 1) {
        return fail(kActions);
    }
    const std::string value = action.substr(colon + 1, at - colon - 1);
    for (const auto& [name, k] : {std::pair{"switch", ScriptStep::Kind::Switch}, std::pair{"shot", ScriptStep::Kind::Shot},
                                  std::pair{"drop", ScriptStep::Kind::Drop}}) {
        if (kind == name) {
            o.script.push_back({k, value, *frame});
            return true;
        }
    }
    int next = *frame; // one event per frame, so that the panels see a press before its release
    const auto add = [&](const InputEvent& e) { o.scriptInput.push_back({next++, e}); };
    if (kind == "key") {
        const auto key = std::find_if(std::begin(kKeyNames), std::end(kKeyNames), [&](const auto& k) { return k.first == value; });
        if (key == std::end(kKeyNames)) {
            std::string names;
            for (const auto& [name, k] : kKeyNames) {
                names += (names.empty() ? "the keys are " : ", ") + std::string(name);
            }
            return fail(names);
        }
        InputEvent e;
        e.type = InputEvent::Type::Key;
        e.key = key->second;
        for (const bool down : {true, false}) {
            e.down = down;
            add(e);
        }
        return true;
    }
    if (kind == "type") {
        for (const char c : value) {
            if (c < ' ' || c > '~') {
                return fail("only printable ASCII characters");
            }
            InputEvent e;
            e.type = InputEvent::Type::Char;
            e.ch = static_cast<uint32_t>(c);
            add(e);
        }
        return true;
    }
    const bool wheel = kind == "wheel", right = kind == "rightdrag", drag = right || kind == "drag";
    const std::vector<int> p = parseInts(value, drag ? 4 : wheel ? 3 : 2);
    if ((!drag && !wheel && kind != "click") || p.empty()) {
        return fail(kActions);
    }
    const auto move = [&](int x, int y) {
        InputEvent e;
        e.x = static_cast<float>(x);
        e.y = static_cast<float>(y);
        add(e);
    };
    const auto button = [&](bool down) {
        InputEvent e;
        e.type = InputEvent::Type::MouseButton;
        e.button = right ? 1 : 0;
        e.down = down;
        add(e);
    };
    move(p[0], p[1]);
    if (wheel) {
        InputEvent e;
        e.type = InputEvent::Type::MouseWheel;
        e.y = static_cast<float>(p[2]);
        add(e);
        return true;
    }
    button(true);
    for (int i = 1; drag && i <= 6; ++i) {
        move(p[0] + (p[2] - p[0]) * i / 6, p[1] + (p[3] - p[1]) * i / 6);
    }
    button(false);
    return true;
}

std::optional<Options> parseArgs(const std::vector<std::string>& args) {
    Options o;
    bool positional = false;
    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& k = args[i];
        if (k == "--warp") {
            o.warp = true;
            continue;
        }
        if (k == "--play") {
            o.play = true;
            continue;
        }
        if (k == "--no-autodetect") {
            o.noAutodetect = true;
            continue;
        }
        if (k == "--marked-input") {
            o.markedInput = true;
            continue;
        }
#if defined(ENG_VIEWER_AUDIO)
        if (k == "--audio") {
            o.audio = true;
            continue;
        }
#endif
        if (k == "--gpu-validation") {
            o.gpuValidation = true;
            continue;
        }
        if (k == "--no-interact") {
            o.noInteract = true;
            continue;
        }
        if (k.rfind("--", 0) != 0) {
            if (positional) {
                std::cerr << "viewer: more than one file given ('" << k << "')\n";
                return std::nullopt;
            }
            o.scene = k; // viewer [options] <file.gltf|.glb>
            positional = true;
            continue;
        }
        if (i + 1 >= args.size()) {
            std::cerr << "viewer: option '" << k << "' needs a value (or is unknown)\n";
            return std::nullopt;
        }
        const std::string& v = args[++i];
        if (k == "--backend") {
            o.backend = v;
        } else if (k == "--compare") {
            o.compare = v;
        } else if (k == "--compare-out") {
            o.compareOut = v;
        } else if (k == "--adapter") {
            auto n = parseInt(v, 0, 64);
            if (!n) {
                std::cerr << "viewer: --adapter must be an integer in [0, 64]\n";
                return std::nullopt;
            }
            o.adapter = *n;
        } else if (k == "--scene") {
            o.scene = v;
        } else if (k == "--cvar") {
            o.cvars.push_back(v);
        } else if (k == "--frames") {
            o.frames = parseInt(v, 1, 10'000'000);
            if (!o.frames) {
                std::cerr << "viewer: --frames must be a positive integer\n";
                return std::nullopt;
            }
        } else if (k == "--screenshot") {
            o.screenshot = v;
        } else if (k == "--script") {
            for (const std::string& action : splitScript(v)) {
                if (!parseScriptAction(action, o)) {
                    return std::nullopt;
                }
            }
        } else if (k == "--size") {
            const size_t x = v.find('x');
            auto w = x == std::string::npos ? std::nullopt : parseInt(v.substr(0, x), 1, 16384);
            auto h = x == std::string::npos ? std::nullopt : parseInt(v.substr(x + 1), 1, 16384);
            if (!w || !h) {
                std::cerr << "viewer: --size expects WxH (got '" << v << "')\n";
                return std::nullopt;
            }
            o.width = static_cast<uint32_t>(*w);
            o.height = static_cast<uint32_t>(*h);
        } else if (k == "--time") {
            double t = 0.0;
            const auto [p, ec] = eng::compat::fromChars(v.data(), v.data() + v.size(), t);
            if (v.empty() || ec != std::errc() || p != v.data() + v.size() || !std::isfinite(t)) {
                std::cerr << "viewer: --time must be a finite number (got '" << v << "')\n";
                return std::nullopt;
            }
            o.time = t;
        } else if (k == "--layer") {
            auto spec = eng::parseLayerSpec(v);
            if (!spec) {
                std::cerr << "viewer: --layer " << o.layers.size() + 1 << ": " << spec.error() << "\n";
                return std::nullopt;
            }
            o.layers.push_back(std::move(*spec));
        } else if (k == "--shader-dir") {
            o.shaderDir = v;
        } else if (k == "--asset-dir") {
            o.assetDir = v;
        } else if (k == "--config-dir") {
            o.configDir = v;
        } else if (k == "--user-dir") {
            o.userDir = v;
        } else if (k == "--ini") {
            o.inis.push_back(v);
        } else if (k == "--sg") {
            auto sg = parseSg(v);
            if (!sg) {
                std::cerr << "viewer: --sg expects 0..4 or <Group>=0..4 (got '" << v << "')\n";
                return std::nullopt;
            }
            o.sg.push_back(*sg);
        } else {
            std::cerr << "viewer: unknown option '" << k << "'\n";
            return std::nullopt;
        }
    }
    if (o.compare.empty() && !o.compareOut.empty()) {
        std::cerr << "viewer: --compare-out needs --compare\n";
        return std::nullopt;
    }
    if (!o.compare.empty()) {
        for (const auto& [name, given] : {std::pair{"--backend", !o.backend.empty()}, std::pair{"--screenshot", !o.screenshot.empty()},
                                          std::pair{"--audio", o.audio},
                                          std::pair{"--script", o.scriptResize || !o.script.empty() || !o.scriptInput.empty()}}) {
            if (given) {
                std::cerr << "viewer: --compare does not go with " << name << "\n";
                return std::nullopt;
            }
        }
    }
    return o;
}

// Plan F5 Task 7: the ini layers (loadConfig), --ini (UserIni) and --sg (CommandLine), before the renderer exists.
bool applySettingsOptions(eng::Settings& settings, const Options& o, const fs::path& configDir,
                          const fs::path& userDir) {
    const auto report = [](const eng::Result<eng::ConfigReport>& r) {
        if (!r) {
            std::cerr << "viewer: " << r.error().message << "\n";
            return false;
        }
        for (const std::string& f : r->filesLoaded) {
            std::cerr << "[info] ini: loaded " << f << "\n";
        }
        for (const std::string& w : r->warnings) {
            std::cerr << "[warn] ini: " << w << "\n";
        }
        return true;
    };
    if (!configDir.empty() || !userDir.empty()) {
        eng::ConfigPaths paths;
        paths.configDir = configDir;
        paths.platform = eng::viewer::kConfigPlatform;
        paths.userDir = userDir;
        if (!report(settings.loadConfig(paths))) {
            return false;
        }
    }
    for (const std::string& ini : o.inis) {
        if (!report(settings.loadIni(eng::golden::fromUtf8(ini), eng::CVarSource::UserIni))) {
            return false;
        }
    }
    for (const auto& [group, level] : o.sg) {
        if (group < 0) {
            settings.setAllScalability(level, eng::CVarSource::CommandLine);
            continue;
        }
        if (!settings.setScalability(static_cast<eng::ScalabilityGroup>(group), level, eng::CVarSource::CommandLine)) {
            std::cerr << "viewer: --sg " << eng::scalabilityGroupName(static_cast<eng::ScalabilityGroup>(group)) << "="
                      << level << " rejected\n";
            return false;
        }
    }
    return true;
}

// Plan F5 Task 7: Renderer::autoDetectScalability, applied to every group at UserIni. First run: also
// r.Scalability.AutoDetected=1 and the user ini is saved. Returns the text the Scalability tab shows.
std::string runAutoDetect(eng::Renderer& renderer, eng::Settings& settings, const fs::path& userDir, bool firstRun) {
    auto ad = renderer.autoDetectScalability();
    if (!ad) {
        std::cerr << "[warn] viewer: auto detect failed: " << ad.error().message << "\n";
        return "failed: " + ad.error().message;
    }
    std::printf("viewer: autodetect level=%d gpu_ms=%.6f reason=%s\n", ad->level, ad->gpuMsPerFrame, ad->reason.c_str());
    settings.setAllScalability(ad->level, eng::CVarSource::UserIni);
    if (firstRun) {
        (void)settings.set("r.Scalability.AutoDetected", "1", eng::CVarSource::UserIni);
        if (auto r = settings.saveUserConfig(userDir); r) {
            std::printf("viewer: saved %s\n", eng::golden::toUtf8((userDir / "Engine.ini").lexically_normal()).c_str());
        } else {
            std::cerr << "[warn] viewer: " << r.error().message << "\n";
        }
    }
    std::fflush(stdout);
    char text[96];
    std::snprintf(text, sizeof(text), "level %d, %.3f ms: ", ad->level, ad->gpuMsPerFrame);
    return text + ad->reason;
}

bool applyCVars(eng::Settings& reg, const std::vector<std::string>& cvars) {
    for (const std::string& kv : cvars) {
        const size_t eq = kv.find('=');
        if (eq == std::string::npos || eq == 0) {
            std::cerr << "viewer: --cvar expects name=value (got '" << kv << "')\n";
            return false;
        }
        const std::string name = kv.substr(0, eq), value = kv.substr(eq + 1);
        if (!reg.find(name)) {
            std::cerr << "viewer: unknown cvar '" << name << "'\n";
            return false;
        }
        if (!reg.set(name, value, eng::CVarSource::CommandLine)) {
            std::cerr << "viewer: cvar '" << name << "' rejected value '" << value << "'\n";
            return false;
        }
    }
    return true;
}

bool isGltfPath(const std::string& p) {
    std::string ext = p.size() >= 5 ? p.substr(p.size() - 5) : p;
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
    return ext == ".gltf" || (ext.size() >= 4 && ext.substr(ext.size() - 4) == ".glb");
}

std::optional<eng::rhi::Backend> compiledBackend(const std::string& name) {
    for (const eng::rhi::Backend b : eng::Renderer::compiledBackends()) {
        if (name == eng::rhi::toString(b)) {
            return b;
        }
    }
    return std::nullopt;
}

bool saveImage(const fs::path& out, eng::Image&& img) {
    if (out.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(out.parent_path(), ec);
    }
    eng::golden::Image im;
    im.width = static_cast<int>(img.width);
    im.height = static_cast<int>(img.height);
    im.channels = 4;
    im.rgba8 = std::move(img.rgba8);
    if (!eng::golden::savePng(out, im)) {
        std::cerr << "viewer: cannot write '" << eng::golden::toUtf8(out) << "'\n";
        return false;
    }
    std::cerr << "[info] viewer: screenshot " << eng::golden::toUtf8(out) << " (" << im.width << "x" << im.height << ")\n";
    return true;
}

// Plan F7 Task 7: a file that loads in the background.
struct Pending {
    eng::AssetHandle asset;
    std::string path;
    int frames = 0; // rendered since the load started
};

// The window and the renderer in it: what a backend switch replaces (plan F7 D11: a DXGI flip-model swapchain ties its HWND
// to DXGI for good, so the window goes too).
struct Host {
    std::unique_ptr<eng::platform::Window> window;
    std::unique_ptr<eng::Renderer> renderer; // destroyed first
};

eng::Result<Host> openHost(eng::platform::WindowDesc wd, eng::RendererDesc rd, const std::string& title) {
    wd.title = "eng viewer - " + std::string(eng::rhi::toString(rd.backend)) + (rd.warp ? " (WARP)" : "") + " - " + title;
    Host h;
    auto window = eng::platform::Window::create(wd);
    if (!window) {
        return std::unexpected(window.error());
    }
    h.window = std::move(*window);
    rd.window = eng::nativeWindowOf(*h.window);
    rd.width = h.window->size().width;
    rd.height = h.window->size().height;
    auto renderer = eng::Renderer::create(rd);
    if (!renderer) {
        return std::unexpected(renderer.error());
    }
    h.renderer = std::move(*renderer);
    std::cerr << "[info] viewer: backend " << eng::rhi::toString(rd.backend) << ": " << h.renderer->caps().adapterName
              << " (API " << h.renderer->caps().apiVersion << ", tier " << h.renderer->caps().tier << ")\n";
    return h;
}

std::string timestamp() {
    const std::time_t t = std::time(nullptr);
    const std::tm tm = eng::viewer::localTime(t);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y%m%d-%H%M%S", &tm);
    return buf;
}

// Plan F6b Task 5: "viewer: splats <n> primitives, <m> splats" for a loaded scene with KHR_gaussian_splatting.
void logSplats(const eng::Renderer& renderer, eng::SceneHandle scene) {
    const eng::SceneInfo si = renderer.sceneInfo(scene);
    if (si.splatPrimitives > 0) {
        std::printf("viewer: splats %u primitives, %llu splats\n", si.splatPrimitives,
                    static_cast<unsigned long long>(si.splatCount));
        std::fflush(stdout);
    }
}

int run(const std::vector<std::string>& args) {
    if (args.size() == 2 && (args[1] == "--help" || args[1] == "-h")) {
        printUsage(std::cout);
        return kExitOk;
    }
    auto opts = parseArgs(args);
    if (!opts) {
        printUsage(std::cerr);
        return kExitError;
    }

    eng::viewer::CompareOptions compare; // plan F8 Task 13
    if (!opts->compare.empty()) {
        const auto pair = eng::viewer::parseBackendPair(opts->compare);
        if (!pair) {
            std::cerr << "viewer: " << pair.error().message << "\n";
            return pair.error().exitCode;
        }
        compare.backends = *pair;
    }

    eng::Settings settings;
    // Plan F5 Task 1 / Task 7: every cvar change is logged, from the ini layers on (tests/viewer/run_viewer.py reads
    // "[info] cvar r.Animation.Loop = 0 (Console)" and "[info] cvar sg.ShadowQuality = 0 (UserIni)").
    settings.registry().onChanged([](const eng::CVar& c) {
        const eng::CVarValue& v = c.value();
        std::string text;
        if (const bool* b = std::get_if<bool>(&v)) {
            text = *b ? "1" : "0";
        } else if (const int32_t* i = std::get_if<int32_t>(&v)) {
            text = std::to_string(*i);
        } else if (const float* f = std::get_if<float>(&v)) {
            text = std::to_string(*f);
        } else {
            text = std::get<std::string>(v);
        }
        std::printf("[info] cvar %s = %s (%s)\n", std::string(c.name()).c_str(), text.c_str(),
                    std::string(eng::cvarSourceName(c.source())).c_str());
        std::fflush(stdout);
    });
    // Plan F5 Task 7: the ini layers (defaults only in an interactive run), --ini and --sg, then the backend.
    const bool interactive = !opts->frames && opts->screenshot.empty() && opts->compareOut.empty();
#if defined(ENG_VIEWER_AUDIO)
    // Only a run that has the Audio tab: the au.* rows would move the others in the CVars tab. Before the ini layers.
    const bool audioTab = interactive || opts->audio;
    if (audioTab) {
        eng::audio::registerCVars();
    }
#endif
    // Plan F7 Task 8: explicit option, else the install, else the build tree.
#if defined(ENG_DEFAULT_SHADER_DIR)
    const char* const buildShaderDir = ENG_DEFAULT_SHADER_DIR;
#else
    const char* const buildShaderDir = nullptr;
#endif
    const std::optional<fs::path> installed = eng::app::installRoot();
    const fs::path shaderDir = eng::app::dataDir(opts->shaderDir, installed, "shaders", buildShaderDir);
    const fs::path assetDir = eng::app::dataDir(opts->assetDir, installed, "assets", ENG_DEFAULT_ASSET_DIR);
    if (installed) {
        std::cerr << "[info] viewer: install root " << eng::golden::toUtf8(*installed) << "\n";
        if (eng::app::useBuiltinEnvironment(settings, assetDir)) {
            std::cerr << "[info] viewer: no " << eng::golden::toUtf8(assetDir / "environments")
                      << ": r.IBL.Environment = builtin (ProjectIni)\n";
        }
    }
    fs::path configDir, userDir = fs::current_path() / "Saved" / "Config";
    if (interactive || !opts->configDir.empty()) {
        configDir = eng::app::dataDir(opts->configDir, installed, "Config", ENG_DEFAULT_CONFIG_DIR);
    }
    if (!opts->userDir.empty()) {
        userDir = eng::golden::fromUtf8(opts->userDir);
    }
    if (!applySettingsOptions(settings, *opts, configDir, interactive || !opts->userDir.empty() ? userDir : fs::path())) {
        return kExitError;
    }
    const bool userIniExisted = fs::exists(userDir / "Engine.ini");
    if (opts->backend.empty() && opts->compare.empty()) {
        const eng::CVar* preferred = settings.find("r.RHI.PreferredBackend");
        opts->backend = preferred ? preferred->getString() : std::string();
        if (opts->backend.empty()) {
            std::cerr << "viewer: --backend is required (or r.RHI.PreferredBackend in an ini)\n";
            printUsage(std::cerr);
            return kExitError;
        }
        std::cerr << "[info] viewer: backend from r.RHI.PreferredBackend: " << opts->backend << "\n";
    }
    const std::optional<eng::rhi::Backend> backend =
        opts->compare.empty() ? compiledBackend(opts->backend) : std::optional(compare.backends[0]);
    if (!backend) {
        std::cerr << "viewer: backend '" << opts->backend << "' not available in this build\n";
        return kExitNoBackend;
    }
    for (const ScriptStep& step : opts->script) {
        if (step.kind == ScriptStep::Kind::Switch && !compiledBackend(step.value)) {
            std::cerr << "viewer: --script switch: backend '" << step.value << "' not available in this build\n";
            return kExitNoBackend;
        }
    }
    if (opts->scene.rfind("builtin:", 0) == 0) {
        bool knownScene = false;
        for (const std::string_view n : eng::Renderer::builtinScenes()) {
            knownScene = knownScene || opts->scene == n;
        }
        if (!knownScene) {
            std::cerr << "viewer: unknown scene '" << opts->scene << "'\n";
            return kExitError;
        }
    }

    eng::CVar* vsyncVar = settings.registry().registerInt(
        "r.VSync", 1, "Present with vertical sync (1) or as fast as possible (0)", eng::CVarFlags::None, 0, 1);
    eng::CVar* showUi = settings.registry().registerBool("r.Viewer.ShowUI", true, "Draw the viewer's ImGui panels");

    eng::platform::WindowDesc wd;
    wd.width = opts->scriptResize ? 800 : opts->width;
    wd.height = opts->scriptResize ? 600 : opts->height;
    wd.markedMouseOnly = opts->markedInput;
    // Everything GPU through the library facade (include/engine, spec K-D, plan F3 Task 4).
    eng::RendererDesc rd;
    rd.backend = *backend;
    rd.warp = opts->warp;
    rd.adapterIndex = opts->adapter;
    rd.gpuValidation = opts->gpuValidation;
    rd.debugUi = true;
    rd.prepareUpscalers = true; // plan F9 Task 10: r.Upscaler.Mode can change at any time; starts no SDK
    rd.shaderDir = shaderDir;
    rd.assetDir = assetDir;
    // --cvar before the renderer exists only for the viewer's own cvars; the renderer's are registered by create,
    // so the command line is applied (CommandLine source) right after it, before vsync / the scene are read.
    rd.vsync = true;
    if (!opts->compare.empty()) {
        compare.renderer = rd;
        compare.renderer.debugUi = false;
        compare.renderer.width = opts->width;
        compare.renderer.height = opts->height;
        compare.scene = opts->scene;
        compare.time = opts->time;
        compare.play = opts->play;
        compare.layers = opts->layers;
        compare.frames = opts->frames;
        compare.out = eng::golden::fromUtf8(opts->compareOut);
        compare.markedInput = opts->markedInput;
        compare.applyCVars = [&] { return applyCVars(settings, opts->cvars); };
        return eng::viewer::runCompare(compare);
    }
    auto host = openHost(wd, rd, opts->scene);
    if (!host) {
        std::cerr << "viewer: " << (host.error().exitCode == kExitNoBackend ? "backend not available: " : "")
                  << host.error().message << "\n";
        return host.error().exitCode;
    }
    eng::viewer::DebugUi ui;
    ui.userDir = userDir;
    // Plan F5 Task 7: first-run auto-detect (interactive runs only, so test runs never auto-detect).
    if (interactive && !userIniExisted && !opts->noAutodetect) {
        ui.lastAutoDetect = runAutoDetect(*host->renderer, settings, userDir, true);
    }
    if (!applyCVars(settings, opts->cvars)) {
        return kExitError;
    }
    bool vsync = vsyncVar->getInt() != 0;
    if (!vsync) {
        if (auto r = host->renderer->setVsync(false); !r) {
            std::cerr << "viewer: " << r.error().message << "\n";
            return r.error().exitCode;
        }
    }
    int exitCode = kExitOk;
    std::string exitMessage;
    {
        eng::AssetHandle asset; // null until the first scene is loaded
        eng::SceneHandle scene;
        eng::platform::Window::Size size = host->window->size();
        const auto aspectOf = [](eng::platform::Window::Size s) {
            return float(std::max(1u, s.width)) / float(std::max(1u, s.height));
        };
        eng::viewer::Orbit orbit;
        bool dragPan = false; // the left button: Interact, which tells a click from a drag
        float mouseX = 0.0f, mouseY = 0.0f;
        // Plan F4 Task 7: the animation clock and layers.
        eng::viewer::AnimationState anim;
        anim.clock = opts->time.value_or(0.0);
        anim.play(opts->play || !opts->time);
        eng::viewer::Interact interact; // plan F16 Task 7: the behaviour graph of `scene`
#if defined(ENG_VIEWER_AUDIO)
        eng::viewer::AudioPanel audio; // plan F17 Task 17
        if (audioTab) {
            ui.audioTab = [&audio](eng::Renderer& renderer, eng::SceneHandle s) { audio.drawTab(renderer, s); };
        }
        if (opts->audio) {
            audio.open();
        }
#endif

        // Plan F7 Task 7: loading. A new load cancels the running one; finishLoad shows the asset once it is Ready.
        std::string sceneName = opts->scene;
        std::optional<Pending> pending;
        const auto startLoad = [&](const std::string& path) -> eng::Result<void> {
            if (pending) {
                std::printf("viewer: cancelled loading %s\n", pending->path.c_str());
                host->renderer->releaseAsset(pending->asset);
                pending.reset();
                ui.loading.clear();
            }
            auto a = host->renderer->loadAssetAsync(eng::golden::fromUtf8(path));
            if (!a) {
                return std::unexpected(a.error());
            }
            pending = Pending{*a, path};
            ui.loading = eng::golden::toUtf8(eng::golden::fromUtf8(path).filename());
            std::printf("viewer: loading %s\n", path.c_str());
            std::fflush(stdout);
            return {};
        };
        // Error: the asset cannot be loaded or shown; the scene stays as it was.
        const auto finishLoad = [&](bool wait) -> eng::Result<void> {
            if (!pending) {
                return {};
            }
            if (wait) {
                (void)host->renderer->waitForAsset(pending->asset); // the state below has the error
            } else {
                host->renderer->pollAssets();
            }
            const eng::AssetStatus status = host->renderer->assetStatus(pending->asset);
            if (status.state == eng::AssetState::Loading) {
                return {};
            }
            const Pending done = *std::exchange(pending, std::nullopt);
            ui.loading.clear();
            if (status.state != eng::AssetState::Ready) {
                host->renderer->releaseAsset(done.asset);
                return std::unexpected(status.error.value_or(eng::Error{kExitError, "the asset is gone"}));
            }
            auto s = host->renderer->instantiate(done.asset);
            if (!s) {
                host->renderer->releaseAsset(done.asset);
                host->renderer->setActiveScene(scene);
                return std::unexpected(s.error());
            }
            const bool first = !scene;
            host->renderer->releaseAsset(asset);
            host->renderer->setActiveScene(*s);
            asset = done.asset;
            scene = *s;
            logSplats(*host->renderer, scene);
            sceneName = done.path;
#if defined(ENG_VIEWER_AUDIO)
            audio.sceneReplaced();
#endif
            anim.layers.clear(); // node / animation indices of the old asset (plan F4 Task 7)
            orbit.reset(host->renderer->fitCamera(scene, aspectOf(host->window->size())));
            host->renderer->setCamera(orbit.camera());
            for (size_t i = 0; first && i < opts->layers.size(); ++i) {
                auto l = eng::resolveLayerSpec(*host->renderer, scene, opts->layers[i]);
                if (!l) {
                    return std::unexpected(eng::Error{kExitError, "--layer " + std::to_string(i + 1) + ": " + l.error()});
                }
                anim.layers.push_back({std::move(*l)});
            }
            interact.setScene(*host->renderer, scene, eng::golden::fromUtf8(done.path), !opts->noInteract && anim.layers.empty());
            std::printf("viewer: loaded %s after %d frames\n", done.path.c_str(), done.frames);
            std::fflush(stdout);
            return {};
        };
        {
            auto opened = startLoad(opts->scene);
            if (opened) {
                opened = finishLoad(!interactive); // an interactive run shows its window while the file loads
            }
            if (!opened) {
                std::cerr << "viewer: " << opened.error().message << "\n";
                return opened.error().exitCode;
            }
        }
        // Plan F7 Task 6, the backend switch (Backend combo, --script switch). The clock, the layers' start times and the
        // camera stay in `anim` / `orbit`; the renderer's part goes through the SessionState.
        // The scene loads as every other one, with loadAssetAsync.
        eng::rhi::Backend current = *backend;
        const auto backendName = [](eng::rhi::Backend b) { return std::string(eng::rhi::toString(b)); };
        eng::viewer::FrameStats stats;
        // Loads the scene of a switch into the new renderer. An interactive viewer goes on meanwhile: the new window answers
        // and shows "Loading <name>". Null: the user closed the window.
        const auto loadForSwitch = [&](Host& h, const std::string& path) -> eng::Result<eng::AssetHandle> {
            const auto a = h.renderer->loadAssetAsync(eng::golden::fromUtf8(path));
            if (!a) {
                return a;
            }
            std::printf("viewer: loading %s\n", path.c_str());
            std::fflush(stdout);
            if (!interactive) { // --frames, --screenshot: repeatable images
                (void)h.renderer->waitForAsset(*a); // the state below has the error
            }
            ui.loading = eng::golden::toUtf8(eng::golden::fromUtf8(path).filename());
            eng::Result<void> drawn;
            int frames = 0;
            auto before = std::chrono::steady_clock::now();
            while (h.renderer->assetStatus(*a).state == eng::AssetState::Loading) {
                h.window->pollEvents(); // dropped files stay in the window until the main loop takes them
                if (h.window->shouldClose()) {
                    break;
                }
                const eng::platform::Window::Size ws = h.window->size();
                if (h.window->minimized() || ws.width == 0 || ws.height == 0) {
                    h.window->waitEvents(16);
                    h.renderer->pollAssets();
                    continue;
                }
                if (!(ws == size)) {
                    h.renderer->resize(ws.width, ws.height);
                    size = ws;
                }
                const auto now = std::chrono::steady_clock::now();
                h.renderer->beginUi(std::chrono::duration<float>(now - before).count(), h.window->dpiScale(),
                                    h.window->takeEvents());
                before = now;
                if (showUi->getBool()) {
                    eng::viewer::drawPanels(*h.renderer, {}, stats, ui, interact);
                }
                drawn = h.renderer->renderFrame();
                if (!drawn) {
                    break;
                }
                ++frames;
            }
            ui.loading.clear();
            if (!drawn) {
                return std::unexpected(drawn.error());
            }
            const eng::AssetStatus status = h.renderer->assetStatus(*a);
            if (status.state == eng::AssetState::Loading) {
                std::printf("viewer: cancelled loading %s\n", path.c_str());
                h.renderer->releaseAsset(*a);
                return eng::AssetHandle{};
            }
            if (status.state != eng::AssetState::Ready) {
                return std::unexpected(status.error.value_or(eng::Error{kExitError, "the asset is gone"}));
            }
            std::printf("viewer: loaded %s after %d frames\n", path.c_str(), frames);
            std::fflush(stdout);
            return *a;
        };
        const auto openSession = [&](eng::rhi::Backend b, const eng::platform::WindowDesc& at,
                                     const eng::viewer::SessionState& state) -> eng::Result<void> {
            eng::RendererDesc desc = rd;
            desc.backend = b;
            desc.vsync = state.vsync;
            auto next = openHost(at, desc, state.scene);
            if (!next) {
                return std::unexpected(next.error());
            }
            size = next->window->size();
            const auto newAsset = loadForSwitch(*next, state.scene);
            eng::Result<eng::SceneHandle> newScene; // null when the user closed the window
            if (!newAsset) {
                newScene = std::unexpected(newAsset.error());
            } else if (*newAsset) {
                newScene = eng::viewer::restoreSession(*next->renderer, state, *newAsset);
            }
            if (!newScene) {
                (void)next->renderer->finish();
                const bool messages = next->renderer->validationErrorCount() > 0;
                return std::unexpected(eng::Error{messages ? kExitValidation : newScene.error().exitCode,
                                                  newScene.error().message});
            }
            host = std::move(next); // both members of the old one are null
            asset = *newAsset;
            scene = *newScene;
            if (scene) {
                logSplats(*host->renderer, scene);
                // A graph has no state that a new renderer could take over: it starts again from its beginning.
                interact.setScene(*host->renderer, scene, eng::golden::fromUtf8(state.scene), state.graphRuns);
            }
            current = b;
            return {};
        };
        // An error ends the viewer with its exit code; a target that does not work is not one (the old backend is back).
        const auto switchBackend = [&](eng::rhi::Backend to) -> eng::Result<void> {
            eng::viewer::SessionState base;
            base.scene = sceneName;
            base.camera = orbit;
            base.time = anim.clock;
            base.playing = anim.playing;
            base.layers = anim.layersAtClock();
            base.vsync = vsync;
            base.graphRuns = interact.running();
#if defined(ENG_VIEWER_AUDIO)
            audio.closeMicrophone(); // never open while no window shows its mark
#endif
            const eng::viewer::SessionState state = eng::viewer::captureSession(*host->renderer, scene, base);
            const eng::platform::Window::Position p = host->window->position();
            eng::platform::WindowDesc at;
            at.x = p.x;
            at.y = p.y;
            at.width = host->window->size().width;
            at.height = host->window->size().height;
            at.markedMouseOnly = opts->markedInput;
            const eng::rhi::Backend from = current;
            if (auto r = host->renderer->finish(); !r) {
                return r;
            }
            if (const uint32_t n = host->renderer->validationErrorCount(); n > 0) {
                return std::unexpected(eng::Error{kExitValidation, std::to_string(n) + " validation message(s) on " +
                                                                       backendName(from) + " before the switch"});
            }
            host->renderer.reset();
            host->window.reset();
            interact = {}; // its scene went with the old renderer; openSession sets the new one
            const auto opened = openSession(to, at, state);
            if (opened && !scene) {
                return {}; // closed while the scene loaded
            }
            if (opened) {
                ui.backendError.clear();
                std::printf("viewer: backend %s -> %s\n", backendName(from).c_str(), backendName(to).c_str());
                std::fflush(stdout);
                return {};
            }
            if (opened.error().exitCode == kExitValidation) {
                return opened; // a validation message is never only a reason to go back
            }
            ui.backendError = backendName(to) + ": " + opened.error().message;
            std::printf("viewer: backend %s -> %s failed: %s\n", backendName(from).c_str(), backendName(to).c_str(),
                        opened.error().message.c_str());
            if (auto back = openSession(from, at, state); !back || !scene) {
                return back;
            }
            std::printf("viewer: back on %s\n", backendName(from).c_str());
            std::fflush(stdout);
            return {};
        };

        const auto start = std::chrono::steady_clock::now();
        auto last = start;
        double renderedMs = 0.0;
        int rendered = 0;
        bool screenshotTaken = false;
        bool firstShown = false;
        bool f12 = false;
        const int total = opts->frames.value_or(-1);
        // A frame that a screenshot needs may have no back buffer (acquireNextImage on Wayland). It is drawn again then, without its
        // script steps and at the same time of the animation clock.
        bool again = false;
        std::optional<std::chrono::steady_clock::time_point> againUntil;
        for (int frame = 0; total < 0 || frame < total; frame += again ? 0 : 1) {
            const bool repeated = std::exchange(again, false);
            if (!repeated) {
                againUntil.reset();
            }
            host->window->pollEvents();
            if (host->window->shouldClose()) {
                break;
            }
            if (opts->scriptResize && !repeated) {
                const char* step = nullptr;
                if (frame == 0) {
                    const eng::platform::Window::Size work = eng::viewer::workArea(); // the OS may keep a window within it
                    std::printf("viewer: work area %ux%u, scale %g\n", work.width, work.height, double(host->window->dpiScale()));
                    host->window->setClientSize(800, 600);
                    step = "client";
                } else if (frame == 12) {
                    host->window->setClientSize(1, 1);
                    step = "client";
                } else if (frame == 24) {
                    host->window->minimize();
                    step = "minimised client";
                } else if (frame == 36) {
                    host->window->restore();
                    step = "restored, client";
                } else if (frame == 48) {
                    host->window->setClientSize(1280, 720);
                    step = "client";
                }
                if (step) {
                    std::printf("viewer: frame %d script: %s %ux%u\n", frame, step, host->window->size().width, host->window->size().height);
                    std::fflush(stdout);
                }
            }
            std::vector<eng::platform::InputEvent> events = host->window->takeEvents();
            for (const ScriptInput& input : opts->scriptInput) {
                if (input.frame == frame && !repeated) {
                    events.push_back(input.event);
                }
            }
            for (const auto& e : events) {
                if (e.type == eng::platform::InputEvent::Type::Key && e.key == eng::platform::Key::F12 && e.down) {
                    f12 = true;
                }
                if (e.type == eng::platform::InputEvent::Type::Key && e.key == eng::platform::Key::F1 && e.down) {
                    ui.focusConsole = true; // plan F5 Task 7: select the Console tab and focus its input
                }
            }
            // Drag-and-drop (plan F3 Task 8): the last dropped .gltf / .glb replaces the scene.
            std::vector<std::string> droppedFiles = host->window->takeDroppedFiles();
            for (const ScriptStep& step : opts->script) {
                if (step.kind == ScriptStep::Kind::Drop && step.frame == frame && !repeated) {
                    droppedFiles.push_back(step.value);
                }
            }
            for (const std::string& path : droppedFiles) {
                if (!isGltfPath(path)) {
                    std::cerr << "[warn] viewer: dropped file is not a .gltf / .glb: " << path << "\n";
                    continue;
                }
                std::printf("viewer: dropped %s\n", path.c_str());
                std::fflush(stdout);
                if (auto r = startLoad(path); !r) {
                    std::cerr << "[error] viewer: cannot load the dropped file: " << r.error().message << "\n";
                }
            }
            const bool starting = !scene; // the scene of the command line still loads
            if (auto r = finishLoad(total > 0 && frame == total - 1); !r) {
                if (starting) {
                    exitCode = r.error().exitCode;
                    exitMessage = r.error().message;
                    break;
                }
                std::cerr << "[error] viewer: cannot load the dropped file: " << r.error().message << "\n";
            }
            const auto now = std::chrono::steady_clock::now();
            const float dt = std::chrono::duration<float>(now - last).count();
            last = now;
            eng::platform::Window::Size ws = host->window->size();
            const bool shown = !host->window->minimized() && ws.width > 0 && ws.height > 0;
#if defined(ENG_VIEWER_AUDIO)
            if (!shown) { // before update, which starts the recording of a microphone that has just opened
                audio.closeMicrophone(); // never open while no window shows its mark; the sound goes on
            }
            audio.update(*host->renderer, scene, orbit.camera(), dt);
#endif

            if (const bool wantVsync = vsyncVar->getInt() != 0; wantVsync != vsync) {
                vsync = wantVsync;
                if (auto r = host->renderer->setVsync(vsync); !r) {
                    exitCode = r.error().exitCode;
                    exitMessage = r.error().message;
                    break;
                }
            }
            if (!shown) {
                host->window->waitEvents(16);
                continue;
            }
            if (!(ws == size)) {
                host->renderer->resize(ws.width, ws.height);
                size = ws;
            }
            // Plan F7 Task 6: before the frame, never while minimised (a minimised window has no size to recreate).
            // Without a scene (the first file still loads) the request waits.
            for (const ScriptStep& step : opts->script) {
                if (step.kind == ScriptStep::Kind::Switch && step.frame == frame && !repeated) {
                    ui.requestedBackend = compiledBackend(step.value);
                }
            }
            std::optional<eng::rhi::Backend> wanted;
            if (scene) {
                wanted = std::exchange(ui.requestedBackend, std::nullopt);
            }
            if (wanted && *wanted != current) {
                if (auto r = switchBackend(*wanted); !r) {
                    exitCode = r.error().exitCode;
                    exitMessage = r.error().message;
                    break;
                }
                if (!scene) { // the window was closed while the scene loaded
                    break;
                }
                if (pending) { // the load went with the old renderer
                    const std::string path = std::exchange(pending, std::nullopt)->path;
                    if (auto r = startLoad(path); !r) {
                        ui.loading.clear();
                        std::cerr << "[error] viewer: cannot load the dropped file: " << r.error().message << "\n";
                    }
                }
                last = std::chrono::steady_clock::now();
                dragPan = false;
                events.clear(); // of the old window
                ws = size;
            }
            // Plan F5 Task 7: the Scalability tab's "Auto detect", outside the UI frame (it renders its own frames).
            if (ui.autoDetectRequested) {
                ui.autoDetectRequested = false;
                ui.lastAutoDetect = runAutoDetect(*host->renderer, settings, userDir, false);
            }
            host->renderer->beginUi(dt, host->window->dpiScale(), events);
            // Orbit camera input (not when the UI wants the mouse / keyboard).
            const bool uiMouse = ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse && showUi->getBool();
            const bool uiKeys = ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureKeyboard && showUi->getBool();
            for (const auto& e : events) {
                using T = eng::platform::InputEvent::Type;
                if (e.type == T::MouseMove) {
                    const float dx = e.x - mouseX, dy = e.y - mouseY;
                    mouseX = e.x;
                    mouseY = e.y;
                    const auto drag = interact.mouseMove(e.x, e.y);
                    if (drag.dx != 0.0f || drag.dy != 0.0f) {
                        orbit.rotate(drag.dx, drag.dy);
                    } else if (dragPan) {
                        orbit.pan(dx, dy, float(ws.height));
                    }
                } else if (e.type == T::MouseLeave) {
                    interact.mouseLeave();
                } else if (e.type == T::MouseButton) {
                    const bool pressed = e.down && !uiMouse;
                    if (e.button == 0) {
                        interact.leftButton(e.down, uiMouse);
                    } else if (e.button == 1) {
                        dragPan = pressed;
                        interact.setPanning(dragPan);
                    }
                } else if (e.type == T::MouseWheel && !uiMouse) {
                    orbit.zoom(e.y);
                } else if (e.type == T::Key && e.key == eng::platform::Key::F && e.down && !uiKeys) {
                    orbit.reset(host->renderer->fitCamera(scene, aspectOf(ws)));
                } else if (e.type == T::Key && e.key == eng::platform::Key::Space && e.down && !uiKeys) {
                    anim.play(!anim.playing);
                    std::printf("viewer: %s\n", anim.playing ? "play" : "pause"); // plan F5 Task 1 (timeline check)
                    std::fflush(stdout);
                }
            }
            host->renderer->setCamera(orbit.camera());
            if (showUi->getBool()) {
                anim.graphRuns = interact.running();
                eng::viewer::drawPanels(*host->renderer, scene, stats, ui, interact);
                eng::viewer::drawScenePanels(*host->renderer, asset, scene, float(ws.width));
                eng::viewer::drawAnimationPanel(*host->renderer, scene, anim, float(ws.width), float(ws.height));
            }
#if defined(ENG_VIEWER_AUDIO)
            audio.drawMark(); // also without the panels
#endif
            // The animation clock (plan F4 Task 7): with --frames a fixed 1/60 s per frame, else real time.
            if (anim.playing && scene && !repeated) {
                if (opts->frames) {
                    anim.clock = anim.playStart + static_cast<double>(++anim.playedFrames) / 60.0;
                } else {
                    anim.clock += dt;
                }
            }
            host->renderer->setTime(anim.clock);
            // While the graph runs, the renderer refuses layers; they come back when it stops.
            if (!interact.running() && (!anim.layers.empty() || !host->renderer->animationLayers(scene).empty())) {
                if (auto r = host->renderer->setAnimationLayers(scene, anim.layersAtClock()); !r) {
                    std::cerr << "[error] viewer: " << r.error().message << "\n";
                    anim.layers.clear();
                }
            }
            interact.tick(*host->renderer, scene, anim.clock, ws, uiMouse); // plan F16 Task 7: with the camera of this frame
            const bool lastFrame = total > 0 && frame == total - 1;
            const auto shot = std::find_if(opts->script.begin(), opts->script.end(),
                                           [&](const ScriptStep& step) { return step.kind == ScriptStep::Kind::Shot && step.frame == frame; });
            const bool planned = (lastFrame && !opts->screenshot.empty()) || shot != opts->script.end();
            const bool shoot = planned || f12;
            if (shoot) {
                (void)host->renderer->readback(); // a request that no frame answered in time: not this frame
                host->renderer->requestCapture();
            }
            const auto f0 = std::chrono::steady_clock::now();
            if (auto r = host->renderer->renderFrame(); !r) {
                exitCode = r.error().exitCode;
                exitMessage = r.error().message;
                break;
            }
            if (shoot) {
                auto img = host->renderer->readback();
                if (img) {
                    f12 = false;
                    const fs::path out =
                        lastFrame && !opts->screenshot.empty() ? eng::golden::fromUtf8(opts->screenshot)
                        : shot != opts->script.end()
                            ? eng::golden::fromUtf8(shot->value)
                            : fs::path("Saved") / "Screenshots" / (backendName(current) + "-" + timestamp() + ".png");
                    if (!saveImage(out, std::move(*img))) {
                        exitCode = kExitError;
                        break;
                    }
                    screenshotTaken = screenshotTaken || lastFrame;
                } else if (planned) {
                    if (!againUntil) {
                        againUntil = f0 + std::chrono::seconds(10);
                        std::printf("viewer: frame %d had no back buffer: drawn again for the screenshot\n", frame);
                        std::fflush(stdout);
                    }
                    if (std::chrono::steady_clock::now() > *againUntil) {
                        exitCode = kExitError;
                        exitMessage = "no screenshot taken (frame " + std::to_string(frame) + " had no back buffer for 10 s)";
                        break;
                    }
                    again = true;
                } // else F12: the next frame
            }
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - f0).count();
            stats.push(dt * 1000.0f);
            renderedMs += ms;
            ++rendered;
            if (pending) {
                ++pending->frames;
            }
            eng::viewer::publishFrameCount(*host->window, static_cast<uint64_t>(rendered));
            if (!firstShown && scene) { // the first frame with the scene
                firstShown = true;
                std::printf("viewer: first frame presented\n"); // tests/viewer/run_viewer.py waits for it
                std::fflush(stdout);
            }
        }
        if (exitCode == kExitOk && !opts->screenshot.empty() && !screenshotTaken) {
            exitCode = kExitError;
            exitMessage = "no screenshot taken (the last frame was not rendered)";
        }
        const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::printf("viewer: frames rendered %d, %.1f fps over %.2f s (wall clock, %s, %ux%u, vsync %d), "
                    "frame_ms_avg %.3f (CPU record + submit)\n",
                    rendered, wall > 0.0 ? rendered / wall : 0.0, wall, backendName(current).c_str(), size.width, size.height,
                    vsync ? 1 : 0, rendered ? renderedMs / rendered : 0.0);
    }
    if (!host->renderer) { // a failed backend switch: nothing to finish
        std::cerr << "viewer: " << exitMessage << "\n";
        return exitCode;
    }
    if (auto r = host->renderer->finish(); !r && exitCode == kExitOk) {
        exitCode = r.error().exitCode;
        exitMessage = r.error().message;
    }
    std::printf("viewer: validation messages: %u\n", host->renderer->validationErrorCount());
    std::fflush(stdout);
    if (exitCode == kExitOk && host->renderer->validationErrorCount() > 0) {
        exitCode = kExitValidation;
        exitMessage = "validation messages";
    }
    if (exitCode != kExitOk) {
        std::cerr << "viewer: " << exitMessage << "\n";
    }
    return exitCode;
}

} // namespace

int eng::viewer::runViewer(const std::vector<std::string>& args) {
    try {
        return run(args);
    } catch (const std::exception& e) {
        std::cerr << "viewer: error: " << e.what() << "\n";
    } catch (...) {
        std::cerr << "viewer: unknown error\n";
    }
    return kExitError;
}
