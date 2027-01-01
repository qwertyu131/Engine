#pragma once
// The behaviour graph of the viewer's scene (plan F16 Task 7): pointer input, the graph clock, and the Interact tab of the
// CVar panel. main.cpp passes the mouse events in; Panels.cpp draws the tab when the scene has a graph.
#include <engine/Renderer.h>
#include <engine/Window.h>

#include <array>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace eng::viewer {

class Interact {
public:
    // A new scene is shown: reads the names of the graph's variables from `file` and, with `startGraph`, starts the graph
    // ("viewer: interact start").
    void setScene(Renderer& renderer, SceneHandle scene, const std::filesystem::path& file, bool startGraph);

    // Left button and pointer, in client pixels. A press and a release of the left button with at most 4 pixels of movement
    // in between is a click; more is a drag, for the camera.
    struct Move {
        float dx = 0.0f, dy = 0.0f; // how far to orbit
    };
    Move mouseMove(float x, float y);
    void mouseLeave() { inside_ = false; }
    void leftButton(bool down, bool uiMouse);
    void setPanning(bool on) { panning_ = on; }

    // Once per frame after setCamera and before renderFrame. `clock` is the viewer's animation clock. While it stands still
    // the graph is still ticked, so that hover and clicks work. The graph's time cannot go back: after a scrub to an earlier
    // time it goes on from where it was.
    void tick(Renderer& renderer, SceneHandle scene, double clock, platform::Window::Size size, bool uiMouse);

    bool running() const { return running_; }

    // `button` draws a button with this text and says whether it was pressed. `scale`: pixels per dp. Without a keyboard there is no
    // field to send an event, and the state has a line of its own, because the panel of a phone is narrow.
    void drawTab(Renderer& renderer, SceneHandle scene, bool (*button)(const char*), float scale = 1.0f, bool keyboard = true);
    void tabHidden() { tabShown_ = false; }

private:
    void start(Renderer& renderer, SceneHandle scene, const char* action);
    void stop(Renderer& renderer, SceneHandle scene);
    void takeLines(Renderer& renderer, SceneHandle scene);
    void showHovered(std::optional<uint32_t> node);

    bool running_ = false;
    std::vector<std::string> variables_; // names, in the order of the file
    std::deque<std::string> lines_;      // the last 100 events and log lines
    std::array<char, 128> event_{};      // the id to send
    std::string error_;                  // of the last start, send or tick, or why the graph stopped by itself
    std::string tickError_;              // of the last tick; empty when it worked
    std::optional<uint32_t> hovered_;
    bool tabShown_ = false;
    bool scrollToBottom_ = false;

    float x_ = 0.0f, y_ = 0.0f;
    bool inside_ = false;                // the pointer is somewhere over the window
    bool pressed_ = false, dragging_ = false, panning_ = false;
    float pressX_ = 0.0f, pressY_ = 0.0f;
    std::vector<std::array<float, 2>> clicks_; // since the last tick

    std::optional<double> lastClock_;
    double clockOffset_ = 0.0;
};

} // namespace eng::viewer
