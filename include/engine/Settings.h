#pragma once
// Facade settings (spec K-D / §8): access to the engine's cvar registry (engine/CVar.h), the ini layers, the scalability
// groups and the console. The host sets cvars with a source (priority order Default <
// Scalability < ProjectIni < PlatformIni < UserIni < CommandLine < Code < Console, spec §8): a viewer's console uses
// CVarSource::Console, command-line options CVarSource::CommandLine, the host's code CVarSource::Code.
//
// Thread: the render thread makes every call, except scalabilityGroupName (any thread). Every Settings object works on the
// same process-wide registry; it needs no Renderer (the ini layers are loaded before Renderer::create). A cvar exists once
// the part of the library that owns it, or the host, has registered it; Renderer::create registers all of the renderer's.
// Errors: a function with a Result documents its Error{2}; the others return false / null / empty for an unknown name, a
// rejected value or a bad level, and a rejected value is also a warning in the log.
//
// Ini layers (spec §8):
//   <configDir>/Default*.ini                     ProjectIni   (the repository's Config/)
//   <configDir>/<platform>/<platform>*.ini       PlatformIni  (Config/Windows/Windows*.ini on Windows)
//   <userDir>/Engine.ini                         UserIni      (the viewer's Saved/Config/)
// Grammar: [SystemSettings] lines "name=value" set cvars; in a *Scalability.ini, [<Group>@<0..4>] lines replace that
// scalability row's entries key by key (Config/DefaultScalability.ini is embedded; a platform file overrides it); any
// other section is skipped with an info line; ';' / '#' start a comment line; a UTF-8 BOM is stripped; CRLF is
// accepted; a line over 4096 bytes is a warning and ignored. A cvar that is not registered yet is kept and applied
// when it registers (CVarRegistry::setOrDefer); Renderer::create logs each one still unknown as
// "ini: unknown cvar <name> (<file>:<line>)". Every warning names <file>:<line>.
//
// No implicit ini: nothing here reads a file unless the host calls loadConfig / loadIni (headless and the tests pass
// explicit paths; only the interactive viewer loads Config/ and Saved/Config/ by default).
#include <engine/CVar.h>
#include <engine/Result.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eng {

// The seven scalability groups (spec §8 / K-F); each is the cvar sg.<scalabilityGroupName(g)>, 0..4 = Low, Medium,
// High, Epic, Cinematic. Level 3 (Epic) equals every cvar's registered default.
enum class ScalabilityGroup : uint8_t { Shadow, Lighting, PostProcess, Texture, Effects, AntiAliasing, Resolution };
inline constexpr int kScalabilityGroupCount = 7;
// "ShadowQuality", "LightingQuality", "PostProcessQuality", "TextureQuality", "EffectsQuality",
// "AntiAliasingQuality", "ResolutionQuality".
std::string_view scalabilityGroupName(ScalabilityGroup g);

// Scalability auto-detect (Renderer::autoDetectScalability runs the benchmark and maps it). Input: the
// device tier (0..2), a software rasterizer (WARP), the benchmark's median GPU milliseconds per frame. Result: one
// suggested level (0..3) for every group, the timing, and the rule that decided ("PI 112.3 >= 80 -> 3", "benchmark
// invalid", "tier 0 clamp", "software rasterizer"). 4 (Cinematic) is never suggested. The host applies it with
// Settings::setAllScalability(level, CVarSource::UserIni).
struct AutoDetectInput {
    int tier = 2;
    bool software = false;
    double gpuMsPerFrame = 0.0;
};
struct AutoDetectResult {
    int level = 1;
    double gpuMsPerFrame = 0.0;
    std::string reason;
};

struct ConfigPaths {
    std::filesystem::path configDir; // empty: skip the project and platform layers
    std::string platform = "Windows";
    std::filesystem::path userDir;   // empty: skip the user layer
};

struct ConfigReport {
    std::vector<std::string> filesLoaded; // in load order
    std::vector<std::string> warnings;    // "<file>:<line>: <what>"
};

class Settings {
public:
    // Sets a cvar from text. False: unknown name or a value its type / range rejects.
    bool set(std::string_view name, std::string_view value, CVarSource source = CVarSource::Code) {
        return CVarRegistry::get().set(name, value, source);
    }
    // Null for an unknown name. The pointer stays valid until the process ends.
    CVar* find(std::string_view name) const { return CVarRegistry::get().find(name); }
    // Every cvar, in case-insensitive name order.
    void forEach(const std::function<void(const CVar&)>& fn) const { CVarRegistry::get().forEach(fn); }
    // Host cvars (e.g. the viewer's r.VSync): registered once; a second registration returns the existing cvar.
    CVarRegistry& registry() { return CVarRegistry::get(); }

    // Loads the ini layers of `paths`. Empty configDir / userDir = skip that layer. Error{2}: an existing file that cannot
    // be read or is larger than 1 MiB. A file with a NUL byte or invalid UTF-8 is skipped whole, with a warning (never
    // partly applied). Loading again keeps every higher-source value (a Console value survives a reload).
    Result<ConfigReport> loadConfig(const ConfigPaths& paths);
    // One ini file at `source` (headless --ini: UserIni). Same errors as loadConfig.
    Result<ConfigReport> loadIni(const std::filesystem::path& file, CVarSource source);
    // <userDir>/Engine.ini [SystemSettings]: every cvar whose source is UserIni or Console, plus pending restart values,
    // sorted by name; writes a temp file, then renames it. Error{2}: the directory cannot be created or written.
    Result<void> saveUserConfig(const std::filesystem::path& userDir) const;
    // The value of sg.<group>.
    int scalability(ScalabilityGroup g) const;
    // Sets sg.<group> at `source` and, with it, every cvar of the group's row at CVarSource::Scalability (a cvar set by a
    // higher source keeps its value). False: not 0..4, or rejected by the priority rule.
    bool setScalability(ScalabilityGroup g, int level, CVarSource source = CVarSource::Console);
    void setAllScalability(int level, CVarSource source = CVarSource::Console);
    // The cvar values group g sets at `level` (after any platform override), in file order. Empty for a bad level.
    std::vector<std::pair<std::string, std::string>> scalabilityRow(ScalabilityGroup g, int level) const;
    std::vector<std::string> pendingRestart() const; // "name=value", sorted by name
    // The debug console: runs one line and returns the text to show:
    //   <name>           "name = value (source) [flags] - help"
    //   <name> <value>   sets it at Console (a RequiresRestart cvar after start: "pending: name=value")
    //   find <substring> the matching names, one per line
    //   sg <0..4>        sets every group (Console)
    //   pending          the pending restart values
    //   help             this list
    // An unknown name gives "unknown cvar <name>".
    std::string execute(std::string_view consoleLine);
};

} // namespace eng
