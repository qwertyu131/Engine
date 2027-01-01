// Renderer cvars and reference mode (plan F3 Task 5). See RenderSettings.h.
#include "RenderSettings.h"

#include "Splats.h"

#include "compat/FromChars.h"
#include "core/Assert.h"
#include "core/Log.h"
#include "interactivity/Cvars.h"
#include "settings/Scalability.h"
#include <engine/rhi/DeviceCaps.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace eng::renderer {

namespace {

std::string valueText(const CVar& c) {
    const CVarValue& v = c.value();
    if (const bool* b = std::get_if<bool>(&v)) {
        return *b ? "1" : "0";
    }
    if (const int32_t* i = std::get_if<int32_t>(&v)) {
        return std::to_string(*i);
    }
    if (const float* f = std::get_if<float>(&v)) {
        return std::format("{}", *f);
    }
    return std::get<std::string>(v);
}

// True when the cvar already holds `value` (numbers compared as numbers, strings exactly).
bool holds(const CVar& c, std::string_view value) {
    const CVarValue& v = c.value();
    if (std::holds_alternative<std::string>(v)) {
        return std::get<std::string>(v) == value;
    }
    double want = 0.0;
    const auto [p, ec] = compat::fromChars(value.data(), value.data() + value.size(), want);
    if (ec != std::errc() || p != value.data() + value.size()) {
        return false;
    }
    if (const bool* b = std::get_if<bool>(&v)) {
        return (*b ? 1.0 : 0.0) == want;
    }
    if (const int32_t* i = std::get_if<int32_t>(&v)) {
        return double(*i) == want;
    }
    return std::abs(double(std::get<float>(v)) - want) <= 1e-6 * std::max(1.0, std::abs(want));
}

// Values of tests/golden/ref/sample-viewer/settings.json "settings" and of glTF-Sample-Renderer v1.1.0 iblSampler
// (ibl_sampler.js); test_reference_mode.cpp checks them against the committed settings.json.
constexpr ReferenceValue kReference[] = {
    {"r.IBL.Environment", "Cannon_Exterior", "settings.environment"},
    {"r.IBL.Rotation", "90", "settings.environmentRotationDeg"},
    {"r.IBL.Intensity", "1", "settings.iblIntensity (x iblIntensityScale = 1 on the FLOAT path)"},
    {"r.Exposure", "1", "settings.exposure"},
    {"r.Tonemap", "PbrNeutral", "settings.toneMap = Khronos PBR Neutral"},
    {"r.Background", "Environment", "settings.renderEnvironmentMap = true"},
    {"r.Background.Blur", "0.6", "settings.blurEnvironmentMap = true (u_EnvBlurNormalized 0.6)"},
    {"r.IBL.Resolution", "256", "iblSampler.textureSize"},
    {"r.IBL.SpecularSamples", "1024", "iblSampler.ggxSampleCount"},
    {"r.IBL.DiffuseSamples", "2048", "iblSampler.lambertianSampleCount"},
    // Plan F6 Task 2: Sample-Viewer sets TEXTURE_MAX_ANISOTROPY_EXT to the context's MAX_TEXTURE_MAX_ANISOTROPY_EXT
    // (module l. 2128, 2373-2379); refgen recorded 16 (tests/golden/ref/sample-viewer-f06/settings.json maxAnisotropy).
    {"r.Texture.MaxAnisotropy", "16", "settings.maxAnisotropy (MAX_TEXTURE_MAX_ANISOTROPY_EXT of refgen's Firefox)"},
    // Plan F6 Task 5: Sample-Viewer 1.1.0's u_SheenELUT is never uploaded (sheenELut.initialized = true, module
    // l. 20322; webGl.setTexture uploads only an uninitialized texture, l. 2181): the incomplete texture samples 0.
    {"r.IBL.SheenAlbedoLut", "0", "sheenELut.initialized = true: lut_sheen_E.png never uploaded, u_SheenELUT = 0"},
    // Plan F6b Task 3: a reference image has every splat and every SH degree.
    {"r.Splat.MaxSplats", "4194304", "Sample-Viewer 1.2.0 has no splat budget"},
    {"r.Splat.SHDegree", "3", "Sample-Viewer 1.2.0 evaluates every degree of the file"},
    // Plan F8 Task 1: Sample-Viewer has none of the F8 effects (the "legacy" list of tests/golden/f08/pins.json).
    {"r.TAA.Enable", "0", "Sample-Viewer has no TAA"},
    {"r.TAA.Samples", "8", "no effect without TAA"},
    {"r.TAA.HistoryWeight", "0.9", "no effect without TAA"},
    {"r.Bloom.Quality", "0", "Sample-Viewer has no bloom"},
    {"r.Bloom.Intensity", "0.04", "no effect without bloom"},
    {"r.ScreenPercentage", "100", "Sample-Viewer renders at the canvas size"},
    {"r.Upscaler.Mode", "None", "Sample-Viewer renders at the canvas size"},
    {"r.HDR.Force", "0", "Sample-Viewer tonemaps in the fragment shaders, before blending"},
    {"r.Upscale.Filter", "CatmullRom", "no effect at 100 %"},
    {"r.AO.Mode", "Material", "Sample-Viewer reads the glTF occlusion texture only"},
    {"r.Transmission.Splats", "0", "Sample-Viewer 1.2.0 shows no splats through transmission"},
    {"r.AO.Radius", "0.5", "no effect without SSAO"},
    {"r.AO.Intensity", "1", "no effect without SSAO"},
    {"r.IBL.DiffuseMode", "IrradianceMap", "Sample-Viewer samples the Lambertian prefiltered cube"},
    {"r.IBL.AssetLight", "0", "Sample-Viewer ignores EXT_lights_image_based"},
    {"r.Lighting.Clustered", "0", "Sample-Viewer loops over every light"},
    {"r.Instancing.Enable", "0", "Sample-Viewer draws every instance by itself (same pixels)"},
    {"r.Shadow.MergeCasters", "0", "reference mode has no shadows"},
};

} // namespace

uint32_t effectiveMaxAnisotropy(const rhi::DeviceCaps& caps) {
    const int32_t v = renderCVars().textureMaxAnisotropy->getInt();
    return std::clamp<uint32_t>(static_cast<uint32_t>(std::max(1, v)), 1u, std::max(1u, caps.maxSamplerAnisotropy));
}

LightingSettings effectiveLighting() {
    const RenderCVars& c = renderCVars();
    LightingSettings l;
    const bool reference = c.referenceMode->getBool();
    l.punctual = reference ? c.referencePunctual->getBool() : c.punctual->getBool();
    l.maxLights = static_cast<uint32_t>(std::max(0, c.maxLights->getInt()));
    l.specular = c.specular->getBool();
    l.shadows = !reference && c.shadowEnable->getBool();
    l.cascadeCount = static_cast<uint32_t>(std::clamp(c.cascadeCount->getInt(), 1, 4));
    l.shadowResolution = static_cast<uint32_t>(std::max(16, c.shadowResolution->getInt()));
    const std::string& f = c.shadowFilter->getString();
    l.pcf = f != "Hard";
    if (f != "Hard" && f != "PCF") {
        static std::string warned;
        if (warned != f) {
            ENG_LOG_WARN("r.Shadow.Filter '{}' is not Hard or PCF; PCF is used", f);
            warned = f;
        }
    }
    l.pointShadows = c.shadowPointLights->getBool();
    l.shadowDistance = std::max(0.01f, c.shadowDistance->getFloat());
    l.maxPointShadows = static_cast<uint32_t>(std::clamp(c.shadowMaxPointLights->getInt(), 0, 64));
    l.shadowCache = c.shadowCache->getBool();
    l.clustered = c.clustered->getBool();
    l.mergeCasters = c.mergeCasters->getBool();
    return l;
}

const RenderCVars& renderCVars() {
    static const RenderCVars cvars = [] {
        CVarRegistry& r = CVarRegistry::get();
        // Plan F5 Task 2: the sg.* cvars, the cvars of their rows and the K-F / §8 cvars are registered by
        // engine/settings (registerSettingsCVars), which also applies the rows and owns the sg.* listener.
        (void)settings::globalScalability();
        (void)interactivity::enabledFromCVars(); // plan F16 Task 6: r.Interactivity.Enable, of three capability rows
        const auto need = [&](const char* name) {
            CVar* v = r.find(name);
            ENG_ASSERT_MSG(v != nullptr, "settings cvar not registered");
            return v;
        };
        RenderCVars c{};
        c.referenceMode = r.find("r.ReferenceMode")
                              ? r.find("r.ReferenceMode")
                              : r.registerBool("r.ReferenceMode", false,
                                               "1 = reference mode (spec K-B): reproduce the glTF-Sample-Viewer settings "
                                               "of tests/golden/ref/sample-viewer/settings.json");
        const auto str = [&](const char* name, const char* def, const char* help) {
            return r.find(name) ? r.find(name) : r.registerString(name, def, help);
        };
        const auto flt = [&](const char* name, float def, const char* help, std::optional<float> mn,
                             std::optional<float> mx) {
            return r.find(name) ? r.find(name) : r.registerFloat(name, def, help, CVarFlags::None, mn, mx);
        };
        const auto integer = [&](const char* name, int32_t def, const char* help, int32_t mn, int32_t mx) {
            return r.find(name) ? r.find(name) : r.registerInt(name, def, help, CVarFlags::None, mn, mx);
        };
        c.environment = str("r.IBL.Environment", "Cannon_Exterior",
                            "IBL environment: a name (<assetDir>/environments/<name>.hdr), a .hdr path, or builtin");
        c.rotation = flt("r.IBL.Rotation", 90.0f, "IBL environment rotation about +Y, degrees", std::nullopt,
                         std::nullopt);
        c.intensity = flt("r.IBL.Intensity", 1.0f, "IBL intensity (u_EnvIntensity)", 0.0f, std::nullopt);
        c.resolution = need("r.IBL.Resolution");
        c.specularSamples = need("r.IBL.SpecularSamples");
        c.iblDiffuseMode = need("r.IBL.DiffuseMode");
        c.diffuseSamples = integer("r.IBL.DiffuseSamples", 2048, "Lambertian prefilter samples (lambertianSampleCount)",
                                   1, 65536);
        c.exposure = flt("r.Exposure", 1.0f, "Exposure factor before the tonemap (u_Exposure)", 0.0f, std::nullopt);
        c.tonemap = str("r.Tonemap", "PbrNeutral", "Tonemap operator: PbrNeutral | Aces | None");
        c.background = str("r.Background", "Environment",
                           "glTF scenes: Environment (the blurred IBL environment) or Color (r.Background.Color)");
        c.backgroundColor = str("r.Background.Color", "0,0,0",
                                "Background colour with r.Background=Color: r,g,b display values in [0, 1] "
                                "(sRGB-encoded)");
        c.backgroundBlur = flt("r.Background.Blur", 0.6f,
                               "Environment background blur, normalized (u_EnvBlurNormalized; LOD = blur x (mips - 1))",
                               0.0f, 1.0f);
        const auto boolean = [&](const char* name, bool def, const char* help) {
            return r.find(name) ? r.find(name) : r.registerBool(name, def, help);
        };
        c.iblAssetLight = boolean("r.IBL.AssetLight", true,
                                  "1 = a scene with an EXT_lights_image_based light is lit by it, in place of r.IBL.Environment and "
                                  "r.IBL.Rotation; 0 = the extension is ignored");
        // Lighting / shadows (plan F3 Task 7). Defaults = the sg.* level 3 rows of Config/DefaultScalability.ini.
        c.referencePunctual = boolean("r.ReferenceMode.Punctual", false,
                                      "Reference mode: draw KHR_lights_punctual lights (Sample-Viewer usePunctual; the "
                                      "references of tests/golden/ref/sample-viewer have it off)");
        c.punctual = boolean("r.Lighting.Punctual", true, "Normal mode: draw the scene's punctual lights");
        c.maxLights = need("r.Lighting.MaxLights");
        c.specular = need("r.Lighting.Specular");
        c.shadowEnable = need("r.Shadow.Enable");
        c.cascadeCount = need("r.Shadow.CascadeCount");
        c.shadowResolution = need("r.Shadow.MapResolution");
        c.shadowFilter = need("r.Shadow.Filter");
        c.shadowPointLights = need("r.Shadow.PointLights");
        c.shadowDistance = need("r.Shadow.Distance");
        c.shadowMaxPointLights = need("r.Shadow.MaxPointLights");
        c.shadowCache = need("r.Shadow.Cache");
        c.textureMaxAnisotropy = need("r.Texture.MaxAnisotropy");
        c.transmissionQuality = need("r.Transmission.Quality"); // plan F6 Task 7
        c.sgShadowQuality = need("sg.ShadowQuality");
        c.sgLightingQuality = need("sg.LightingQuality");
        // T0 deformation limits and the CPU deformer (plan F4 Task 4, spec K-E). A value above the shader constant
        // (T0_MAX_JOINTS 64, T0_MAX_MORPH_TARGETS 8) is clamped with a warning (CVar range).
        c.skinT0MaxJoints = r.find("r.Skin.T0MaxJoints")
                                ? r.find("r.Skin.T0MaxJoints")
                                : r.registerInt("r.Skin.T0MaxJoints", 64,
                                                "T0 skinning: skins with more joints take the CPU path (max 64 = "
                                                "T0_MAX_JOINTS)",
                                                CVarFlags::RequiresPipelineRebuild, 0, 64);
        c.morphT0MaxTargets = r.find("r.Morph.T0MaxTargets")
                                  ? r.find("r.Morph.T0MaxTargets")
                                  : r.registerInt("r.Morph.T0MaxTargets", 8,
                                                  "T0 morph targets: primitives with more targets take the CPU path "
                                                  "(max 8 = T0_MAX_MORPH_TARGETS)",
                                                  CVarFlags::RequiresPipelineRebuild, 0, 8);
        c.deformForceCpu = r.find("r.Deform.ForceCpu")
                               ? r.find("r.Deform.ForceCpu")
                               : r.registerBool("r.Deform.ForceCpu", false,
                                                "1 = skinning and morph targets on the CPU on every tier (parity tests)",
                                                CVarFlags::Cheat | CVarFlags::RequiresPipelineRebuild);
        // Animation (plan F4 Task 3).
        c.animationLoop = boolean("r.Animation.Loop", true,
                                  "Animation playback: 1 = t % duration (Sample-Viewer), 0 = t clamped to the duration");
        // Material extensions (plan F6 Task 3, spec §8): one bool per optional extension, RequiresPipelineRebuild.
        const auto material = [&](const char* name, const char* help) {
            return r.find(name) ? r.find(name)
                                : r.registerBool(name, true, help, CVarFlags::RequiresPipelineRebuild);
        };
        c.materialUnlit = material("r.Material.Unlit", "KHR_materials_unlit: 1 = unlit materials draw unlit (UNLIT key), "
                                                       "0 = as lit metallic-roughness materials");
        c.materialEmissiveStrength = material("r.Material.EmissiveStrength",
                                              "KHR_materials_emissive_strength: 1 = emissive x strength, 0 = strength 1");
        c.materialIor = material("r.Material.Ior", "KHR_materials_ior: 1 = f0 from the material's ior, 0 = ior 1.5 "
                                                   "(f0 0.04)");
        // Plan F6 Task 4: the LAYER / TRANS extensions (0 = the material renders as without the extension).
        c.materialClearcoat = material("r.Material.Clearcoat", "KHR_materials_clearcoat: 1 = on, 0 = off");
        c.materialSheen = material("r.Material.Sheen", "KHR_materials_sheen: 1 = on, 0 = off");
        c.materialSpecular = material("r.Material.Specular", "KHR_materials_specular: 1 = on, 0 = off");
        c.materialIridescence = material("r.Material.Iridescence", "KHR_materials_iridescence: 1 = on, 0 = off");
        c.materialAnisotropy = material("r.Material.Anisotropy", "KHR_materials_anisotropy: 1 = on, 0 = off");
        c.materialRetroreflection =
            material("r.Material.Retroreflection", "KHR_materials_retroreflection: 1 = on, 0 = off");
        c.materialVolume = material("r.Material.Volume", "KHR_materials_volume: 1 = on, 0 = off");
        c.materialDispersion = material("r.Material.Dispersion", "KHR_materials_dispersion: 1 = on, 0 = off");
        c.materialDiffuseTransmission =
            material("r.Material.DiffuseTransmission", "KHR_materials_diffuse_transmission: 1 = on, 0 = off");
        c.transmissionEnable = material("r.Transmission.Enable", "KHR_materials_transmission: 1 = on, 0 = off (no "
                                                                 "transmission pass)");
        c.transmissionSplats = boolean("r.Transmission.Splats", true,
                                       "1 = KHR_gaussian_splatting is visible through transmissive surfaces (a splat brighter "
                                       "than 1 in linear light is cut off there, as every surface is), 0 = it is not");
        // Plan F6 Task 5 (renamed from r.Material.SheenAlbedoLut in the Task 5 / 6 review: it is no per-extension
        // switch, and reference mode forces it): the sheen-E LUT is an IBL frame resource built with the Charlie IBL.
        c.iblSheenAlbedoLut =
            r.find("r.IBL.SheenAlbedoLut")
                ? r.find("r.IBL.SheenAlbedoLut")
                : r.registerBool("r.IBL.SheenAlbedoLut", true,
                                 "KHR_materials_sheen albedo scaling: 1 = u_SheenELUT from lut_sheen_E.png, 0 = "
                                 "u_SheenELUT samples 0 (glTF-Sample-Viewer 1.1.0 never uploads it; reference mode)",
                                 CVarFlags::RequiresPipelineRebuild);
        (void)splatCVars(); // plan F6b Task 3: r.Splat.*
        // Plan F8 Task 3 (PostChain.h), read every frame.
        c.hdrForce = boolean("r.HDR.Force", false,
                             "1 = render glTF scenes to a linear HDR target and tonemap in a pass of its own, with every "
                             "effect off (tests, diagnosis); 0 = only when an effect or r.ScreenPercentage needs it");
        c.upscaleFilter = str("r.Upscale.Filter", "CatmullRom",
                              "Filter from the render to the output size with r.ScreenPercentage below 100: CatmullRom | "
                              "Bilinear (T0: always bilinear); above 100 a box filter");
        c.instancing = boolean("r.Instancing.Enable", true,
                               "1 = opaque draws that differ in nothing but their matrices share one instanced draw, 0 = one "
                               "draw per instance (T0: always)");
        c.mergeCasters = boolean("r.Shadow.MergeCasters", true,
                                 "1 = the shadow atlas draws the rigid opaque casters from one merged buffer, a few index "
                                 "ranges per tile; 0 = one draw per caster and tile (T0: always)");
        c.clustered = need("r.Lighting.Clustered");
        c.taaEnable = need("r.TAA.Enable");
        c.taaSamples = integer("r.TAA.Samples", 8, "Length of the jitter sequence of r.TAA.Enable at 100 % screen percentage; a "
                                                   "smaller render size gets proportionally more", 1, 64);
        c.taaHistoryWeight = flt("r.TAA.HistoryWeight", 0.9f, "Weight of the last frames in r.TAA.Enable: higher = smoother, "
                                                               "slower to follow changes of the light; 0 = none", 0.0f, 0.98f);
        c.bloomQuality = need("r.Bloom.Quality");
        c.bloomIntensity = flt("r.Bloom.Intensity", 0.04f, "Share of the light that bloom spreads (r.Bloom.Quality), 0..1", 0.0f, 1.0f);
        c.screenPercentage = need("r.ScreenPercentage");
        c.upscalerMode = need("r.Upscaler.Mode");
        c.upscalerQuality = need("r.Upscaler.Quality");
        c.upscalerSharpness = need("r.Upscaler.Sharpness");
        c.upscalerMipBias = need("r.Upscaler.MipBias");
        c.upscalerFrameTimeMs = need("r.Upscaler.FrameTimeMs");
        c.upscalerDlssPreset = need("r.Upscaler.DLSS.Preset");
        c.upscalerFsrVersion = need("r.Upscaler.FSR.Version");
        c.aoMode = need("r.AO.Mode");
        c.aoRadius = flt("r.AO.Radius", 0.5f, "How far r.AO.Mode = SSAO looks for occluders, in world units", 0.001f, 1000.0f);
        c.aoIntensity = flt("r.AO.Intensity", 1.0f, "Strength of r.AO.Mode = SSAO: 0 = none, 1 = as measured", 0.0f, 8.0f);
        return c;
    }();
    return cvars;
}

MaterialSettings materialSettings() {
    const RenderCVars& c = renderCVars();
    MaterialSettings s;
    s.clearcoat = c.materialClearcoat->getBool();
    s.sheen = c.materialSheen->getBool();
    s.specular = c.materialSpecular->getBool();
    s.iridescence = c.materialIridescence->getBool();
    s.anisotropy = c.materialAnisotropy->getBool();
    s.retroreflection = c.materialRetroreflection->getBool();
    s.ior = c.materialIor->getBool();
    s.emissiveStrength = c.materialEmissiveStrength->getBool();
    s.unlit = c.materialUnlit->getBool();
    s.transmission = c.transmissionEnable->getBool();
    s.volume = c.materialVolume->getBool();
    s.dispersion = c.materialDispersion->getBool();
    s.diffuseTransmission = c.materialDiffuseTransmission->getBool();
    return s;
}

std::span<const ReferenceValue> referenceModeValues() {
    return kReference;
}

std::vector<std::string> applyReferenceMode() {
    const RenderCVars& c = renderCVars();
    std::vector<std::string> lines;
    if (!c.referenceMode->getBool()) {
        return lines;
    }
    CVarRegistry& r = CVarRegistry::get();
    for (const ReferenceValue& v : kReference) {
        CVar* cv = r.find(v.cvar);
        if (!cv || holds(*cv, v.value)) {
            continue;
        }
        const std::string before = valueText(*cv);
        const CVarSource was = cv->source();
        if (r.set(v.cvar, v.value, CVarSource::Code)) {
            lines.push_back(std::format("r.ReferenceMode: {} {} ({}) -> {} ({})", v.cvar, before, cvarSourceName(was),
                                        v.value, v.source));
            ENG_LOG_INFO("{}", lines.back());
        } else {
            lines.push_back(std::format("r.ReferenceMode: {} stays {} (set by {}, which outranks Code); reference "
                                        "value {}",
                                        v.cvar, before, cvarSourceName(was), v.value));
            ENG_LOG_WARN("{}", lines.back());
        }
    }
    return lines;
}

} // namespace eng::renderer
