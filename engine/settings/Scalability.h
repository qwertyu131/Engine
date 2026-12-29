#pragma once
// Scalability groups (plan F5 Task 2, spec §8 / K-F): the seven sg.* cvars, the cvars their rows set, and the table
// (Config/DefaultScalability.ini, embedded at build time; a platform *Scalability.ini replaces entries key by key).
//
// sg.<Group> = N sets every "name=value" of row [<Group>@N] at CVarSource::Scalability; a cvar set by a higher source
// keeps its value (an ini / command-line / code / console value of a single cvar wins over the group).
//
// registerSettingsCVars() registers the sg.* cvars and every cvar a row names, with its final name, type, range and
// default (the default = the level 3 row: byte identity at default settings), plus r.RHI.PreferredBackend
// (RequiresRestart), r.Scalability.AutoDetected and r.Upscaler.Mode / r.Upscaler.Quality (no group). Unimplemented
// K-F / §8 cvars say "effect from F<n>" in their help and never change an image.
#include <engine/CVar.h>
#include <engine/Settings.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eng::settings {

inline constexpr int kScalabilityLevels = 5; // 0..4

std::optional<ScalabilityGroup> scalabilityGroupFromName(std::string_view name); // "ShadowQuality" (case-insensitive)

// Registers the settings-owned cvars on `reg` (idempotent: an existing cvar is kept).
void registerSettingsCVars(CVarRegistry& reg);

// The allowed values of a string cvar with a fixed value set (r.Shadow.Filter, r.IBL.DiffuseMode, r.AO.Mode,
// r.Upscaler.Mode, .Quality, .DLSS.Preset, .FSR.Version); empty for any other cvar.
std::span<const std::string_view> cvarValueSet(std::string_view name);

using ScalabilityRow = std::vector<std::pair<std::string, std::string>>;

// The table and the sg.* listener of one registry. The constructor registers the cvars (registerSettingsCVars), applies
// every group's current level (so an sg.* value deferred from an ini before registration takes effect) and installs
// the listener; the destructor removes it.
class Scalability {
public:
    explicit Scalability(CVarRegistry& reg);
    ~Scalability();
    Scalability(const Scalability&) = delete;
    Scalability& operator=(const Scalability&) = delete;

    CVarRegistry& registry() const { return reg_; }
    ScalabilityRow row(ScalabilityGroup g, int level) const; // empty for a level outside 0..4
    // A platform *Scalability.ini entry: replaces `key` in the row (or appends it). Call applyAll() afterwards.
    void setRowEntry(ScalabilityGroup g, int level, std::string_view key, std::string_view value);
    int level(ScalabilityGroup g) const;
    bool setLevel(ScalabilityGroup g, int level, CVarSource source); // false: not 0..4, or the sg cvar rejected it
    void setAll(int level, CVarSource source);
    void applyAll() const;                       // every group's current row
    void apply(ScalabilityGroup g, int level) const;

private:
    CVarRegistry& reg_;
    std::array<std::array<ScalabilityRow, kScalabilityLevels>, kScalabilityGroupCount> rows_;
    uint64_t listener_ = 0;
};

// The table of CVarRegistry::get() (created on first use; the facade Settings and the renderer use it).
Scalability& globalScalability();

} // namespace eng::settings
