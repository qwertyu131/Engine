// Scalability groups and the settings-owned cvars (plan F5 Task 2). See Scalability.h.
#include "Scalability.h"

#include "Ini.h"
#include "ScalabilityIni.h"

#include "core/Log.h"

#include <charconv>
#include <format>

namespace eng {

std::string_view scalabilityGroupName(ScalabilityGroup g) {
    switch (g) {
    case ScalabilityGroup::Shadow: return "ShadowQuality";
    case ScalabilityGroup::Lighting: return "LightingQuality";
    case ScalabilityGroup::PostProcess: return "PostProcessQuality";
    case ScalabilityGroup::Texture: return "TextureQuality";
    case ScalabilityGroup::Effects: return "EffectsQuality";
    case ScalabilityGroup::AntiAliasing: return "AntiAliasingQuality";
    case ScalabilityGroup::Resolution: return "ResolutionQuality";
    }
    return "?";
}

} // namespace eng

namespace eng::settings {

namespace {

constexpr char asciiLower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (asciiLower(a[i]) != asciiLower(b[i])) {
            return false;
        }
    }
    return true;
}

std::string sgName(ScalabilityGroup g) { return "sg." + std::string(scalabilityGroupName(g)); }

constexpr std::string_view kShadowFilters[] = {"Hard", "PCF", "PCSS"};
constexpr std::string_view kDiffuseModes[] = {"IrradianceMap", "SH"};
constexpr std::string_view kAoModes[] = {"Material", "SSAO"};
constexpr std::string_view kUpscalerModes[] = {"None", "FSR1", "FSR", "DLSS", "XeSS", "MetalFX", "Auto"};
constexpr std::string_view kUpscalerQualities[] = {"UltraPerformance", "Performance", "Balanced", "Quality",
                                                   "UltraQuality", "Native"};
constexpr std::string_view kDlssPresets[] = {"K", "J", "L", "M", "Default"};
constexpr std::string_view kFsrVersions[] = {"Analytic", "Auto", "2"};

// Registers `name` unless it exists. The help text of an unimplemented cvar names the phase of its effect.
void boolean(CVarRegistry& r, const char* name, bool def, const char* help, CVarFlags flags = CVarFlags::None) {
    if (!r.find(name)) {
        r.registerBool(name, def, help, flags);
    }
}
void integer(CVarRegistry& r, const char* name, int32_t def, const char* help, int32_t mn, int32_t mx) {
    if (!r.find(name)) {
        r.registerInt(name, def, help, CVarFlags::None, mn, mx);
    }
}
void real(CVarRegistry& r, const char* name, float def, const char* help, std::optional<float> mn,
          std::optional<float> mx = std::nullopt) {
    if (!r.find(name)) {
        r.registerFloat(name, def, help, CVarFlags::None, mn, mx);
    }
}
void text(CVarRegistry& r, const char* name, const char* def, const char* help, CVarFlags flags = CVarFlags::None) {
    if (!r.find(name)) {
        r.registerString(name, def, help, flags);
    }
}

// The embedded Config/DefaultScalability.ini as rows (warnings of a malformed embedded file are logged once).
using Rows = std::array<std::array<ScalabilityRow, kScalabilityLevels>, kScalabilityGroupCount>;
const Rows& embeddedRows() {
    static const Rows rows = [] {
        Rows t{};
        auto parsed = parseIni(kDefaultScalabilityIni, "DefaultScalability.ini (embedded)");
        if (!parsed) {
            ENG_LOG_ERROR("{}", parsed.error().message);
            return t;
        }
        for (const std::string& w : parsed->warnings) {
            ENG_LOG_WARN("{}", w);
        }
        for (const IniEntry& e : parsed->entries) {
            const size_t at = e.section.find('@');
            int level = -1;
            if (at != std::string::npos) {
                const std::string_view lv = std::string_view(e.section).substr(at + 1);
                const auto [p, ec] = std::from_chars(lv.data(), lv.data() + lv.size(), level);
                if (ec != std::errc() || p != lv.data() + lv.size()) {
                    level = -1;
                }
            }
            const auto g = scalabilityGroupFromName(std::string_view(e.section).substr(0, at));
            if (!g || level < 0 || level >= kScalabilityLevels) {
                ENG_LOG_WARN("DefaultScalability.ini (embedded):{}: section [{}] is not <Group>@<0..4>", e.line,
                             e.section);
                continue;
            }
            auto& row = t[static_cast<size_t>(*g)][static_cast<size_t>(level)];
            bool replaced = false;
            for (auto& kv : row) {
                if (equalsIgnoreCase(kv.first, e.key)) {
                    kv.second = e.value;
                    replaced = true;
                }
            }
            if (!replaced) {
                row.emplace_back(e.key, e.value);
            }
        }
        return t;
    }();
    return rows;
}

} // namespace

std::optional<ScalabilityGroup> scalabilityGroupFromName(std::string_view name) {
    for (int i = 0; i < kScalabilityGroupCount; ++i) {
        const auto g = static_cast<ScalabilityGroup>(i);
        if (equalsIgnoreCase(name, scalabilityGroupName(g))) {
            return g;
        }
    }
    return std::nullopt;
}

std::span<const std::string_view> cvarValueSet(std::string_view name) {
    if (equalsIgnoreCase(name, "r.Shadow.Filter")) {
        return kShadowFilters;
    }
    if (equalsIgnoreCase(name, "r.IBL.DiffuseMode")) {
        return kDiffuseModes;
    }
    if (equalsIgnoreCase(name, "r.AO.Mode")) {
        return kAoModes;
    }
    if (equalsIgnoreCase(name, "r.Upscaler.Mode")) {
        return kUpscalerModes;
    }
    if (equalsIgnoreCase(name, "r.Upscaler.Quality")) {
        return kUpscalerQualities;
    }
    if (equalsIgnoreCase(name, "r.Upscaler.DLSS.Preset")) {
        return kDlssPresets;
    }
    if (equalsIgnoreCase(name, "r.Upscaler.FSR.Version")) {
        return kFsrVersions;
    }
    return {};
}

void registerSettingsCVars(CVarRegistry& r) {
    // Scalability groups (spec §8 / K-F): 0..4 = Low, Medium, High, Epic, Cinematic; 3 = today's defaults.
    for (int i = 0; i < kScalabilityGroupCount; ++i) {
        const std::string n = sgName(static_cast<ScalabilityGroup>(i));
        if (!r.find(n)) {
            r.registerInt(n, 3,
                          std::format("{} scalability 0..4 (Low, Medium, High, Epic, Cinematic): sets the [{}@N] row of "
                                      "Config/DefaultScalability.ini at the Scalability source",
                                      scalabilityGroupName(static_cast<ScalabilityGroup>(i)),
                                      scalabilityGroupName(static_cast<ScalabilityGroup>(i))),
                          CVarFlags::None, 0, 4);
        }
    }
    // ShadowQuality (implemented in F3; MaxPointLights / Cache in plan F5 Task 5).
    boolean(r, "r.Shadow.Enable", true, "Normal-mode shadows of punctual lights");
    integer(r, "r.Shadow.CascadeCount", 3, "Directional light shadow cascades", 1, 4);
    integer(r, "r.Shadow.MapResolution", 2048, "Shadow map tile edge in texels", 16, 16384);
    text(r, "r.Shadow.Filter", "PCF", "Shadow filter: Hard | PCF (3 x 3) | PCSS (not implemented: PCF with a warning)");
    boolean(r, "r.Shadow.PointLights", true, "Point lights cast cube shadows");
    real(r, "r.Shadow.Distance", 100.0f, "Directional shadow distance from the camera (world units)", 0.01f);
    // Default 10: 10 x 6 point tiles + 4 cascades = kMaxShadowTiles (64), so no row truncates the plan.
    integer(r, "r.Shadow.MaxPointLights", 10,
            "Point lights that cast shadows: the N with the largest intensity / max(distance to the camera, 0.1)^2, "
            "ties by index; the others light without a shadow; 0..64 (plan F5 Task 5)",
            0, 64);
    // Plan F6 Task 1: default 1 (F5 sg 3 vs sg 4 diagnosis: level 3 without the cache redrew every tile each frame).
    boolean(r, "r.Shadow.Cache", true,
            "Shadow tile cache: re-render a tile only when its key (light view-projection, tile rect, casters with "
            "their world matrix and pose version) changes; pixel-neutral (plan F5 Task 5; default 1 from F6)");
    // LightingQuality (K-F).
    integer(r, "r.Lighting.MaxLights", 64,
            "Punctual lights per object (T0 caps at 8, T1 / T2 at 64); with r.Lighting.Clustered per cluster", 0, 1024);
    boolean(r, "r.Lighting.Specular", true, "Punctual lights' specular lobe (0: diffuse only)");
    boolean(r, "r.Lighting.Clustered", true,
            "Clustered lighting on tiers 1 and 2 (plan F8 Task 8): a light list per cell of the view, up to 1024 lights in all; "
            "0 = a list per object. Tier 0: always per object");
    integer(r, "r.IBL.Resolution", 256, "IBL cube edge (iblSampler.textureSize), a power of two", 16, 2048);
    integer(r, "r.IBL.SpecularSamples", 1024, "GGX prefilter samples (ggxSampleCount)", 1, 65536);
    text(r, "r.IBL.DiffuseMode", "IrradianceMap",
         "IBL diffuse: IrradianceMap (prefiltered cube) | SH (spherical harmonics, 9 coefficients; plan F8 Task 9)");
    text(r, "r.AO.Mode", "SSAO",
         "Ambient occlusion: Material (glTF occlusion) | SSAO (and from the depth of the scene; T0: Material); r.AO.Radius");
    // EffectsQuality, PostProcessQuality, AntiAliasingQuality, ResolutionQuality, TextureQuality.
    integer(r, "r.Transmission.Quality", 3, "Transmission quality 0..3; effect from F6", 0, 3);
    // Plan F6b Task 3 (KHR_gaussian_splatting, renderer/Splats.h). Both are read every frame.
    integer(r, "r.Splat.MaxSplats", 4194304,
            "Splats drawn per scene, the most important of each cloud first; 1..4194304 (T0: also "
            "r.Splat.T0MaxSplats)",
            1, 4194304);
    integer(r, "r.Splat.SHDegree", 3, "Highest spherical-harmonics degree evaluated for splats 0..3", 0, 3);
    integer(r, "r.Bloom.Quality", 3, "Bloom quality 0..3 (0 = off, T0: at most 1); r.Bloom.Intensity", 0, 3);
    boolean(r, "r.TAA.Enable", true, "Temporal anti-aliasing with motion vectors; FXAA on T0");
    integer(r, "r.ScreenPercentage", 100, "Render resolution in % of the output, 25..200; read every frame; no effect with r.Upscaler.Mode",
            25, 200);
    // Plan F6 Task 2: implemented. Read when a scene's GPU model is built (instantiate, or a rebuild for another reason):
    // not RequiresPipelineRebuild, so no scalability row triggers a rebuild (the F5 invariant of test_settings_churn).
    // A scene's "texture anisotropy" row reports the value its samplers were built with and names a different cvar
    // value as pending until the scene is instantiated again (CapabilityTable.cpp, ResolveInput::sceneAnisotropy).
    integer(r, "r.Texture.MaxAnisotropy", 8,
            "Maximum sampler anisotropy 1..16 of glTF samplers with LINEAR mag and *_MIPMAP_LINEAR min (Sample-Viewer "
            "rule; implemented in F6 Task 2, applied when a scene is instantiated; reference mode forces the "
            "Sample-Viewer value)",
            1, 16);
    // No group.
    text(r, "r.Upscaler.Mode", "None", "Upscaler: None | FSR1 | FSR | DLSS | XeSS | MetalFX | Auto; read every frame. Vulkan: the SDK modes need it before "
         "the renderer is created");
    text(r, "r.Upscaler.Quality", "Quality",
         "Upscaler quality: UltraPerformance | Performance | Balanced | Quality | UltraQuality | Native: the output is "
         "3.0, 2.0, 1.7, 1.5, 1.3 or 1.0 times as large as the render size, per axis");
    real(r, "r.Upscaler.Sharpness", 0.2f, "Sharpening of FSR1 and FSR, 0..1 (0 = off)", 0.0f, 1.0f);
    real(r, "r.Upscaler.MipBias", 1.0f, "Factor of the mip bias that the upscaler asks for, for material textures (0 = no bias)", 0.0f, 2.0f);
    real(r, "r.Upscaler.FrameTimeMs", 0.0f, "Frame time that the upscaler gets, in ms; 0 = measured, 1..100", 0.0f, 1000.0f);
    text(r, "r.Upscaler.DLSS.Preset", "K", "Model of DLSS: K | J | L | M | Default (the choice of the SDK)");
    text(r, "r.Upscaler.FSR.Version", "Analytic", "Version of the FSR SDK: Analytic (3.1) | Auto (FSR 4 where it runs) | 2");
    text(r, "r.RHI.PreferredBackend", "",
         "Backend the viewer starts with when --backend is absent (vulkan | d3d11; empty = the host's default); "
         "applies at the next start (restart)",
         CVarFlags::RequiresRestart);
    boolean(r, "r.Scalability.AutoDetected", false,
            "1 = the viewer's first-run scalability auto-detect has run (its result is in the user ini)");
}

Scalability::Scalability(CVarRegistry& reg) : reg_(reg), rows_(embeddedRows()) {
    registerSettingsCVars(reg_);
    applyAll(); // also applies an sg.* value that was deferred until the registration above
    listener_ = reg_.onChanged([this](const CVar& changed) {
        const std::string_view n = changed.name();
        if (n.size() > 3 && equalsIgnoreCase(n.substr(0, 3), "sg.")) {
            if (const auto g = scalabilityGroupFromName(n.substr(3))) {
                apply(*g, changed.getInt());
            }
        }
    });
}

Scalability::~Scalability() { reg_.removeListener(listener_); }

ScalabilityRow Scalability::row(ScalabilityGroup g, int level) const {
    if (level < 0 || level >= kScalabilityLevels) {
        return {};
    }
    return rows_[static_cast<size_t>(g)][static_cast<size_t>(level)];
}

void Scalability::setRowEntry(ScalabilityGroup g, int level, std::string_view key, std::string_view value) {
    if (level < 0 || level >= kScalabilityLevels) {
        return;
    }
    auto& row = rows_[static_cast<size_t>(g)][static_cast<size_t>(level)];
    for (auto& kv : row) {
        if (equalsIgnoreCase(kv.first, key)) {
            kv.second = std::string(value);
            return;
        }
    }
    row.emplace_back(std::string(key), std::string(value));
}

int Scalability::level(ScalabilityGroup g) const {
    const CVar* c = reg_.find(sgName(g));
    return c ? c->getInt() : 3;
}

bool Scalability::setLevel(ScalabilityGroup g, int level, CVarSource source) {
    if (level < 0 || level >= kScalabilityLevels) {
        return false;
    }
    const bool ok = reg_.set(sgName(g), std::to_string(level), source);
    // An unchanged level fires no listener: apply the row anyway (e.g. after a cvar of the row was reset).
    if (ok && this->level(g) == level) {
        apply(g, level);
    }
    return ok;
}

void Scalability::setAll(int level, CVarSource source) {
    for (int i = 0; i < kScalabilityGroupCount; ++i) {
        (void)setLevel(static_cast<ScalabilityGroup>(i), level, source);
    }
}

void Scalability::applyAll() const {
    for (int i = 0; i < kScalabilityGroupCount; ++i) {
        apply(static_cast<ScalabilityGroup>(i), level(static_cast<ScalabilityGroup>(i)));
    }
}

void Scalability::apply(ScalabilityGroup g, int level) const {
    for (const auto& [name, value] : row(g, level)) {
        CVar* c = reg_.find(name);
        if (!c) {
            ENG_LOG_WARN("{}={}: unknown cvar {}", sgName(g), level, name);
            continue;
        }
        if (c->source() > CVarSource::Scalability) {
            continue; // an explicit value outranks the group
        }
        if (!reg_.set(name, value, CVarSource::Scalability)) {
            ENG_LOG_WARN("{}={}: {}={} rejected", sgName(g), level, name, value);
        }
    }
}

Scalability& globalScalability() {
    static Scalability instance(CVarRegistry::get());
    return instance;
}

} // namespace eng::settings
