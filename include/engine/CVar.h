#pragma once

// Console variables (spec §8). A cvar has a typed value, a default, optional min/max, help text,
// flags and the source that last set it. A set from a source with lower priority than the current
// one is rejected, so e.g. an ini file loaded after a console command cannot undo it.
//
// Thread: registration, lookup and listener management are thread-safe. Setting values and
// reading them concurrently from several threads is not: with a Renderer, the render thread sets and reads them (the
// renderer reads its cvars there). A listener runs inside the call that changed the value, on its thread.
// Errors: no function here returns an Error. A rejected value is `false` and a warning in the log, an unknown name `false`
// or null. A CVar lives as long as its registry; the process-wide one (CVarRegistry::get) until the process ends.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace eng {

// Priority order: a higher value wins. Equal priority overrides too (last writer wins).
// Console is highest, above Code, as in Unreal (ECVF_SetByConsole > ECVF_SetByCode):
// a value the user types at runtime is never overwritten by code.
// The platform ini overrides the project defaults, as in Unreal:
// Config/Default*.ini = ProjectIni < Config/<Platform>/<Platform>*.ini = PlatformIni < the user ini.
enum class CVarSource : uint8_t {
    Default = 0,
    Scalability = 1,
    ProjectIni = 2,
    PlatformIni = 3,
    UserIni = 4,
    CommandLine = 5,
    Code = 6,
    Console = 7,
};

enum class CVarFlags : uint32_t {
    None = 0,
    ReadOnly = 1,                // only Default and Code may set it
    RequiresRestart = 2,         // after CVarRegistry::markStarted() a new value waits (CVar::pendingValue) for the next start
    RequiresPipelineRebuild = 4, // the renderer rebuilds its glTF scenes at the next renderFrame
    Cheat = 8,                   // information for the host; no rule here depends on it
};

constexpr CVarFlags operator|(CVarFlags a, CVarFlags b) {
    return static_cast<CVarFlags>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}
constexpr CVarFlags operator&(CVarFlags a, CVarFlags b) {
    return static_cast<CVarFlags>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
}
constexpr CVarFlags operator~(CVarFlags a) { return static_cast<CVarFlags>(~static_cast<uint32_t>(a)); }
constexpr CVarFlags& operator|=(CVarFlags& a, CVarFlags b) { return a = a | b; }
constexpr CVarFlags& operator&=(CVarFlags& a, CVarFlags b) { return a = a & b; }
constexpr bool hasFlag(CVarFlags set, CVarFlags flag) { return (set & flag) == flag && flag != CVarFlags::None; }

using CVarValue = std::variant<bool, int32_t, float, std::string>;

std::string_view cvarSourceName(CVarSource source);

class CVarRegistry;

class CVar {
public:
    CVar(const CVar&) = delete;
    CVar& operator=(const CVar&) = delete;

    [[nodiscard]] std::string_view name() const { return m_name; }
    [[nodiscard]] std::string_view help() const { return m_help; }
    [[nodiscard]] CVarFlags flags() const { return m_flags; }
    [[nodiscard]] CVarSource source() const { return m_source; }
    [[nodiscard]] const CVarValue& value() const { return m_value; }
    [[nodiscard]] const CVarValue& defaultValue() const { return m_default; }
    // Set on a RequiresRestart cvar after CVarRegistry::markStarted(): value() keeps the start value,
    // the new one waits here (Settings::pendingRestart, saved to the user ini). Empty otherwise.
    [[nodiscard]] const std::optional<CVarValue>& pendingValue() const { return m_pending; }

    // Typed getters return the value if the cvar has that type, otherwise false / 0 / 0.0f / "".
    [[nodiscard]] bool getBool() const;
    [[nodiscard]] int32_t getInt() const;
    [[nodiscard]] float getFloat() const;
    [[nodiscard]] const std::string& getString() const;

    // Returns true if the value was accepted (possibly clamped to min/max, possibly unchanged).
    // Returns false (value and source unchanged, warning logged) if the variant type does not match,
    // the source has lower priority than the current one, the cvar is ReadOnly and the source is
    // neither Default nor Code, or a float is not finite. Listeners fire only on an actual change.
    // A RequiresRestart cvar after markStarted(): an accepted value different from value() becomes pendingValue()
    // (value and source unchanged, no listener call, info logged); the running value clears the pending one. A set
    // from a source lower than the last accepted set after markStarted is rejected (pending value kept).
    bool set(CVarValue v, CVarSource source);

private:
    friend class CVarRegistry;
    CVar(CVarRegistry& owner, std::string name, std::string help, CVarFlags flags, CVarValue def,
         std::optional<CVarValue> min, std::optional<CVarValue> max);

    CVarRegistry& m_owner;
    std::string m_name;
    std::string m_help;
    CVarFlags m_flags;
    CVarValue m_value;
    CVarValue m_default;
    std::optional<CVarValue> m_min;
    std::optional<CVarValue> m_max;
    CVarSource m_source = CVarSource::Default;
    std::optional<CVarValue> m_pending;
    // Source of the last accepted set on a RequiresRestart cvar after markStarted (Default otherwise). A later set
    // from a lower source is rejected, so a pending console value survives a reload of the ini layers.
    CVarSource m_pendingSource = CVarSource::Default;
};

class CVarRegistry {
public:
    using Listener = std::function<void(const CVar&)>;

    // Process-wide registry. Separate instances may be constructed (e.g. for tests).
    static CVarRegistry& get();

    CVarRegistry();
    ~CVarRegistry();
    CVarRegistry(const CVarRegistry&) = delete;
    CVarRegistry& operator=(const CVarRegistry&) = delete;

    // Names are case-insensitive (ASCII folding only, locale independent); original case is kept.
    // Registering an existing name with the same type returns the existing cvar and logs a warning.
    // With a different type it logs an error and returns nullptr.
    // A default outside [min, max] is clamped (warning).
    CVar* registerBool(std::string_view name, bool def, std::string_view help,
                       CVarFlags flags = CVarFlags::None);
    CVar* registerInt(std::string_view name, int32_t def, std::string_view help,
                      CVarFlags flags = CVarFlags::None, std::optional<int32_t> min = std::nullopt,
                      std::optional<int32_t> max = std::nullopt);
    CVar* registerFloat(std::string_view name, float def, std::string_view help,
                        CVarFlags flags = CVarFlags::None, std::optional<float> min = std::nullopt,
                        std::optional<float> max = std::nullopt);
    CVar* registerString(std::string_view name, std::string_view def, std::string_view help,
                         CVarFlags flags = CVarFlags::None);

    [[nodiscard]] CVar* find(std::string_view name) const;

    // Parses `value` for the cvar's type, then applies CVar::set rules.
    // Parsing (surrounding ASCII blanks trimmed, the whole remaining text must be consumed):
    //   bool:   0/1/true/false/on/off, case-insensitive
    //   int:    base-10 int32, optional leading '+'; out of int32 range is rejected
    //   float:  locale-independent ('.' decimal); nan/inf/overflow rejected
    //   string: taken verbatim (no trimming)
    // Returns false if the cvar does not exist or the value is rejected.
    bool set(std::string_view name, std::string_view value, CVarSource source);
    // Puts a registered cvar back to its default value at CVarSource::Default and clears a
    // pending RequiresRestart value with its source floor, so every source can set it again (e.g. a test that forced a
    // value at Code restores the process-wide registry). Listeners fire only on an actual value change. A
    // RequiresRestart cvar after markStarted() keeps its running value (the restart rule of set()): only the pending
    // value is cleared and the source becomes Default. False if the cvar does not exist.
    bool reset(std::string_view name);

    // For the ini layers: like set(), but an unregistered name is kept (the highest source wins, then the last
    // one) and applied when it registers; a value it then rejects is a warning and the default stays. `origin` (e.g.
    // "<file>:<line>") is shown by deferredNames(). False: empty name, or a registered cvar rejected the value.
    bool setOrDefer(std::string_view name, std::string_view value, CVarSource source, std::string_view origin = {});
    // The names still unregistered, "name (origin)" sorted by name (the origin of the winning set).
    [[nodiscard]] std::vector<std::string> deferredNames() const;
    // Renderer::create calls it last: from then on a RequiresRestart cvar keeps its value (CVar::pendingValue).
    void markStarted();
    [[nodiscard]] bool started() const;

    // Visits every cvar in case-insensitive name order.
    void forEach(const std::function<void(const CVar&)>& fn) const;

    // Returns a listener id (> 0). An empty listener asserts (Debug) and returns 0.
    uint64_t onChanged(Listener listener);
    void removeListener(uint64_t id);

private:
    friend class CVar;
    CVar* registerImpl(std::string_view name, CVarValue def, std::string_view help, CVarFlags flags,
                       std::optional<CVarValue> min, std::optional<CVarValue> max);
    void notifyChanged(const CVar& cvar);

    struct Deferred {
        std::string name;
        std::string value;
        CVarSource source = CVarSource::Default;
        std::string origin;
    };

    mutable std::mutex m_mutex;
    std::map<std::string, Deferred> m_deferred; // key: ASCII-lowercased name
    bool m_started = false;
    std::map<std::string, std::unique_ptr<CVar>> m_cvars; // key: ASCII-lowercased name
    std::vector<std::pair<uint64_t, std::shared_ptr<Listener>>> m_listeners;
    uint64_t m_nextListenerId = 1;
};

} // namespace eng
