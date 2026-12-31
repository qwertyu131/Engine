#pragma once
// Renderer cvars of the glTF passes (plan F3 Task 5, spec §8 / K-B / K-F) and reference mode.
//
//   r.ReferenceMode       bool    0     1 = reproduce tests/golden/ref/sample-viewer/settings.json (spec K-B)
//   r.IBL.Environment     string  Cannon_Exterior   a name (<assetDir>/environments/<name>.hdr), a .hdr path, or
//                                       "builtin" (the deterministic sky / ground gradient of builtin:pbr-spheres)
//   r.IBL.Rotation        float   90    environment rotation about +Y in degrees (Sample-Viewer environmentRotation)
//   r.IBL.Intensity       float   1     u_EnvIntensity (iblIntensity x iblIntensityScale, the scale is 1: FLOAT path)
//   r.IBL.Resolution      int     256   iblSampler.textureSize (K-F); a power of two
//   r.IBL.SpecularSamples int     1024  iblSampler.ggxSampleCount (K-F)
//   r.IBL.DiffuseSamples  int     2048  iblSampler.lambertianSampleCount
//   r.IBL.AssetLight      bool    1     (plan F8 Task 9) a scene with an EXT_lights_image_based light is lit by it (cube,
//                                       coefficients, rotation; its intensity x r.IBL.Intensity) in place of
//                                       r.IBL.Environment, .Rotation and .DiffuseMode; reference mode forces 0
//   r.Exposure            float   1     u_Exposure
//   r.Tonemap             string  PbrNeutral   PbrNeutral | Aces | None (shaders/post/tonemap.hlsl)
//   r.Background          string  Environment  Environment (the blurred environment) | Color (r.Background.Color)
//   r.Background.Color    string  0,0,0        display colour r,g,b in [0, 1] for r.Background=Color
//   r.Background.Blur     float   0.6   u_EnvBlurNormalized (Sample-Viewer blurEnvironmentMap: 0.6 on, 0 off)
//
// Lighting and shadows (plan F3 Task 7, spec K-F; the sg.* table sets most of them, Config/DefaultScalability.ini).
// Plan F5 Task 2: the sg.* cvars, the cvars their rows name (below and the K-F / §8 cvars of the groups) and the
// table itself live in engine/settings (settings/Scalability.h); renderCVars() reads them from there:
//   r.ReferenceMode.Punctual bool  0     reference mode draws KHR_lights_punctual only when 1 (the settings.json
//                                        usePunctual of the references it is compared with)
//   r.Lighting.Punctual   bool    1     normal mode: draw the scene's punctual lights
//   r.Lighting.MaxLights  int     64    lights per object (forward light loop); T0 caps it at 8, T1 / T2 at 64; on a
//                                       T0 device Renderer::create sets 8 at CVarSource::PlatformIni (plan F4 Task 1)
//   r.Lighting.Specular   bool    1     punctual specular lobe (0: diffuse only)
//   r.Shadow.Enable       bool    1     normal-mode shadows (reference mode never draws shadows: Sample-Viewer has none)
//   r.Shadow.CascadeCount int     3     directional light cascades, 1..4
//   r.Shadow.MapResolution int    2048  shadow map tile edge (texels)
//   r.Shadow.Filter       string  PCF   Hard | PCF (3 x 3)
//   r.Shadow.PointLights  bool    1     point lights cast (cube) shadows
//   r.Shadow.Distance     float   100   directional shadows reach this far from the camera (world units)
//   r.Shadow.MaxPointLights int   10    (plan F5 Task 5) point lights that cast shadows: the N with the largest
//                                       intensity / max(distance to the camera, 0.1)^2 (Shadows.h); 0..64
//   r.Shadow.Cache        bool    1     (plan F5 Task 5; default 1 from plan F6 Task 1) re-render a shadow tile only when its key changes (Passes.h);
//                                       a cached frame is byte-identical to an uncached one
//   sg.ShadowQuality      int     3     0..4, sets the r.Shadow.* row of the scalability table
//   sg.LightingQuality    int     3     0..4, sets r.Lighting.* / r.IBL.Resolution / SpecularSamples / DiffuseMode, r.AO.Mode
// RequiresPipelineRebuild (plan F5 Task 2; plan Task 3 rebuilds the scene's model renderer): r.Deform.ForceCpu,
// r.Skin.T0MaxJoints, r.Morph.T0MaxTargets.
// Material extensions (plan F6 Task 3; spec §8 "one cvar per optional extension"): bool, default 1,
// RequiresPipelineRebuild, no scalability group, never forced by reference mode; 0 renders the material as without the
// extension (Sample-Viewer enabledExtensions):
//   r.Material.Unlit            KHR_materials_unlit (the UNLIT1 key)
//   r.Material.EmissiveStrength KHR_materials_emissive_strength (strength 1)
//   r.Material.Ior              KHR_materials_ior (f0 0.04)
// Plan F6 Task 4: the other ten (the LAYER / TRANS feature groups; each clears its extension's bit, a group whose bits
// are all off leaves the key): r.Material.Clearcoat, .Sheen, .Specular, .Iridescence, .Anisotropy, .Retroreflection,
// .Volume, .Dispersion, .DiffuseTransmission, r.Transmission.Enable. MaterialSettings below reads all thirteen.
//
// Reference mode forces the settings.json values (referenceModeValues) at CVarSource::Code; every cvar it changes is
// logged with its previous value and source. A Console-set value outranks Code (spec §8) and cannot be forced: that is
// logged as a warning. Punctual lights and shadows are not forced through cvars (that would leave normal mode without
// them after reference mode is turned off): effectiveLighting() derives them from r.ReferenceMode.
#include <engine/CVar.h>

#include <cstdint>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eng::rhi {
struct DeviceCaps;
}

namespace eng::renderer {

struct RenderCVars {
    CVar* referenceMode;
    CVar* environment;
    CVar* rotation;
    CVar* intensity;
    CVar* resolution;
    CVar* specularSamples;
    CVar* diffuseSamples;
    CVar* iblDiffuseMode;    // plan F8 Task 9
    CVar* iblAssetLight;     // r.IBL.AssetLight
    CVar* exposure;
    CVar* tonemap;
    CVar* background;
    CVar* backgroundColor;
    CVar* backgroundBlur;
    CVar* referencePunctual;
    CVar* punctual;
    CVar* maxLights;
    CVar* specular;
    CVar* shadowEnable;
    CVar* cascadeCount;
    CVar* shadowResolution;
    CVar* shadowFilter;
    CVar* shadowPointLights;
    CVar* shadowDistance;
    CVar* shadowMaxPointLights; // r.Shadow.MaxPointLights (plan F5 Task 5)
    CVar* shadowCache;          // r.Shadow.Cache (plan F5 Task 5)
    CVar* textureMaxAnisotropy; // r.Texture.MaxAnisotropy (plan F6 Task 2)
    CVar* transmissionQuality;  // r.Transmission.Quality (plan F6 Task 7: read per frame, Transmission.h)
    CVar* sgShadowQuality;
    CVar* sgLightingQuality;
    CVar* skinT0MaxJoints;   // r.Skin.T0MaxJoints (plan F4 Task 4): T0 uniform-array skinning limit, <= 64
    CVar* morphT0MaxTargets; // r.Morph.T0MaxTargets: T0 vertex-attribute morph limit, <= 8
    CVar* deformForceCpu;    // r.Deform.ForceCpu (Cheat): the CPU deformer on any tier (parity tests)
    CVar* animationLoop; // r.Animation.Loop (plan F4 Task 3): 1 = t % duration (Sample-Viewer), 0 = clamped
    CVar* materialUnlit;            // r.Material.Unlit (plan F6 Task 3)
    CVar* materialEmissiveStrength; // r.Material.EmissiveStrength
    CVar* materialIor;              // r.Material.Ior
    // Plan F6 Task 4.
    CVar* materialClearcoat;
    CVar* materialSheen;
    CVar* materialSpecular;
    CVar* materialIridescence;
    CVar* materialAnisotropy;
    CVar* materialRetroreflection;
    CVar* materialVolume;
    CVar* materialDispersion;
    CVar* materialDiffuseTransmission;
    CVar* transmissionEnable; // r.Transmission.Enable
    CVar* transmissionSplats; // r.Transmission.Splats (plan F8 Task 11, Transmission.h)
    // Plan F6 Task 5: r.IBL.SheenAlbedoLut (bool, 1, RequiresPipelineRebuild; r.Material.SheenAlbedoLut before the Task
    // 5 / 6 review, not a per-extension switch): 1 = u_SheenELUT is
    // engine/renderer/data/lut_sheen_E.png; 0 = it samples 0 (albedoSheenScaling = 1), as glTF-Sample-Viewer 1.1.0
    // renders it: its environment loader marks the PNG texture `initialized` (module l. 20322, a copy of the iblSampler
    // textures' line), so webGl.setTexture never uploads it and the incomplete texture samples 0. Reference mode forces 0.
    CVar* iblSheenAlbedoLut;
    CVar* hdrForce;      // r.HDR.Force (plan F8 Task 3, PostChain.h): 1 = the HDR path with every effect off
    CVar* upscaleFilter; // r.Upscale.Filter: CatmullRom | Bilinear (T0: always bilinear)
    CVar* instancing;    // r.Instancing.Enable (plan F8 Task 7, InstanceBatches.h)
    CVar* clustered;     // r.Lighting.Clustered (plan F8 Task 8, Clusters.h)
    CVar* mergeCasters;  // r.Shadow.MergeCasters (plan F8 Task 8, Shadows.h)
    // Plan F8: registered by engine/settings.
    CVar* taaEnable;
    CVar* taaSamples;       // r.TAA.Samples, registered here (plan F8 Task 5)
    CVar* taaHistoryWeight; // r.TAA.HistoryWeight
    CVar* bloomQuality;
    CVar* bloomIntensity; // r.Bloom.Intensity, registered here (plan F8 Task 6)
    CVar* screenPercentage;
    CVar* upscalerMode; // r.Upscaler.* (plan F9 Task 8, UpscalePass.h)
    CVar* upscalerQuality;
    CVar* upscalerSharpness;
    CVar* upscalerMipBias;
    CVar* upscalerFrameTimeMs;
    CVar* upscalerDlssPreset;
    CVar* upscalerFsrVersion;
    CVar* aoMode;      // r.AO.Mode (plan F8 Task 10, Ssao.h)
    CVar* aoRadius;    // r.AO.Radius, registered here
    CVar* aoIntensity; // r.AO.Intensity
};

// Plan F6 Task 4: the per-extension switches of the frame (true = the extension renders when the material has it).
struct MaterialSettings {
    bool clearcoat = true, sheen = true, specular = true, iridescence = true, anisotropy = true, retroreflection = true;
    bool ior = true, emissiveStrength = true, unlit = true;
    bool transmission = true, volume = true, dispersion = true, diffuseTransmission = true;
};
MaterialSettings materialSettings(); // the thirteen cvars through renderCVars()
// Registers the cvars on the first call (process-wide registry).
const RenderCVars& renderCVars();

// Tonemap operator (Tonemap.cpp): the shader code of Frame.frameFlags.y.
enum class TonemapOp : uint32_t { PbrNeutral = 0, Aces = 1, None = 2 };
std::optional<TonemapOp> parseTonemap(std::string_view name);
// r.Tonemap, PbrNeutral with a warning (once per bad value) when it names no operator.
TonemapOp tonemapFromCVar();
// The operators of shaders/post/tonemap.hlsl on the CPU, without exposure and output encoding, and their inverse (the same
// code as shaders/common/tonemap.hlsli). `display` is linear. toneMap(inverseToneMap(d)) = d, except that PbrNeutral has no
// finite inverse at 1 (clamped to 0.995) and never makes a bright saturated colour: such a d is darkened to the brightest one
// of its hue and saturation that the operator can make.
std::array<float, 3> toneMap(std::array<float, 3> color, TonemapOp op);
std::array<float, 3> inverseToneMap(std::array<float, 3> display, TonemapOp op);

struct ReferenceValue {
    std::string_view cvar;
    std::string_view value;
    std::string_view source; // the settings.json key / Sample-Renderer constant it reproduces
};
std::span<const ReferenceValue> referenceModeValues();

// Punctual lights / shadows of the next frame (plan F3 Task 7): r.Lighting.* / r.Shadow.* in normal mode; in reference
// mode punctual = r.ReferenceMode.Punctual and no shadows.
struct LightingSettings {
    bool punctual = true;
    uint32_t maxLights = 64;
    bool specular = true;
    bool shadows = true;
    uint32_t cascadeCount = 3;
    uint32_t shadowResolution = 2048;
    bool pcf = true;
    bool pointShadows = true;
    float shadowDistance = 100.0f;
    uint32_t maxPointShadows = 10; // r.Shadow.MaxPointLights (plan F5 Task 5)
    bool shadowCache = true;       // r.Shadow.Cache (plan F5 Task 5; default 1 from plan F6 Task 1)
    bool clustered = false;        // r.Lighting.Clustered (plan F8 Task 8, Clusters.h); T1 / T2
    bool mergeCasters = true;      // r.Shadow.MergeCasters (plan F8 Task 8, Shadows.h); T1 / T2
};
LightingSettings effectiveLighting();

// Plan F6 Task 2: the sampler anisotropy of glTF samplers with LINEAR mag and *_MIPMAP_LINEAR min (Sample-Viewer
// gltfWebGl.setSampler, module l. 2373-2379): min(r.Texture.MaxAnisotropy, caps.maxSamplerAnisotropy), 1 = off. Every
// other sampler (NEAREST mag, no / nearest mip filter, and the renderer's own IBL / LUT / shadow samplers) stays at 1.
uint32_t effectiveMaxAnisotropy(const rhi::DeviceCaps& caps);

// With r.ReferenceMode = 1: sets every referenceModeValues() entry at CVarSource::Code. Returns one line per cvar it
// changed ("r.Exposure 2 (CommandLine) -> 1") or could not change (Console); empty with r.ReferenceMode = 0.
std::vector<std::string> applyReferenceMode();

} // namespace eng::renderer
