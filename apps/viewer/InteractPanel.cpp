#include "InteractPanel.h"

#include <imgui.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

namespace eng::viewer {

namespace {

constexpr float kClickPixels = 4.0f;
constexpr size_t kMaxLines = 100;
// The engine's message for a graph that reached a work cap (plan F16 D9; Runtime::stop). tests/viewer checks it.
constexpr int32_t kLogError = 2;
constexpr std::string_view kStoppedText = "KHR_interactivity: the behaviour graph is stopped: ";

void log(const std::string& what) {
    std::printf("viewer: interact %s\n", what.c_str()); // tests/viewer/run_viewer.py reads these lines
    std::fflush(stdout);
}

// The JSON text of a .gltf, or of the first chunk of a .glb; empty when the file has neither.
std::string gltfJson(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::array<char, 20> head{}; // "glTF", version, length; length and type of the JSON chunk
    in.read(head.data(), head.size());
    if (in.gcount() == std::streamsize(head.size()) && std::memcmp(head.data(), "glTF", 4) == 0) {
        uint32_t length = 0;
        std::memcpy(&length, &head[12], sizeof(length));
        std::error_code ec;
        const uintmax_t size = std::filesystem::file_size(file, ec);
        if (ec || length > size) {
            return {};
        }
        std::string json(length, '\0');
        in.read(json.data(), length);
        return in ? json : std::string();
    }
    in.clear();
    in.seekg(0);
    return {std::istreambuf_iterator<char>(in), {}};
}

// The facade reads a variable by its name but does not list the names. The renderer has validated the graph.
std::vector<std::string> variableNames(const std::filesystem::path& file) {
    std::vector<std::string> names;
    const nlohmann::json doc = nlohmann::json::parse(gltfJson(file), nullptr, false);
    const nlohmann::json::json_pointer extension("/extensions/KHR_interactivity");
    if (doc.is_discarded() || !doc.contains(extension)) {
        return names;
    }
    const nlohmann::json& e = doc.at(extension);
    const size_t graph = static_cast<size_t>(e.value("graph", 0.0)); // 1.0 is an index too
    if (!e.contains("graphs") || !e["graphs"].is_array() || graph >= e["graphs"].size()) {
        return names;
    }
    const nlohmann::json& g = e["graphs"][graph];
    if (!g.contains("variables")) {
        return names;
    }
    for (const nlohmann::json& v : g["variables"]) {
        if (v.contains("name") && v["name"].is_string()) {
            std::string name = v["name"].get<std::string>();
            if (std::find(names.begin(), names.end(), name) == names.end()) { // graphVariable finds the first one
                names.push_back(std::move(name));
            }
        }
    }
    return names;
}

std::string text(const GraphValue& v) {
    switch (v.type) {
    case GraphType::Bool: return v.b ? "true" : "false";
    case GraphType::Int: return std::to_string(v.i);
    case GraphType::Ref: return v.ref == GraphRef{} ? "null" : "ref";
    default: break;
    }
    static constexpr size_t kFloats[] = {1, 2, 3, 4, 4, 9, 16}; // Float..Float4x4
    const size_t n = kFloats[static_cast<size_t>(v.type) - static_cast<size_t>(GraphType::Float)];
    std::string s = n > 1 ? "[" : "";
    for (size_t k = 0; k < n; ++k) {
        s += std::format("{}{:g}", k ? ", " : "", v.f[k]);
    }
    return n > 1 ? s + "]" : s;
}

} // namespace

void Interact::setScene(Renderer& renderer, SceneHandle scene, const std::filesystem::path& file, bool startGraph) {
    *this = Interact();
    if (!renderer.hasInteractivity(scene)) {
        return;
    }
    variables_ = variableNames(file);
    if (startGraph) {
        start(renderer, scene, "start");
    }
}

void Interact::start(Renderer& renderer, SceneHandle scene, const char* action) {
    lines_.clear();
    error_.clear();
    tickError_.clear();
    if (auto r = renderer.startInteractivity(scene); !r) {
        error_ = r.error().message;
        log("error: " + error_);
        return;
    }
    running_ = true;
    log(action);
}

void Interact::stop(Renderer& renderer, SceneHandle scene) {
    renderer.stopInteractivity(scene);
    running_ = false;
    hovered_.reset();
}

Interact::Move Interact::mouseMove(float x, float y) {
    Move m{x - x_, y - y_};
    x_ = x;
    y_ = y;
    inside_ = true;
    if (pressed_ && !dragging_ && std::hypot(x - pressX_, y - pressY_) > kClickPixels) {
        dragging_ = true;
        return {x - pressX_, y - pressY_}; // with the pixels that could still have been a click
    }
    return dragging_ ? m : Move{};
}

void Interact::leftButton(bool down, bool uiMouse) {
    if (down) {
        pressed_ = !uiMouse;
        dragging_ = false;
        pressX_ = x_;
        pressY_ = y_;
        return;
    }
    if (pressed_ && !dragging_) {
        clicks_.push_back({x_, y_});
    }
    pressed_ = dragging_ = false;
}

void Interact::showHovered(std::optional<uint32_t> node) {
    if (node != hovered_) {
        hovered_ = node;
        log("hover " + (node ? std::to_string(*node) : std::string("none")));
    }
}

void Interact::takeLines(Renderer& renderer, SceneHandle scene) {
    std::vector<std::string> fresh;
    std::string stopped;
    for (const GraphLog& l : renderer.takeGraphLog(scene)) {
        if (l.severity == kLogError && l.text.starts_with(kStoppedText)) {
            stopped = l.text;
        }
        fresh.push_back(std::format("log {} {}", l.severity, l.text));
    }
    for (const GraphEvent& e : renderer.takeGraphEvents(scene)) {
        std::string line = "event " + e.id;
        for (const GraphEventArg& a : e.args) {
            line += std::format(" {}={}", a.id, text(a.value));
        }
        fresh.push_back(std::move(line));
    }
    // A graph can write far more lines per tick than anybody can read.
    const size_t skipped = fresh.size() - std::min(fresh.size(), kMaxLines);
    if (skipped > 0) {
        log(std::format("({} more lines)", skipped));
    }
    for (size_t i = skipped; i < fresh.size(); ++i) {
        log(fresh[i]);
        lines_.push_back(std::move(fresh[i]));
        if (lines_.size() > kMaxLines) {
            lines_.pop_front();
        }
        scrollToBottom_ = true;
    }
    if (!stopped.empty()) {
        // It never runs again by itself, so it gives the pose back to the Animation panel. The tab can start it again.
        stop(renderer, scene);
        error_ = std::move(stopped);
        log("stop");
    }
}

void Interact::tick(Renderer& renderer, SceneHandle scene, double clock, platform::Window::Size size, bool uiMouse) {
    if (lastClock_ && clock < *lastClock_) {
        clockOffset_ += *lastClock_ - clock;
    }
    lastClock_ = clock;
    const std::vector<std::array<float, 2>> clicks = std::exchange(clicks_, {});
    if (!running_) {
        return;
    }
    // A drag that leaves the window still sends moves.
    const bool inWindow = inside_ && x_ >= 0.0f && y_ >= 0.0f && x_ < float(size.width) && y_ < float(size.height);
    // The centre of a pixel is at .5. While the camera moves the graph has no pointer.
    if (inWindow && !uiMouse && !dragging_ && !panning_) {
        renderer.setPointer(renderer.pixelRay(x_ + 0.5f, y_ + 0.5f));
    } else {
        renderer.setPointer(std::nullopt);
    }
    for (const auto& [x, y] : clicks) {
        renderer.select(renderer.pixelRay(x + 0.5f, y + 0.5f));
        log(std::format("select ({:g}, {:g})", x, y));
    }
    if (auto r = renderer.tickInteractivity(clock + clockOffset_); !r) {
        if (r.error().message != tickError_) { // not once per frame
            error_ = tickError_ = r.error().message;
            log("error: " + error_);
        }
    } else {
        tickError_.clear();
    }
    showHovered(renderer.hoveredNode(scene));
    takeLines(renderer, scene);
}

void Interact::drawTab(Renderer& renderer, SceneHandle scene, bool (*button)(const char*), float scale, bool keyboard) {
    if (!tabShown_) {
        tabShown_ = true;
        log("tab shown");
    }
    ImGui::BeginDisabled(running_);
    if (button("Start")) {
        start(renderer, scene, "start");
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!running_);
    if (button("Stop")) {
        stop(renderer, scene);
        log("stop");
    }
    ImGui::SameLine();
    if (button("Restart")) {
        stop(renderer, scene);
        start(renderer, scene, "restart");
    }
    ImGui::EndDisabled();
    if (keyboard) {
        ImGui::SameLine();
    }
    if (hovered_) {
        const std::vector<NodeInfo> nodes = renderer.nodes(scene);
        ImGui::Text("over %u %s", *hovered_, *hovered_ < nodes.size() ? nodes[*hovered_].name.c_str() : "");
    } else {
        ImGui::TextUnformatted(running_ ? "over nothing" : "stopped");
    }

    // An event without arguments; a value that the event has gets the initial one of the asset.
    bool send = false;
    if (keyboard) {
        ImGui::BeginDisabled(!running_);
        ImGui::SetNextItemWidth(220.0f);
        send = ImGui::InputTextWithHint("##event", "event id", event_.data(), event_.size(), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        send = button("Send") || send;
        ImGui::EndDisabled();
    }
    if (send && event_[0] != '\0') {
        const std::string id = event_.data();
        if (auto r = renderer.sendGraphEvent(scene, {id, {}}); r) {
            error_.clear();
            log("send " + id);
        } else {
            error_ = r.error().message;
            log("error: " + error_);
        }
    }
    if (!error_.empty()) {
        ImGui::TextWrapped("%s", error_.c_str());
    }

    if (ImGui::BeginChild("variables", ImVec2(0.0f, 80.0f * scale), ImGuiChildFlags_Borders)) {
        ImGuiListClipper clipper; // up to r.Interactivity.MaxVariables
        clipper.Begin(static_cast<int>(variables_.size()));
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                const std::string& name = variables_[static_cast<size_t>(i)];
                const std::optional<GraphValue> v = renderer.graphVariable(scene, name);
                ImGui::TextUnformatted((name + " = " + (v ? text(*v) : "-")).c_str());
            }
        }
        if (variables_.empty()) {
            ImGui::TextUnformatted("no named variables");
        }
    }
    ImGui::EndChild();
    if (ImGui::BeginChild("lines", ImVec2(0.0f, 80.0f * scale), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar)) {
        for (const std::string& line : lines_) {
            ImGui::TextUnformatted(line.c_str());
        }
        if (std::exchange(scrollToBottom_, false)) {
            ImGui::SetScrollHereY(1.0f);
        }
    }
    ImGui::EndChild();
}

} // namespace eng::viewer
