#pragma once
// headless --interact (plan F16 Task 6): a script that ticks the behaviour graph of a scene and moves the pointer. The
// format is documented at the top of main.cpp.
#include <engine/Interactivity.h>
#include <engine/Renderer.h>

#include <array>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace eng::headless {

struct InteractScript {
    using Pixel = std::array<float, 2>;
    struct Pointer {
        std::optional<Pixel> at; // nullopt: the pointer leaves
    };
    struct Select {
        Pixel at{};
    };
    struct Action {
        double t = 0.0;
        std::variant<Pointer, Select, GraphEvent> what;
    };
    struct Expect {
        enum class Kind : uint8_t { Variable, Event, Hovered } kind = Kind::Variable;
        std::string name;                 // variable or event
        std::vector<double> equals;       // Variable: its components; a bool is one of them
        bool boolean = false;             // Variable: `equals` was a JSON bool
        uint64_t count = 0;               // Event
        std::optional<uint32_t> hovered;  // Hovered
        std::string text;                 // the entry, for the message
    };

    double step = 1.0 / 60.0;
    uint32_t ticks = 1; // at 0, step, 2 * step, ...
    std::vector<std::string> variables;
    std::vector<Action> actions; // sorted by t
    std::vector<Expect> expect;
};

// The error names the entry and the rule.
std::expected<InteractScript, std::string> parseInteractScript(std::string_view json);
std::expected<InteractScript, std::string> loadInteractScript(const std::filesystem::path& file);

// Starts the graph of `scene` (the active scene) and runs the script. Events, log lines and the listed variables go to
// `out`, one line each; failed expectations go to `err`. Returns how many failed. gltfCamera >= 0: the camera follows that
// camera of the asset.
Result<uint32_t> runInteractScript(Renderer& renderer, SceneHandle scene, const InteractScript& script, int gltfCamera,
                                   std::ostream& out, std::ostream& err);

} // namespace eng::headless
