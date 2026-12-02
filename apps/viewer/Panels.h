#pragma once
// ImGui panels of the viewer (plan F2 Task 6): DeviceCaps table, FPS + frame-time graph, CVar list.
#include <engine/Renderer.h>
#include <engine/rhi/DeviceCaps.h>

#include <array>
#include <cstddef>
#include <vector>

namespace eng::viewer {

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
};

// Draws the panels at fixed positions in the top-left area (the cube stays in the centre).
// CVar edits are applied with CVarSource::Console.
void drawPanels(const rhi::DeviceCaps& caps, const FrameStats& stats);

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

} // namespace eng::viewer
