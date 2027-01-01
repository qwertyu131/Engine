#pragma once
// ImGui panels of the viewer (plan F2 Task 6): DeviceCaps table, FPS + frame-time graph, CVar list; plan F5 Task 7: the
// debug UI tabs of the CVar panel (Console, Scalability, Capabilities, Frame); plan F6 Task 9: the Material tab; plan F16
// Task 7: the Interact tab (InteractPanel.h).
#include "TouchLayout.h"

#include <engine/Renderer.h>
#include <engine/Settings.h>
#include <engine/rhi/DeviceCaps.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace eng::viewer {

class Interact; // InteractPanel.h

inline constexpr size_t kFrameHistory = 240;

struct FrameStats {
    std::array<float, kFrameHistory> ms{}; // ring buffer of frame times
    size_t next = 0;
    size_t count = 0;
    void push(float frameMs) {
        ms[next] = frameMs;
        next = (next + 1) % kFrameHistory;
        count = count < kFrameHistory ? count + 1 : kFrameHistory;
    }
    float averageMs() const;
    // Plan F5 Task 7: min / p95 / max over the history (0 when empty).
    float minMs() const;
    float maxMs() const;
    float percentileMs(float p) const;
};

// Plan F5 Task 7: the state of the debug UI tabs (Panels.cpp drawPanels), kept by main.cpp across frames.
struct DebugUi {
    // Console: Enter runs Settings::execute; the input line and every answer line are logged
    // ("viewer: console: <line>", "viewer: console> <answer line>"). Up / Down walk the last 32 inputs.
    std::array<char, 512> input{};
    std::deque<std::string> history; // newest last, at most 32
    int historyPos = -1;             // -1 = the line being typed
    std::deque<std::string> log;     // the last 200 lines shown
    bool scrollToBottom = false;
    bool focusConsole = false;       // F1: select the Console tab and focus its input
    // Scalability: "Save" writes <userDir>/Engine.ini ("viewer: saved <path>"); "Auto detect" sets the request,
    // main.cpp runs Renderer::autoDetectScalability at the top of the next frame and fills lastAutoDetect.
    std::filesystem::path userDir;
    bool autoDetectRequested = false;
    std::string lastAutoDetect;
    std::string lastSave;
    // Capabilities: "used by scene only" (default on) and a text filter; the row count last logged
    // ("viewer: capabilities <n> rows" plus one "viewer: capability ..." line per row when it changes).
    bool usedOnly = true;
    std::array<char, 128> filter{};
    size_t loggedRows = SIZE_MAX;
    // Device panel (plan F7 Task 6): the Backend combo sets the request, main.cpp switches at the top of the next frame;
    // backendError = why the last switch went back to the old backend.
    std::optional<rhi::Backend> requestedBackend;
    std::string backendError;
    // Plan F7 Task 7: the file name main.cpp is loading in the background ("" = none), shown as "Loading <name>".
    std::string loading;
    // Material: what the last frame showed, so each opening is logged once ("viewer: material tab shown",
    // "viewer: variant list open"); tests/viewer/run_viewer.py waits for these lines between its posted clicks.
    bool materialTabShown = false;
    // Frame (plan F8 Task 13): the render size, output size and graph passes last logged; empty while the tab is hidden.
    std::array<uint32_t, 5> frameTabLogged{};
    // Its upscaler section (plan F9 Task 10): the lines last logged, empty while it is closed; the button "Check DLSS" was
    // clicked: the next frame asks for every upscaler.
    std::vector<std::string> upscalerLogged;
    bool checkUpscalers = false;
    bool variantListOpen = false;
    // Audio (plan F17 Task 17): draws the tab. Empty = no tab, so that the other tabs keep their places.
    std::function<void(Renderer&, SceneHandle)> audioTab;
    // Appends one line to the console's log (and stdout with `prefix`).
    void print(const std::string& line);
};

// Draws the panels at fixed positions in the top-left area (the cube stays in the centre).
// CVar edits are applied with CVarSource::Console. Plan F5 Task 7: the CVar panel keeps the r.Viewer.* rows on top,
// then a tab bar: CVars (the other cvars, the default tab), Console, Scalability, Capabilities (of `scene`), Frame;
// plan F6 Task 9: Material (the variant combo of `scene`, logged "viewer: variant <name|default>", a checkbox per
// r.Material.* switch and r.Transmission.Enable, the r.Transmission.Quality slider; Console source); plan F6b Task 5:
// Splats, only for a scene with KHR_gaussian_splatting (r.Splat.Enable, r.Splat.SHDegree, r.Splat.MaxSplats; Console
// source; "<drawn> / <total> splats, <ms> ms CPU").
// Plan F8 Task 13: Frame also has the post effects (r.TAA.Enable, r.Bloom.Quality, r.ScreenPercentage, r.AO.Mode; Console
// source), the render size and the frame graph's passes, barriers and transient textures.
// Plan F9 Task 10: a closed section "upscaler" under the post effects, with r.Upscaler.Mode, r.Upscaler.Quality and the five
// upscalers, each with its state and its provider or the reason why it is off. Only the open section asks for them
// (Renderer::upscalers starts the SDKs of AMD and Intel). DLSS is asked only by its button, or when the mode is DLSS or Auto,
// because NVIDIA's driver then contacts NVIDIA (plan F9, decision D14). Logged when it changes:
// "viewer: upscaler=<kind> render=<w>x<h>", "viewer: upscaler <name> | used | available | off | not checked | <text>" (one of the
// four states) and "viewer: attribution shown: <text>".
// Plan F16 Task 7: Interact, only for a scene with a valid behaviour graph (Renderer::hasInteractivity), so that the other
// tabs keep their places. Plan F17 Task 17: Audio, the last one, only with DebugUi::audioTab.
void drawPanels(Renderer& renderer, SceneHandle scene, const FrameStats& stats, DebugUi& ui, Interact& interact);

// NVIDIA's licence asks an application that uses DLSS for this (docs/upscaler-sdks.md). Shown while DLSS is in use.
inline constexpr const char* kDlssAttribution =
    "NVIDIA DLSS, from the NVIDIA RTX SDKs. NVIDIA and NVIDIA RTX are trademarks of NVIDIA Corporation.";

// Plan F9 Task 10: the row "upscaler" of the capability table of `scene`: the provider and the quality, or why there is none.
FeatureStatus upscalerRow(const Renderer& renderer, SceneHandle scene);

// Plan F3 Task 8: panels of the loaded scene, along the right edge of a `windowWidth` wide window (so the probes of the
// viewer tests, the window centre and the bottom-right corner, stay clear):
//   Asset    source, scenes, draws, and every extension used: loaded, or ignored with the reason;
//   Lights   the scene's punctual lights with an on / off toggle each (Renderer::setLightEnabled), and the quality
//            settings sg.ShadowQuality / sg.LightingQuality (0..4) and r.ReferenceMode / r.ReferenceMode.Punctual
//            (set at CVarSource::Console, as the CVar panel).
void drawScenePanels(Renderer& renderer, AssetHandle asset, SceneHandle scene, float windowWidth);

// Plan F4 Task 7: the play clock and the animation layers of the viewer (main.cpp advances the clock; the Animation
// panel edits this state and the renderer's active set).
struct AnimationState {
    double clock = 0.0;    // seconds; the active set plays at `clock`, a layer at its own time + clock
    bool playing = false;
    // --frames runs: the clock advances a fixed 1/60 s per frame from `playStart` (deterministic screenshots).
    double playStart = 0.0;
    long long playedFrames = 0;
    struct Layer {
        AnimationLayer layer; // layer.time = the layer's start time; the renderer gets layer.time + clock
    };
    std::vector<Layer> layers; // empty = the active set (checkboxes)
    // Plan F16 Task 7: the scene's behaviour graph runs and owns the pose: the active set and the layers are disabled.
    bool graphRuns = false;
    void play(bool on) {
        playing = on;
        playStart = clock;
        playedFrames = 0;
    }
    // The layers at the current clock (Renderer::setAnimationLayers).
    std::vector<AnimationLayer> layersAtClock() const;
};

// Plan F4 Task 7: the Animation panel of a glTF scene with animations, under the Lights panel (right edge):
//   one checkbox per animation (the active set; disabled while layers are on), name and duration;
//   Play / Pause (also the Space key, main.cpp), a time slider from 0 to the largest active duration (scrubbing
//   pauses), the Loop checkbox (r.Animation.Loop) and the current time;
//   Layers: add / remove a layer, its animation, mask roots picked from the node tree (Renderer::nodes), weight, loop.
// Not drawn for a built-in scene or a scene without animations.
void drawAnimationPanel(Renderer& renderer, SceneHandle scene, AnimationState& state, float windowWidth,
                        float windowHeight);

// Plan F11 Task 8: the same contents for a touch screen, in one panel (TouchLayout) with a combo that chooses the section: Asset,
// Scalability, Lights, Animation, Material, Frame, Capabilities, Device, Splats, Interact, and Audio with DebugUi::audioTab (plan F17
// Task 14: apps/android/AudioSection.h). The console and the list of cvars need a keyboard and are left out.
struct TouchTarget { // something to tap that the last frame drew, in pixels
    std::string name;
    float x = 0, y = 0, width = 0, height = 0;
    bool operator==(const TouchTarget&) const = default;
};
struct TouchPanel {
    std::string section = "Asset";
    std::string model;  // the name to show; AssetInfo::source is a copy with a name of its own
    std::string notice; // why the last file could not be opened
    Insets insets;
    float dpiScale = 1.0f;
    std::vector<TouchTarget> targets;
};
// The style of the ImGui context of the renderer that was made last: text of 16 dp, rows of 48 dp. Call it between two frames.
void setTouchStyle(float dpiScale);
// After beginUi(). Draws nothing but "Loading <name>" while the panel is closed.
void drawTouchPanel(Renderer& renderer, AssetHandle asset, SceneHandle scene, const FrameStats& stats, DebugUi& ui, Interact& interact,
                    AnimationState& anim, const TouchLayout& layout, TouchPanel& panel);

} // namespace eng::viewer
