#pragma once
// `viewer --compare <backendA>,<backendB>` (plan F8 Task 13): two offscreen renderers in one process draw the same scene at the
// same time with the same camera; one window shows both images and their FLIP value.
#include <engine/LayerSpec.h>
#include <engine/Renderer.h>

#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace eng::viewer {

using BackendPair = std::array<rhi::Backend, 2>;

// "<backendA>,<backendB>" (the same one twice is allowed). Error{2}: not two names, or one that no version of the engine
// knows; Error{3}: a backend that is not in this build.
Result<BackendPair> parseBackendPair(std::string_view pair);

struct CompareOptions {
    BackendPair backends{};
    RendererDesc renderer; // of both, but the backend; `width` x `height` = the size of each image
    std::string scene;
    std::optional<double> time; // as --time, --play, --layer of the viewer, but the clock stands still without `play`
    bool play = false;
    std::vector<LayerSpec> layers;
    std::optional<int> frames;  // render so many, print the FLIP value and end
    std::filesystem::path out;  // --compare-out: one PNG, image A left of image B; ends like `frames` (default 1)
    bool markedInput = false;
    // Called once the renderers have registered their cvars, before the scene loads; false ends the run with exit code 2.
    std::function<bool()> applyCVars;
};

// Returns the exit code of the viewer. Logged: "viewer: compare <A> <B> flip <mean> psnr <dB>" for each compared picture and
// "viewer: compare difference view on | off".
int runCompare(const CompareOptions& options);

} // namespace eng::viewer
