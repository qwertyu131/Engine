// Viewer panels (plan F2 Task 6): DeviceCaps table (every field + backend + adapter + tier), FPS and the
// frame-time graph of the last 240 frames, and the CVar list with editing at CVarSource::Console. Plan F5 Task 7: the
// CVar panel's tab bar (Console, Scalability, Capabilities, Frame), see Panels.h; plan F6 Task 9: the Material tab;
// plan F6b Task 5: the Splats tab; plan F16 Task 7: the Interact tab; plan F9 Task 10: the upscaler section of the Frame tab.
#include "Panels.h"

#include "InteractPanel.h"

#include <engine/CVar.h>

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace eng::viewer {

float FrameStats::averageMs() const {
    if (count == 0) {
        return 0.0f;
    }
    float s = 0.0f;
    for (size_t i = 0; i < count; ++i) {
        s += ms[i];
    }
    return s / static_cast<float>(count);
}

float FrameStats::minMs() const {
    return count == 0 ? 0.0f : *std::min_element(ms.begin(), ms.begin() + static_cast<std::ptrdiff_t>(count));
}

float FrameStats::maxMs() const {
    return count == 0 ? 0.0f : *std::max_element(ms.begin(), ms.begin() + static_cast<std::ptrdiff_t>(count));
}

// Nearest-rank percentile (p in 0..100) of the history.
float FrameStats::percentileMs(float p) const {
    if (count == 0) {
        return 0.0f;
    }
    std::vector<float> v(ms.begin(), ms.begin() + static_cast<std::ptrdiff_t>(count));
    std::sort(v.begin(), v.end());
    const float rank = std::ceil(std::clamp(p, 0.0f, 100.0f) / 100.0f * static_cast<float>(count));
    const size_t i = static_cast<size_t>(std::max(1.0f, rank)) - 1;
    return v[std::min(i, count - 1)];
}

void DebugUi::print(const std::string& line) {
    log.push_back(line);
    while (log.size() > 200) {
        log.pop_front();
    }
    scrollToBottom = true;
}

namespace {

// The touch panel (drawTouchPanel) shows the same contents as the panels of the desktop, with other parts: sizes in dp, rows of
// 48 dp, a label above its slider, one area that scrolls, and nothing that needs a keyboard or a pointer that hovers.
bool g_touch = false;
float g_scale = 1.0f;
std::vector<TouchTarget>* g_targets = nullptr;

float px(float size) { return size * g_scale; }

// What was drawn last is something to tap.
void target(const std::string& name) {
    if (g_touch && g_targets) {
        const ImVec2 lo = ImGui::GetItemRectMin(), size = ImGui::GetItemRectSize();
        g_targets->push_back({name, lo.x, lo.y, size.x, size.y});
    }
}

// The label of a slider or a combo, and its width on the desktop (0: ImGui's).
std::string field(const char* name, float width) {
    if (g_touch) {
        ImGui::TextUnformatted(name);
        ImGui::SetNextItemWidth(-1.0f);
        return std::string("##") + name;
    }
    if (width != 0.0f) {
        ImGui::SetNextItemWidth(width);
    }
    return name;
}

bool sliderInt(const char* name, int* v, int lo, int hi, const char* format, ImGuiSliderFlags flags, float width) {
    const std::string id = field(name, width);
    const bool changed = ImGui::SliderInt(id.c_str(), v, lo, hi, format, flags);
    target(name);
    return changed;
}

bool sliderFloat(const char* name, float* v, float lo, float hi, const char* format) {
    const std::string id = field(name, 0.0f);
    const bool changed = ImGui::SliderFloat(id.c_str(), v, lo, hi, format);
    target(name);
    return changed;
}

bool beginCombo(const char* name, const char* shown, float width) {
    const std::string id = field(name, width);
    const bool open = ImGui::BeginCombo(id.c_str(), shown, g_touch ? ImGuiComboFlags_HeightLargest : ImGuiComboFlags_None);
    if (!open) {
        target(name);
    }
    return open;
}

bool choice(const char* text, bool selected) { // in a combo
    const bool taken = ImGui::Selectable(text, selected, ImGuiSelectableFlags_None, ImVec2(0.0f, g_touch ? ImGui::GetFrameHeight() : 0.0f));
    target(text);
    return taken;
}

bool checkbox(const char* name, bool* on) {
    const bool changed = ImGui::Checkbox(name, on);
    target(name);
    return changed;
}

bool button(const char* name) {
    const bool pressed = ImGui::Button(name);
    target(name);
    return pressed;
}

bool header(const char* name) {
    const bool open = ImGui::CollapsingHeader(name);
    target(name);
    return open;
}

bool smallButton(const char* name) { return g_touch ? button(name) : ImGui::SmallButton(name); }

// The whole panel scrolls on a touch screen, not each table in it.
ImGuiTableFlags scrollY() { return g_touch ? ImGuiTableFlags_None : ImGuiTableFlags_ScrollY; }
float height(float desktop) { return g_touch ? 0.0f : desktop; }

void row(const char* name, const std::string& value) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(name);
    ImGui::TableSetColumnIndex(1);
    // A value wider than the column (long adapter names) is clipped by the table: the full text as a tooltip.
    const bool clipped = ImGui::CalcTextSize(value.c_str()).x > ImGui::GetContentRegionAvail().x;
    ImGui::TextUnformatted(value.c_str());
    if (clipped && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", value.c_str());
    }
}

void capsContents(const rhi::DeviceCaps& caps, DebugUi& ui) {
    // Plan F7 Task 6: the backend in use; another one is switched to at once (r.RHI.PreferredBackend, the backend of the next
    // start, is not written). The table gives up the height, so the panels below keep their place.
    const float top = ImGui::GetCursorPosY();
    if (g_touch) { // the app has chosen it (backendError: why not the first one)
        ImGui::Text("Backend: %s", rhi::toString(caps.backend));
    } else if (ImGui::BeginCombo("Backend", rhi::toString(caps.backend))) {
        for (const rhi::Backend b : Renderer::compiledBackends()) {
            if (ImGui::Selectable(rhi::toString(b), b == caps.backend) && b != caps.backend) {
                ui.requestedBackend = b;
            }
        }
        ImGui::EndCombo();
    }
    if (!ui.backendError.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.4f, 0.35f, 1.0f));
        if (g_touch) {
            ImGui::TextWrapped("%s", ui.backendError.c_str());
        } else {
            ImGui::TextUnformatted(ui.backendError.c_str());
        }
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", ui.backendError.c_str()); // clipped by the panel
        }
    }
    const float used = ImGui::GetCursorPosY() - top;
    // Every DeviceCaps field (rhi::forEachCapsField, the same list as headless --dump-caps), scrollable.
    if (ImGui::BeginTable("caps", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | scrollY(),
                          ImVec2(0.0f, height(150.0f - used)))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        // Field names fixed to their width, the value column takes the rest of the panel (plan F3 Task 1).
        ImGui::TableSetupColumn("field", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();
        rhi::forEachCapsField(caps, [](std::string_view name, const rhi::CapsValue& v) {
            std::string value;
            if (const bool* b = std::get_if<bool>(&v)) {
                value = *b ? "yes" : "no";
            } else if (const int64_t* i = std::get_if<int64_t>(&v)) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), name == "vendorId" ? "0x%04llx" : "%lld", static_cast<long long>(*i));
                value = buf;
            } else if (const std::string* str = std::get_if<std::string>(&v)) {
                value = *str;
            } else {
                value = rhi::toString(std::get<rhi::FormatCaps>(v));
            }
            if (name == "tier") {
                value = "T" + value;
            }
            row(std::string(name).c_str(), value);
        });
        ImGui::EndTable();
    }
}

void capsPanel(const rhi::DeviceCaps& caps, DebugUi& ui) {
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(330.0f, 0.0f), ImGuiCond_Always);
    ImGui::Begin("Device", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
    capsContents(caps, ui);
    ImGui::End();
}

void statsPanel(const FrameStats& stats) {
    ImGui::SetNextWindowPos(ImVec2(10.0f, 200.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(330.0f, 0.0f), ImGuiCond_Always);
    ImGui::Begin("Frame time", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
    const float avg = stats.averageMs();
    ImGui::Text("%.1f fps  %.3f ms (avg of %zu frames)", avg > 0.0f ? 1000.0f / avg : 0.0f, avg, stats.count);
    // Oldest first: the ring starts at `next` once full.
    const int offset = stats.count == kFrameHistory ? static_cast<int>(stats.next) : 0;
    ImGui::PlotLines("##ms", stats.ms.data(), static_cast<int>(stats.count), offset, "frame ms", 0.0f, avg * 3.0f + 0.1f,
                     ImVec2(310.0f, 60.0f));
    ImGui::End();
}

// One editable row per cvar (Console source).
void cvarRows(const std::vector<std::string>& names) {
    static std::map<std::string, std::string> edits; // per-cvar text being typed
    CVarRegistry& reg = CVarRegistry::get();
    for (const std::string& name : names) {
        CVar* c = reg.find(name);
        if (!c) {
            continue;
        }
        ImGui::PushID(name.c_str());
        const CVarValue& v = c->value();
        if (std::holds_alternative<bool>(v)) {
            bool b = c->getBool();
            if (ImGui::Checkbox(name.c_str(), &b)) {
                c->set(b, CVarSource::Console);
            }
        } else if (std::holds_alternative<int32_t>(v)) {
            int i = c->getInt();
            if (ImGui::InputInt(name.c_str(), &i, 1, 10, ImGuiInputTextFlags_EnterReturnsTrue)) {
                c->set(static_cast<int32_t>(i), CVarSource::Console);
            }
        } else if (std::holds_alternative<float>(v)) {
            float f = c->getFloat();
            if (ImGui::InputFloat(name.c_str(), &f, 0.0f, 0.0f, "%.3f", ImGuiInputTextFlags_EnterReturnsTrue)) {
                c->set(f, CVarSource::Console);
            }
        } else {
            std::string& text = edits[name];
            if (text.empty()) {
                text = c->getString();
            }
            char buf[256];
            std::snprintf(buf, sizeof(buf), "%s", text.c_str());
            if (ImGui::InputText(name.c_str(), buf, sizeof(buf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                c->set(std::string(buf), CVarSource::Console);
                text.clear();
            } else {
                text = buf;
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s\nsource: %s", std::string(c->help()).c_str(),
                              std::string(cvarSourceName(c->source())).c_str());
        }
        ImGui::PopID();
    }
}

// Plan F5 Task 7, Console tab: the output log (last 200 lines) and the input line; Enter runs Settings::execute.
int consoleHistory(ImGuiInputTextCallbackData* data) {
    DebugUi& ui = *static_cast<DebugUi*>(data->UserData);
    if (data->EventFlag != ImGuiInputTextFlags_CallbackHistory || ui.history.empty()) {
        return 0;
    }
    const int n = static_cast<int>(ui.history.size());
    if (data->EventKey == ImGuiKey_UpArrow) {
        ui.historyPos = ui.historyPos < 0 ? n - 1 : std::max(0, ui.historyPos - 1);
    } else if (data->EventKey == ImGuiKey_DownArrow) {
        ui.historyPos = ui.historyPos < 0 || ui.historyPos + 1 >= n ? -1 : ui.historyPos + 1;
    }
    data->DeleteChars(0, data->BufTextLen);
    if (ui.historyPos >= 0) {
        data->InsertChars(0, ui.history[static_cast<size_t>(ui.historyPos)].c_str());
    }
    return 0;
}

void consoleTab(DebugUi& ui) {
    const float inputHeight = ImGui::GetFrameHeightWithSpacing();
    ImGui::BeginChild("log", ImVec2(0.0f, 220.0f - inputHeight), ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_HorizontalScrollbar);
    for (const std::string& l : ui.log) {
        ImGui::TextUnformatted(l.c_str());
    }
    if (ui.scrollToBottom) {
        ImGui::SetScrollHereY(1.0f);
        ui.scrollToBottom = false;
    }
    ImGui::EndChild();
    if (ui.focusConsole) {
        ImGui::SetKeyboardFocusHere();
        ui.focusConsole = false;
    }
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##console", ui.input.data(), ui.input.size(),
                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory, consoleHistory,
                         &ui)) {
        const std::string line = ui.input.data();
        ui.input[0] = '\0';
        ui.historyPos = -1;
        if (!line.empty()) {
            if (ui.history.empty() || ui.history.back() != line) {
                ui.history.push_back(line);
                while (ui.history.size() > 32) {
                    ui.history.pop_front();
                }
            }
            std::printf("viewer: console: %s\n", line.c_str());
            ui.print("> " + line);
            const std::string answer = Settings().execute(line);
            size_t pos = 0;
            while (pos < answer.size()) {
                const size_t nl = std::min(answer.find('\n', pos), answer.size());
                const std::string out = answer.substr(pos, nl - pos);
                std::printf("viewer: console> %s\n", out.c_str());
                ui.print(out);
                pos = nl + 1;
            }
            std::fflush(stdout);
        }
        ImGui::SetKeyboardFocusHere(-1); // keep typing after Enter
    }
}

// Plan F5 Task 7, Scalability tab: one 0..4 slider per group and "All" (Console), Auto detect, Save, pending restart.
void scalabilityTab(DebugUi& ui) {
    Settings settings;
    static const char* const kLevels[] = {"Low", "Medium", "High", "Epic", "Cinematic"};
    int common = -1;
    for (int g = 0; g < kScalabilityGroupCount; ++g) {
        const auto group = static_cast<ScalabilityGroup>(g);
        const std::string name(scalabilityGroupName(group));
        int level = settings.scalability(group);
        common = g == 0 ? level : (common == level ? common : -2);
        // 150: the group names stay readable in the 330-wide panel
        if (sliderInt(name.c_str(), &level, 0, 4, kLevels[std::clamp(level, 0, 4)], ImGuiSliderFlags_AlwaysClamp, 150.0f)) {
            if (settings.setScalability(group, level, CVarSource::Console)) {
                std::printf("viewer: sg %s=%d\n", name.c_str(), level);
                std::fflush(stdout);
            }
        }
    }
    int all = std::max(common, 0);
    if (sliderInt("All", &all, 0, 4, common < 0 ? "(mixed)" : kLevels[std::clamp(all, 0, 4)], ImGuiSliderFlags_AlwaysClamp, 150.0f)) {
        settings.setAllScalability(all, CVarSource::Console);
        std::printf("viewer: sg All=%d\n", all);
        std::fflush(stdout);
    }
    if (button("Auto detect")) {
        ui.autoDetectRequested = true;
    }
    ImGui::SameLine();
    if (button("Save")) {
        const std::filesystem::path file = (ui.userDir / "Engine.ini").lexically_normal();
        if (auto r = settings.saveUserConfig(ui.userDir); r) {
            ui.lastSave = "saved " + std::string(reinterpret_cast<const char*>(file.u8string().c_str()));
            std::printf("viewer: saved %s\n", reinterpret_cast<const char*>(file.u8string().c_str()));
        } else {
            ui.lastSave = "save failed: " + r.error().message;
            std::printf("[error] viewer: save failed: %s\n", r.error().message.c_str());
        }
        std::fflush(stdout);
    }
    if (!ui.lastAutoDetect.empty()) {
        ImGui::TextWrapped("auto detect: %s", ui.lastAutoDetect.c_str());
    }
    if (!ui.lastSave.empty()) {
        ImGui::TextWrapped("%s", ui.lastSave.c_str());
    }
    const std::vector<std::string> pending = settings.pendingRestart();
    if (!pending.empty()) {
        ImGui::SeparatorText("restart to apply");
        for (const std::string& p : pending) {
            ImGui::BulletText("%s", p.c_str());
        }
    }
}

// Plan F5 Task 7, Capabilities tab: Renderer::capabilityTable(scene) as feature | state | detail | cvar.
void capabilitiesTab(Renderer& renderer, SceneHandle scene, DebugUi& ui) {
    const std::vector<FeatureStatus> rows = renderer.capabilityTable(scene);
    const auto stateName = [](FeatureState s) {
        return s == FeatureState::On ? "ON" : s == FeatureState::Fallback ? "FALLBACK" : "OFF";
    };
    if (rows.size() != ui.loggedRows) {
        ui.loggedRows = rows.size();
        std::printf("viewer: capabilities %zu rows\n", rows.size());
        for (const FeatureStatus& f : rows) {
            std::printf("viewer: capability %s | %s | %s | %s\n", f.feature.c_str(), stateName(f.state),
                        f.detail.c_str(), f.cvar.c_str());
        }
        std::fflush(stdout);
    }
    const auto colourOf = [](FeatureState s) {
        return s == FeatureState::On         ? ImVec4(0.30f, 0.85f, 0.35f, 1.0f)
               : s == FeatureState::Fallback ? ImVec4(1.00f, 0.70f, 0.15f, 1.0f)
                                             : ImVec4(1.00f, 0.30f, 0.30f, 1.0f);
    };
    checkbox("used by scene only", &ui.usedOnly);
    if (g_touch) { // no room for four columns
        for (const FeatureStatus& f : rows) {
            if (!ui.usedOnly || f.used) {
                ImGui::Separator();
                ImGui::TextColored(colourOf(f.state), "%s", stateName(f.state));
                ImGui::SameLine();
                ImGui::TextWrapped("%s", f.feature.c_str());
                if (!f.detail.empty()) {
                    ImGui::TextWrapped("%s", f.detail.c_str());
                }
            }
        }
        return;
    }
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##filter", "filter", ui.filter.data(), ui.filter.size());
    const auto lower = [](std::string v) {
        for (char& c : v) {
            c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        }
        return v;
    };
    const std::string needle = lower(ui.filter.data());
    if (ImGui::BeginTable("captable", 4,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX |
                              ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                          ImVec2(0.0f, 260.0f))) {
        ImGui::TableSetupScrollFreeze(1, 1);
        ImGui::TableSetupColumn("feature", ImGuiTableColumnFlags_WidthFixed, 150.0f);
        ImGui::TableSetupColumn("state", ImGuiTableColumnFlags_WidthFixed, 64.0f);
        ImGui::TableSetupColumn("detail", ImGuiTableColumnFlags_WidthFixed, 260.0f);
        ImGui::TableSetupColumn("cvar", ImGuiTableColumnFlags_WidthFixed, 160.0f);
        ImGui::TableHeadersRow();
        size_t shown = 0;
        for (const FeatureStatus& f : rows) {
            if (ui.usedOnly && !f.used) {
                continue;
            }
            if (!needle.empty() && lower(f.feature + " " + f.detail + " " + f.cvar).find(needle) == std::string::npos) {
                continue;
            }
            ++shown;
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(f.feature.c_str());
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", f.feature.c_str());
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::TextColored(colourOf(f.state), "%s", stateName(f.state));
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(f.detail.c_str());
            if (!f.detail.empty() && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", f.detail.c_str());
            }
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(f.cvar.c_str());
        }
        ImGui::EndTable();
        if (shown == 0 && ui.usedOnly) {
            ImGui::TextWrapped("no row used by this scene (a built-in scene lists device rows: clear the checkbox)");
        }
    }
}

void cvarTooltip(const CVar& c) {
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s\nsource: %s", std::string(c.help()).c_str(), std::string(cvarSourceName(c.source())).c_str());
    }
}

// A text cvar with a fixed set of values, changed at CVarSource::Console.
void cvarCombo(const char* name, std::initializer_list<const char*> values) {
    CVar* const c = CVarRegistry::get().find(name);
    if (c == nullptr) {
        return;
    }
    const std::string now = c->getString();
    if (beginCombo(name, now.c_str(), 150.0f)) {
        for (const char* v : values) {
            if (choice(v, now == v) && now != v) {
                c->set(std::string(v), CVarSource::Console);
            }
        }
        ImGui::EndCombo();
    } else {
        cvarTooltip(*c);
    }
}

// Plan F8 Task 13: the post effects with their current cvar values, changed at CVarSource::Console.
void postEffects() {
    CVarRegistry& reg = CVarRegistry::get();
    if (CVar* c = reg.find("r.TAA.Enable")) {
        bool on = c->getBool();
        if (checkbox("r.TAA.Enable", &on)) {
            c->set(on, CVarSource::Console);
        }
        cvarTooltip(*c);
    }
    const auto slider = [&](const char* name, int lo, int hi) {
        if (CVar* c = reg.find(name)) {
            int v = c->getInt();
            if (sliderInt(name, &v, lo, hi, "%d", ImGuiSliderFlags_AlwaysClamp, 150.0f)) {
                c->set(static_cast<int32_t>(v), CVarSource::Console);
            }
            cvarTooltip(*c);
        }
    };
    slider("r.Bloom.Quality", 0, 3);
    slider("r.ScreenPercentage", 25, 200);
    cvarCombo("r.AO.Mode", {"Material", "SSAO"});
}

// Plan F9 Task 10: the upscalers of this device, see Panels.h drawPanels.
void upscalerSection(const Renderer& renderer, SceneHandle scene, DebugUi& ui) {
    if (!header("upscaler")) {
        ui.upscalerLogged.clear();
        return;
    }
    cvarCombo("r.Upscaler.Mode", {"None", "FSR1", "FSR", "DLSS", "XeSS", "MetalFX", "Auto"});
    cvarCombo("r.Upscaler.Quality", {"UltraPerformance", "Performance", "Balanced", "Quality", "UltraQuality", "Native"});

    const std::vector<UpscalerInfo> all = renderer.upscalers(std::exchange(ui.checkUpscalers, false));
    const eng::FrameStats f = renderer.frameStats();
    const auto used = std::find_if(all.begin(), all.end(), [](const UpscalerInfo& u) { return u.active; });
    const std::string size = std::to_string(f.renderWidth) + "x" + std::to_string(f.renderHeight);
    std::vector<std::string> lines{"viewer: upscaler=" + (used == all.end() ? "None" : used->name) + " render=" + size};

    if (used != all.end()) {
        ImGui::TextWrapped("in use: %s, render size %s", used->provider.c_str(), size.c_str());
    } else if (const FeatureStatus row = upscalerRow(renderer, scene); row.state == FeatureState::On) {
        ImGui::TextUnformatted("not in use: a built-in scene has no upscaler");
    } else {
        ImGui::TextWrapped("not in use: %s", row.detail.c_str());
    }
    bool dlssUnknown = false;
    if (ImGui::BeginTable("upscalers", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("state", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("why", ImGuiTableColumnFlags_WidthStretch);
        for (const UpscalerInfo& u : all) {
            const char* const state = u.active ? "used" : u.available ? "available" : u.checked ? "off" : "not checked";
            const std::string& text = u.available ? u.provider : u.checked ? u.reason : std::string();
            dlssUnknown = dlssUnknown || !u.checked;
            lines.push_back("viewer: upscaler " + u.name + " | " + state + " | " + text);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(u.name.c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(state);
            ImGui::TableSetColumnIndex(2);
            if (g_touch) {
                ImGui::TextWrapped("%s", text.c_str());
                continue;
            }
            ImGui::TextUnformatted(text.c_str()); // clipped by the column
            if (!text.empty() && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", text.c_str());
            }
        }
        ImGui::EndTable();
    }
    if (dlssUnknown) {
        ui.checkUpscalers = button("Check DLSS");
        ImGui::SameLine();
        ImGui::TextWrapped("NVIDIA's driver then contacts NVIDIA, as it does with the mode DLSS or Auto.");
    }
    if (used != all.end() && used->name == "DLSS") {
        ImGui::TextWrapped("%s", kDlssAttribution);
        lines.push_back(std::string("viewer: attribution shown: ") + kDlssAttribution);
    }
    for (const std::string& line : lines) {
        if (std::find(ui.upscalerLogged.begin(), ui.upscalerLogged.end(), line) == ui.upscalerLogged.end()) {
            std::printf("%s\n", line.c_str());
        }
    }
    if (lines != ui.upscalerLogged) {
        std::fflush(stdout);
        ui.upscalerLogged = std::move(lines);
    }
}

// Plan F5 Task 7, Frame tab: the frame-time graph with min / avg / p95 / max, and the last renderFrame's FrameStats. Plan F8
// Task 13: the post effects above them, the render size and the frame graph's numbers. It scrolls where the window is too low.
void frameTab(const Renderer& renderer, SceneHandle scene, const FrameStats& stats, DebugUi& ui) {
    const eng::FrameStats f = renderer.frameStats();
    const ImVec2 output = ImGui::GetIO().DisplaySize;
    const std::array<uint32_t, 5> shown{f.renderWidth, f.renderHeight, static_cast<uint32_t>(output.x),
                                        static_cast<uint32_t>(output.y), f.graphPasses};
    if (shown != ui.frameTabLogged) {
        ui.frameTabLogged = shown;
        std::printf("viewer: frame tab render %ux%u of %ux%u, graph %u passes, %u barriers, %u transient textures, %u culled\n",
                    shown[0], shown[1], shown[2], shown[3], f.graphPasses, f.graphBarriers, f.graphTransients, f.graphCulled);
        std::fflush(stdout);
    }
    if (!g_touch) {
        const float room = output.y - ImGui::GetCursorScreenPos().y - 18.0f;
        ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, std::max(120.0f, room)));
        ImGui::BeginChild("frame", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AutoResizeY);
    }
    postEffects();
    upscalerSection(renderer, scene, ui);
    ImGui::Text("render size %u x %u of %u x %u", shown[0], shown[1], shown[2], shown[3]);
    ImGui::Text("graph: %u passes (%u culled), %u barriers", f.graphPasses, f.graphCulled, f.graphBarriers);
    ImGui::Text("%u transient textures", f.graphTransients);
    ImGui::SeparatorText("frame time");
    const float avg = stats.averageMs();
    ImGui::Text("min %.3f  avg %.3f  p95 %.3f  max %.3f ms", stats.minMs(), avg, stats.percentileMs(95.0f),
                stats.maxMs());
    ImGui::Text("over %zu frames (%.1f fps)", stats.count, avg > 0.0f ? 1000.0f / avg : 0.0f);
    const int offset = stats.count == kFrameHistory ? static_cast<int>(stats.next) : 0;
    ImGui::PlotLines("##frame", stats.ms.data(), static_cast<int>(stats.count), offset, "frame ms", 0.0f,
                     stats.maxMs() * 1.1f + 0.1f, ImVec2(-1.0f, px(80.0f)));
    ImGui::SeparatorText("last frame");
    ImGui::Text("draws %u (shadow draws %u)", f.drawCalls, f.shadowDraws);
    ImGui::Text("shadow tiles %u: drawn %u, cached %u", f.shadowTiles, f.shadowTilesDrawn,
                f.shadowTiles - std::min(f.shadowTiles, f.shadowTilesDrawn));
    ImGui::Text("CPU record %.3f ms, GPU wait %.3f ms", f.cpuRecordMs, f.gpuWaitMs);
    ImGui::Text("animation CPU %.3f ms", f.animationCpuMs);
    ImGui::Text("pipelines %u, scene rebuilds %u", f.pipelineCount, f.sceneRebuilds);
    if (!g_touch) {
        ImGui::EndChild();
    }
}

// Plan F6 Task 9, Material tab: the KHR_materials_variants combo of `scene` (Renderer::setMaterialVariant; the change
// takes effect at the next renderFrame through the rebuild path), one checkbox per r.Material.* switch and
// r.Transmission.Enable, and the r.Transmission.Quality slider (all at CVarSource::Console, as the Console tab; the
// viewer's cvar listener logs each change "[info] cvar <name> = <value> (Console)").
// Opening the tab and the combo's list is logged too (DebugUi::materialTabShown / variantListOpen).
void materialTab(Renderer& renderer, SceneHandle scene, DebugUi& ui) {
    if (!ui.materialTabShown) {
        ui.materialTabShown = true;
        std::printf("viewer: material tab shown\n");
        std::fflush(stdout);
    }
    bool listOpen = false;
    const std::vector<std::string> variants = renderer.materialVariants(scene);
    const int active = renderer.materialVariant(scene);
    const auto label = [&](int v) { return v < 0 ? std::string("default") : variants[static_cast<size_t>(v)]; };
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::BeginDisabled(variants.empty());
    const bool variantOpen = ImGui::BeginCombo("##variant", variants.empty() ? "no variants" : label(active).c_str(),
                                               g_touch ? ImGuiComboFlags_HeightLargest : ImGuiComboFlags_None);
    if (!variantOpen) {
        target("variant");
    }
    if (variantOpen) {
        // ImGui hides an auto-sized popup in its first frame, so the list takes clicks from the second one on.
        listOpen = !ImGui::IsWindowAppearing();
        if (listOpen && !ui.variantListOpen) {
            std::printf("viewer: variant list open\n");
            std::fflush(stdout);
        }
        for (int v = -1; v < static_cast<int>(variants.size()); ++v) {
            const std::string name = label(v);
            if (choice(name.c_str(), v == active) && v != active) {
                if (auto r = renderer.setMaterialVariant(scene, v); r) {
                    std::printf("viewer: variant %s\n", name.c_str());
                } else {
                    std::printf("[error] viewer: variant %s: %s\n", name.c_str(), r.error().message.c_str());
                }
                std::fflush(stdout);
            }
        }
        ImGui::EndCombo();
    }
    ui.variantListOpen = listOpen;
    ImGui::EndDisabled();
    static constexpr const char* kSwitches[] = {
        "r.Material.Clearcoat", "r.Material.Sheen", "r.Material.Specular", "r.Material.Iridescence",
        "r.Material.Anisotropy", "r.Material.Retroreflection", "r.Material.Ior", "r.Material.EmissiveStrength",
        "r.Material.Unlit", "r.Material.Volume", "r.Material.Dispersion", "r.Material.DiffuseTransmission",
        "r.Transmission.Enable"};
    CVarRegistry& reg = CVarRegistry::get();
    for (size_t i = 0; i < std::size(kSwitches); ++i) {
        const std::string_view name = kSwitches[i];
        CVar* c = reg.find(name);
        if (c == nullptr) {
            continue;
        }
        bool on = c->getBool();
        // Two columns: the label without its "r.Material." / "r.Transmission." prefix.
        const std::string_view shortName = name.substr(name.find('.', 2) + 1);
        if (i % 2 == 1 && !g_touch) {
            ImGui::SameLine(160.0f);
        }
        const std::string id = std::string(shortName == "Enable" ? "Transmission" : shortName) + "##" + std::string(name);
        if (checkbox(id.c_str(), &on)) {
            (void)reg.set(name, on ? "1" : "0", CVarSource::Console);
        }
    }
    if (CVar* q = reg.find("r.Transmission.Quality")) {
        int level = q->getInt();
        if (sliderInt("r.Transmission.Quality", &level, 0, 3, "%d", ImGuiSliderFlags_AlwaysClamp, 150.0f)) {
            (void)reg.set("r.Transmission.Quality", std::to_string(level), CVarSource::Console);
        }
    }
}

// Plan F6b Task 5, Splats tab (only for a scene with KHR_gaussian_splatting): r.Splat.Enable, r.Splat.SHDegree and
// r.Splat.MaxSplats at CVarSource::Console, and what the last frame drew.
void splatsTab(const Renderer& renderer, const SceneInfo& info) {
    CVarRegistry& reg = CVarRegistry::get();
    if (CVar* c = reg.find("r.Splat.Enable")) {
        bool on = c->getBool();
        if (checkbox("r.Splat.Enable", &on)) {
            (void)reg.set("r.Splat.Enable", on ? "1" : "0", CVarSource::Console);
        }
    }
    const auto slider = [&](const char* name, int lo, int hi, ImGuiSliderFlags flags) {
        CVar* c = reg.find(name);
        if (c == nullptr) {
            return;
        }
        int v = c->getInt();
        if (sliderInt(name, &v, lo, hi, "%d", flags | ImGuiSliderFlags_AlwaysClamp, 150.0f)) {
            (void)reg.set(name, std::to_string(v), CVarSource::Console);
        }
    };
    slider("r.Splat.SHDegree", 0, 3, ImGuiSliderFlags_None);
    slider("r.Splat.MaxSplats", 1, 4194304, ImGuiSliderFlags_Logarithmic);
    const eng::FrameStats f = renderer.frameStats();
    ImGui::Text("%u / %llu splats, %.3f ms CPU", f.splatsDrawn, static_cast<unsigned long long>(info.splatCount),
                f.splatCpuMs);
}

void cvarPanel(Renderer& renderer, SceneHandle scene, const FrameStats& stats, DebugUi& ui, Interact& interact) {
    ImGui::SetNextWindowPos(ImVec2(10.0f, 320.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(330.0f, 0.0f), ImGuiCond_Always);
    ImGui::Begin("CVars", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
    std::vector<std::string> viewerNames, otherNames;
    CVarRegistry::get().forEach([&](const CVar& c) {
        (c.name().rfind("r.Viewer.", 0) == 0 ? viewerNames : otherNames).emplace_back(c.name());
    });
    // The viewer's own r.Viewer.* cvars first, above the tab bar (r.Viewer.ShowUI turns this panel off; it stays at a
    // fixed place, the ctest viewer.click clicks it), then the tabs; the CVars tab (the default) lists every other cvar
    // in name order.
    cvarRows(viewerNames);
    if (ImGui::BeginTabBar("debug", ImGuiTabBarFlags_FittingPolicyShrink)) {
        if (ImGui::BeginTabItem("CVars")) {
            cvarRows(otherNames);
            ImGui::EndTabItem();
        }
        // F1 (main.cpp) selects the Console tab; its input takes the focus once the tab is drawn.
        if (ImGui::BeginTabItem("Console", nullptr, ui.focusConsole ? ImGuiTabItemFlags_SetSelected : 0)) {
            consoleTab(ui);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Scalability")) {
            scalabilityTab(ui);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Capabilities")) {
            capabilitiesTab(renderer, scene, ui);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Frame")) {
            frameTab(renderer, scene, stats, ui);
            ImGui::EndTabItem();
        } else {
            ui.frameTabLogged = {};
            ui.upscalerLogged.clear();
        }
        if (ImGui::BeginTabItem("Material")) {
            materialTab(renderer, scene, ui);
            ImGui::EndTabItem();
        } else {
            ui.materialTabShown = false;
            ui.variantListOpen = false;
        }
        const SceneInfo info = renderer.sceneInfo(scene);
        if (info.splatPrimitives > 0 && ImGui::BeginTabItem("Splats")) {
            splatsTab(renderer, info);
            ImGui::EndTabItem();
        }
        if (renderer.hasInteractivity(scene) && ImGui::BeginTabItem("Interact")) {
            interact.drawTab(renderer, scene, button);
            ImGui::EndTabItem();
        } else {
            interact.tabHidden();
        }
        if (ui.audioTab && ImGui::BeginTabItem("Audio")) {
            ui.audioTab(renderer, scene);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

void assetContents(const Renderer& renderer, AssetHandle asset, SceneHandle scene) {
    const AssetInfo* info = renderer.assetInfo(asset);
    if (!info) {
        ImGui::TextUnformatted("(no asset)");
        return;
    }
    if (!g_touch) { // there it is a copy whose name says nothing; TouchPanel::model has the name
        ImGui::TextWrapped("%s", info->source.c_str());
    }
    if (!info->builtin) {
        const SceneInfo si = renderer.sceneInfo(scene);
        ImGui::Text("scenes %u (default %d), draws %u", info->sceneCount, info->defaultScene, si.drawCount);
        // Plan F4 Task 7: SceneInfo::features (state + detail). Plan F5 Task 3: the resolver lists every row the scene
        // uses (about 20 for a glTF scene), so they scroll in a fixed-height child; the extension table stays in view.
        if (!g_touch) { // the section Capabilities has them
            ImGui::BeginChild("features", ImVec2(0.0f, 60.0f), ImGuiChildFlags_Borders);
            for (const FeatureStatus& f : si.features) {
                const char* state = f.state == FeatureState::On ? "ON" : f.state == FeatureState::Fallback ? "FALLBACK" : "OFF";
                ImGui::TextWrapped("%s: %s (%s)", f.feature.c_str(), state, f.detail.c_str());
            }
            ImGui::EndChild();
        }
    }
    if (info->extensions.empty()) {
        ImGui::TextUnformatted("extensions used: none");
    } else if (g_touch) {
        for (const ExtensionStatus& e : info->extensions) {
            ImGui::Separator();
            ImGui::TextWrapped("%s: %s%s%s", e.name.c_str(), e.loaded ? "loaded" : "ignored", e.note.empty() ? "" : ", ", e.note.c_str());
        }
    } else if (ImGui::BeginTable("ext", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                                 ImVec2(0.0f, 150.0f))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("extension", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("status", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("why", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();
        for (const ExtensionStatus& e : info->extensions) { // plan F3 Task 8
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(e.name.c_str());
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", e.name.c_str());
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(e.loaded ? "loaded" : "ignored");
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(e.note.c_str());
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", e.note.c_str());
            }
        }
        ImGui::EndTable();
    }
}

void assetPanel(const Renderer& renderer, AssetHandle asset, SceneHandle scene, float x) {
    ImGui::SetNextWindowPos(ImVec2(x, 10.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(330.0f, 240.0f), ImGuiCond_Always);
    ImGui::Begin("Asset", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
    assetContents(renderer, asset, scene);
    ImGui::End();
}

void cvarSlider(const char* name, int lo, int hi) {
    CVar* c = CVarRegistry::get().find(name);
    if (!c) {
        return;
    }
    int v = c->getInt();
    if (sliderInt(name, &v, lo, hi, "%d", ImGuiSliderFlags_None, 0.0f)) {
        c->set(static_cast<int32_t>(v), CVarSource::Console);
    }
}

void cvarCheckbox(const char* name) {
    CVar* c = CVarRegistry::get().find(name);
    if (!c) {
        return;
    }
    bool b = c->getBool();
    if (checkbox(name, &b)) {
        c->set(b, CVarSource::Console);
    }
}

void lightsContents(Renderer& renderer, SceneHandle scene) {
    cvarSlider("sg.ShadowQuality", 0, 4);
    cvarSlider("sg.LightingQuality", 0, 4);
    cvarCheckbox("r.ReferenceMode");
    cvarCheckbox("r.ReferenceMode.Punctual");
    ImGui::Separator();
    const std::vector<LightInfo> lights = renderer.lights(scene);
    if (lights.empty()) {
        ImGui::TextUnformatted("no punctual lights");
    }
    for (uint32_t i = 0; i < lights.size(); ++i) {
        const LightInfo& l = lights[i];
        const char* type = l.type == LightType::Directional ? "directional" : l.type == LightType::Spot ? "spot" : "point";
        char label[160];
        std::snprintf(label, sizeof(label), "%u %s (%s, %.3g)%s##light%u", i, l.name.empty() ? "light" : l.name.c_str(),
                      type, l.intensity, l.fromAsset ? "" : " [added]", i);
        bool on = l.enabled;
        if (checkbox(label, &on)) {
            renderer.setLightEnabled(scene, i, on);
        }
    }
}

void lightsPanel(Renderer& renderer, SceneHandle scene, float x) {
    ImGui::SetNextWindowPos(ImVec2(x, 260.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(330.0f, 220.0f), ImGuiCond_Always);
    ImGui::Begin("Lights", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
    lightsContents(renderer, scene);
    ImGui::End();
}

} // namespace

FeatureStatus upscalerRow(const Renderer& renderer, SceneHandle scene) {
    for (FeatureStatus& f : renderer.capabilityTable(scene)) {
        if (f.feature == "upscaler") {
            return std::move(f);
        }
    }
    return {};
}

std::vector<AnimationLayer> AnimationState::layersAtClock() const {
    std::vector<AnimationLayer> out;
    out.reserve(layers.size());
    for (const Layer& l : layers) {
        out.push_back(l.layer);
        out.back().time = l.layer.time + clock;
    }
    return out;
}

namespace {

void animationContents(Renderer& renderer, SceneHandle scene, AnimationState& state, const std::vector<AnimationInfo>& anims) {
    // Transport: Play / Pause, time slider (scrubbing pauses), Loop, current time.
    if (button(state.playing ? "Pause" : "Play")) {
        state.play(!state.playing);
        std::printf("viewer: %s\n", state.playing ? "play" : "pause"); // plan F5 Task 1
        std::fflush(stdout);
    }
    ImGui::SameLine();
    cvarCheckbox("r.Animation.Loop");
    std::vector<uint32_t> active = renderer.activeAnimations(scene);
    double longest = 0.0;
    if (state.layers.empty()) {
        for (const uint32_t a : active) {
            longest = std::max(longest, a < anims.size() ? anims[a].duration : 0.0);
        }
    } else {
        for (const AnimationState::Layer& l : state.layers) {
            if (l.layer.animation < anims.size()) {
                longest = std::max(longest, anims[l.layer.animation].duration);
            }
        }
    }
    float t = static_cast<float>(state.clock);
    if (sliderFloat("time", &t, 0.0f, static_cast<float>(std::max(longest, 0.001)), "%.3f s")) {
        state.clock = t;
        state.play(false);
        // Plan F5 Task 1: the exact clock (the slider shows 3 decimals; %.9g round-trips the float) so a test can
        // render the same time with --time.
        std::printf("viewer: scrub t=%.9g\n", state.clock);
        std::fflush(stdout);
    }
    ImGui::Text("t = %.3f s%s", state.clock, state.playing ? " (playing)" : "");
    // The active set (disabled while layers are on).
    ImGui::SeparatorText("Animations");
    if (state.graphRuns) {
        ImGui::TextWrapped("The behaviour graph plays the animations (Interact tab).");
    }
    ImGui::BeginDisabled(!state.layers.empty() || state.graphRuns);
    for (uint32_t i = 0; i < anims.size(); ++i) {
        bool on = std::find(active.begin(), active.end(), i) != active.end();
        char label[160];
        std::snprintf(label, sizeof(label), "%u %s (%.2f s)##anim%u", i,
                      anims[i].name.empty() ? "animation" : anims[i].name.c_str(), anims[i].duration, i);
        if (checkbox(label, &on)) {
            std::vector<uint32_t> next;
            for (uint32_t k = 0; k < anims.size(); ++k) { // index order, as the default set
                const bool want = k == i ? on : std::find(active.begin(), active.end(), k) != active.end();
                if (want) {
                    next.push_back(k);
                }
            }
            (void)renderer.setActiveAnimations(scene, next);
            active = next;
        }
    }
    ImGui::EndDisabled();
    // Layers (plan F4 Task 7 Part A): applied bottom first; while any exists they replace the active set.
    ImGui::SeparatorText("Layers");
    ImGui::BeginDisabled(state.graphRuns);
    const std::vector<NodeInfo> nodes = renderer.nodes(scene);
    int remove = -1;
    for (size_t li = 0; li < state.layers.size(); ++li) {
        AnimationLayer& l = state.layers[li].layer;
        ImGui::PushID(static_cast<int>(li));
        const char* current = l.animation < anims.size() && !anims[l.animation].name.empty()
                                  ? anims[l.animation].name.c_str()
                                  : "animation";
        char head[96];
        std::snprintf(head, sizeof(head), "layer %zu: %u %s", li, l.animation, current);
        ImGui::TextUnformatted(head);
        ImGui::SameLine();
        if (smallButton("remove")) {
            remove = static_cast<int>(li);
        }
        if (beginCombo("animation", current, 0.0f)) {
            for (uint32_t a = 0; a < anims.size(); ++a) {
                char item[128];
                std::snprintf(item, sizeof(item), "%u %s", a, anims[a].name.c_str());
                if (choice(item, a == l.animation)) {
                    l.animation = a;
                }
            }
            ImGui::EndCombo();
        }
        sliderFloat("weight", &l.weight, 0.0f, 1.0f, "%.2f");
        checkbox("loop", &l.loop);
        // Mask roots: none = the whole body.
        int dropRoot = -1;
        for (size_t r = 0; r < l.maskRoots.size(); ++r) {
            const uint32_t n = l.maskRoots[r];
            ImGui::PushID(static_cast<int>(r));
            ImGui::Text("root %u %s", n, n < nodes.size() ? nodes[n].name.c_str() : "?");
            ImGui::SameLine();
            if (smallButton("x")) {
                dropRoot = static_cast<int>(r);
            }
            ImGui::PopID();
        }
        if (dropRoot >= 0) {
            l.maskRoots.erase(l.maskRoots.begin() + dropRoot);
        }
        if (beginCombo("add mask root", l.maskRoots.empty() ? "(whole body)" : "(add)", 0.0f)) {
            for (uint32_t n = 0; n < nodes.size(); ++n) {
                int depth = 0; // indent by the node's depth in the tree
                for (int p = nodes[n].parent; p >= 0 && depth < 64; p = nodes[static_cast<size_t>(p)].parent) {
                    ++depth;
                }
                char item[160];
                std::snprintf(item, sizeof(item), "%*s%u %s", depth * 2, "", n, nodes[n].name.c_str());
                if (choice(item, false)) {
                    l.maskRoots.push_back(n);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::Separator();
        ImGui::PopID();
    }
    if (remove >= 0) {
        state.layers.erase(state.layers.begin() + remove);
    }
    if (button("add layer")) {
        AnimationState::Layer l;
        l.layer.animation = active.empty() ? 0 : active.front();
        state.layers.push_back(l);
    }
    ImGui::EndDisabled();
}

} // namespace

void drawAnimationPanel(Renderer& renderer, SceneHandle scene, AnimationState& state, float windowWidth,
                        float windowHeight) {
    const std::vector<AnimationInfo> anims = renderer.animations(scene);
    if (anims.empty()) {
        return;
    }
    const float x = std::max(350.0f, windowWidth - 340.0f);
    ImGui::SetNextWindowPos(ImVec2(x, 490.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(330.0f, std::max(160.0f, windowHeight - 500.0f)), ImGuiCond_Always);
    ImGui::Begin("Animation", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
    animationContents(renderer, scene, state, anims);
    ImGui::End();
}

void drawScenePanels(Renderer& renderer, AssetHandle asset, SceneHandle scene, float windowWidth) {
    const float x = std::max(350.0f, windowWidth - 340.0f);
    assetPanel(renderer, asset, scene, x);
    lightsPanel(renderer, scene, x);
}

namespace {

// Between the left and the right panels, at the top: clear of the test probes (Panels.h drawScenePanels).
void loadingLine(const std::string& name) {
    ImGui::SetNextWindowPos(ImVec2(360.0f, 10.0f), ImGuiCond_Always);
    ImGui::Begin("##loading", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::Text("Loading %s", name.c_str());
    ImGui::End();
}

} // namespace

void drawPanels(Renderer& renderer, SceneHandle scene, const FrameStats& stats, DebugUi& ui, Interact& interact) {
    if (!ui.loading.empty()) {
        loadingLine(ui.loading);
    }
    capsPanel(renderer.caps(), ui);
    statsPanel(stats);
    cvarPanel(renderer, scene, stats, ui, interact);
}

// --- the touch panel (plan F11 Task 8) ---------------------------------------------------------------------------------

void setTouchStyle(float dpiScale) {
    ImGuiStyle style;
    ImGui::StyleColorsDark(&style);
    style.FontSizeBase = 16.0f;
    style.FramePadding = ImVec2(12.0f, 16.0f); // 16 dp of text in a row of 48 dp
    style.ItemSpacing = ImVec2(8.0f, 6.0f);
    style.ItemInnerSpacing = ImVec2(8.0f, 6.0f);
    style.WindowPadding = ImVec2(12.0f, 8.0f);
    style.WindowRounding = 0.0f;
    style.WindowBorderSize = 0.0f;
    style.FrameRounding = 6.0f;
    style.GrabMinSize = 28.0f;
    style.ScrollbarSize = 10.0f; // a finger scrolls the panel itself
    style.SelectableTextAlign = ImVec2(0.0f, 0.5f);
    style.ScaleAllSizes(dpiScale);
    ImGui::GetStyle() = style;
    // A finger presses in the frame after it has arrived and lets go in the frame after its last move. As a mouse, a slow frame
    // that got the last move and the release together would lose the drag.
    ImGui::GetIO().AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
}

void drawTouchPanel(Renderer& renderer, AssetHandle asset, SceneHandle scene, const FrameStats& stats, DebugUi& ui, Interact& interact,
                    AnimationState& anim, const TouchLayout& layout, TouchPanel& panel) {
    if (!ui.loading.empty()) {
        ImGui::SetNextWindowPos(ImVec2(panel.insets.left, panel.insets.top), ImGuiCond_Always);
        ImGui::Begin("##loading", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::Text("Loading %s", ui.loading.c_str());
        ImGui::End();
    }
    panel.targets.clear();
    if (!layout.open) {
        return;
    }
    g_touch = true;
    g_scale = panel.dpiScale;
    g_targets = &panel.targets;
    ImGui::SetNextWindowPos(ImVec2(layout.panel.x, layout.panel.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(layout.panel.width, layout.panel.height), ImGuiCond_Always);
    ImGui::Begin("Panel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

    const SceneInfo info = renderer.sceneInfo(scene);
    const std::vector<AnimationInfo> anims = renderer.animations(scene);
    std::vector<const char*> sections{"Asset", "Scalability", "Lights"};
    if (!anims.empty()) {
        sections.push_back("Animation");
    }
    sections.insert(sections.end(), {"Material", "Frame", "Capabilities", "Device"});
    if (info.splatPrimitives > 0) {
        sections.push_back("Splats");
    }
    if (renderer.hasInteractivity(scene)) {
        sections.push_back("Interact");
    }
    if (ui.audioTab) {
        sections.push_back("Audio");
    }
    if (std::none_of(sections.begin(), sections.end(), [&](const char* s) { return panel.section == s; })) {
        panel.section = sections.front(); // the new scene has no such section
    }
    // The open list keeps clear of the bars of the system, as the panel does; ImGui has one distance for two opposite sides.
    ImGui::GetStyle().DisplaySafeAreaPadding =
        ImVec2(std::max({3.0f, panel.insets.left, panel.insets.right}), std::max({3.0f, panel.insets.top, panel.insets.bottom}));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##section", panel.section.c_str(), ImGuiComboFlags_HeightLargest)) {
        for (const char* s : sections) {
            if (choice(s, panel.section == s) && panel.section != s) {
                panel.section = s;
                std::printf("viewer: panel section %s\n", s);
                std::fflush(stdout);
            }
        }
        ImGui::EndCombo();
    } else {
        target("section");
    }
    if (ImGui::BeginChild("contents", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoSavedSettings)) {
        const std::string& s = panel.section;
        if (s == "Asset") {
            ImGui::TextWrapped("%s", panel.model.c_str());
            if (!panel.notice.empty()) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.4f, 0.35f, 1.0f));
                ImGui::TextWrapped("%s", panel.notice.c_str());
                ImGui::PopStyleColor();
            }
            assetContents(renderer, asset, scene);
        } else if (s == "Scalability") {
            scalabilityTab(ui);
        } else if (s == "Lights") {
            lightsContents(renderer, scene);
        } else if (s == "Animation") {
            animationContents(renderer, scene, anim, anims);
        } else if (s == "Material") {
            materialTab(renderer, scene, ui);
        } else if (s == "Frame") {
            frameTab(renderer, scene, stats, ui);
        } else if (s == "Capabilities") {
            capabilitiesTab(renderer, scene, ui);
        } else if (s == "Device") {
            capsContents(renderer.caps(), ui);
        } else if (s == "Splats") {
            splatsTab(renderer, info);
        } else if (s == "Audio") {
            ui.audioTab(renderer, scene);
        } else {
            interact.drawTab(renderer, scene, button, g_scale, false);
        }
    }
    ImGui::EndChild();
    ImGui::End();
    g_touch = false;
    g_scale = 1.0f;
    g_targets = nullptr;
}

} // namespace eng::viewer
