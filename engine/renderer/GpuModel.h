#pragma once
// GPU upload of a ModelData (plan F3 Task 4): vertex / index / morph buffers per primitive, textures (TextureUpload:
// one texture per image and colour-space view), samplers, and the material constants of shaders/pbr/pbr.hlsl
// (bindings.hlsli Material cbuffer). Static after creation (rest pose); bind groups are made per pipeline by the
// passes (Passes.cpp), since a group belongs to a pipeline's layout.
//
// Vertex streams (pbr.hlsl VSInput; missing glTF attributes get the shader's documented defaults):
//   stream 0  PbrVertex: POSITION, NORMAL (lines / points without NORMAL: +Z), TANGENT (none: (1, 0, 0, 1); a normal map
//             gets MikkTSpace tangents from the loader), TEXCOORD0 / TEXCOORD1 (none: 0), COLOR0 (none: white). TEXCOORD0 / 1 hold the
//             UV sets that the primitive's material samples (UvStreams below), TEXCOORD_0 / 1 for most materials;
//   stream 1  skin (FG_SKIN): BLENDINDICES0 / 1 = JOINTS_0 / 1 (uint16 x 4 each), BLENDWEIGHT0 / 1 = WEIGHTS_0 / 1
//             (plan F4 Task 4: 8 influences; zero weights without JOINTS_1; T0 with morph targets binds set 0 only);
//   stream 2  T0 morph (FG_MORPH, TIER 0): MORPH_POSITION0..7 = position deltas of the first 8 targets (a primitive
//             with more takes the CPU path, Deform.h);
//   storage   T1/T2 morph: morphDeltas = [(t * vertexCount + v) * stride + k] (float4), stride 3: k = 0 position,
//             1 normal, 2 tangent; stride 5 (TEXCOORD / COLOR_0 deltas, plan F4 Task 4): also k = 3 (uv0.xy, uv1.xy),
//             k = 4 colour.
#include "MaterialSlots.h"
#include "Permutation.h"
#include "RenderSettings.h"
#include "TextureUpload.h"
#include "asset/GltfLoader.h"
#include "asset/ModelData.h"
#include "rhi/Rhi.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace eng::renderer {

// bindings.hlsli cbuffer layouts (float4 / uint4 / float4x4 members only: HLSL, SPIR-V and std140 agree; sizes are
// checked against the shader reflection when pipelines are made).
struct MaterialCB {
    float baseColorFactor[4];
    float emissiveFactor[4];
    float pbrParams[4];   // metallic, roughness, normal scale, occlusion strength
    float alphaParams[4]; // alphaCutoff
    uint32_t materialFlags[4]; // alphaMode (0 OPAQUE, 1 MASK, 2 BLEND), doubleSided, has normal texture
    uint32_t texCoordSets[4];  // base colour, metallic-roughness, normal, occlusion: UvStreams input (0 / 1)
    uint32_t texCoordSets2[4]; // emissive
    float uvTransform[10][4];
    // Plan F6 Task 3: x = 1: KHR_materials_ior (getIorInfo) with r.Material.Ior = 1; y..w reserved 0.
    uint32_t materialFlags2[4];
    // Plan F6 Task 3: x = KHR_materials_emissive_strength (1 without it or with r.Material.EmissiveStrength = 0),
    // y = KHR_materials_ior ior (used when materialFlags2.x = 1), z / w reserved 0.
    float extParams0[4];
};
// The TEXCOORD sets in PbrVertex::uv0 / uv1 (and in the uv0 / uv1 morph deltas) of a primitive drawn with a material. The
// shaders have two UV inputs, the glTF minimum; a material that samples TEXCOORD_2 or 3 gets those sets in the inputs it
// leaves free. Its texCoordSets constants hold the input (0 / 1), not n of TEXCOORD_n. A material that samples more than
// two sets keeps the first two in texture order (base colour, metallic-roughness, normal, occlusion, emissive, then the
// extension slots); the other textures are sampled with input 0 and a warning names each (never silently).
struct UvStreams {
    std::array<uint32_t, 2> set{0, 1};
    // The input that holds TEXCOORD_`texCoord`; -1: none.
    int stream(uint32_t texCoord) const { return texCoord == set[0] ? 0 : texCoord == set[1] ? 1 : -1; }
};
UvStreams uvStreams(const asset::Material* material); // nullptr = the glTF default material
// KHR_texture_transform (plan F6 Task 2): the two MaterialCB::uvTransform rows of a texture, Sample-Viewer
// updateTextureTransforms: M = T(offset) * R(rotation) * S(scale) with R = mat3(c, -s, 0, s, c, 0, 0, 0, 1) (gl-matrix,
// column-major), so uv' = (c sx u + s sy v + ox, -s sx u + c sy v + oy); sin / cos in double as JavaScript. Without the
// extension the identity rows.
void uvTransformRows(const asset::TextureTransform& t, float r0[4], float r1[4]);
// Plan F6 Task 3: MaterialCB::materialFlags2 / extParams0 of `m` with its (posed) emissive strength and ior: the
// strength when the material has KHR_materials_emissive_strength and r.Material.EmissiveStrength = 1, else 1; the ior
// flag and value when it has KHR_materials_ior and r.Material.Ior = 1, else off (f0 0.04).
// Plan F6 Task 3 review (Review Focus 1): a posed value (KHR_animation_pointer) is not range-checked by the loader or
// the validator, so the values in use are clamped here, where they enter the cbuffer: emissive strength to
// [0, kMaxEmissiveStrength] (NaN: 1), ior to exactly 0 or >= 1 as the loader rule (finite values in (-inf, 1) other than
// 0: 1; NaN / inf: 1.5). Returns the kClamped* bits of the values it changed (only those in use) for the caller's
// once-per-material warning.
inline constexpr float kMaxEmissiveStrength = 65504.0f; // the largest finite fp16: no inf in a half-float HDR target
inline constexpr uint32_t kClampedEmissiveStrength = 1u;
inline constexpr uint32_t kClampedIor = 2u;
float clampEmissiveStrength(float emissiveStrength);
float clampIor(float ior);
uint32_t materialExtensionParams(const asset::Material& m, float emissiveStrength, float ior, MaterialCB& cb);
// The warning line for the kClamped* bits of material `index` (the values before the clamp).
std::string materialClampWarning(int index, uint32_t clamped, float emissiveStrength, float ior);
// Plan F6 Task 4: cbuffer MaterialExt (shaders/pbr/material_ext.hlsli, register b11 space2; float4 / uint4 only), bound
// with the LAYER / TRANS feature groups. Extension texture slots (TEX_EXT_* order) and their samplers below.
// Plan F6 Task 6: slot 14 = KHR_materials_retroreflection.retroreflectionTexture (not in the plan's Task 4 slot list;
// appended so the TRANS slots keep their indices). It shares the anisotropy sampler (LAYER1_TRANS1 already binds the
// D3D11 maximum of 16 samplers per stage).
// A material whose extension textures share a sampler slot but not the glTF sampler uses the 7 slots as a list of its
// distinct samplers (extFlags.z = 1), each texture with its own: up to 7 distinct ones with both groups, 5 with LAYER only
// (11 textures), 4 with TRANS only (all of its textures). Past that a texture gets the first sampler, with a warning.
// kExtSlots: MaterialSlots.h.
inline constexpr uint32_t kExtSamplers = 7; // clearcoat, sheen, specular, iridescence, anisotropy (+ retroreflection),
                                            // transmission (+ thickness), diffuse transmission
struct MaterialExtCB {
    uint32_t extFlags[4];            // x: kExt* bits below; y: has-texture bit per extension slot; z = 1: samplers by index
                                     // (texCoordSetsExt), 0: one per extension; w reserved 0
    float clearcoat[4];              // factor, roughnessFactor, normal scale, -
    float sheen[4];                  // colour rgb, roughnessFactor
    float specular[4];               // colour rgb, factor
    float iridescence[4];            // factor, ior, thicknessMin, thicknessMax
    float anisotropy[4];             // strength, rotation, -, -
    float transmission[4];           // factor, dispersion, thicknessFactor, attenuationDistance (inf -> 0 = none)
    float attenuation[4];            // attenuationColor rgb, -
    float diffuseTransmission[4];    // colour rgb, factor
    float retroreflection[4];        // retroreflectionFactor, -, -, - (plan F6 Task 6, README "Extending Materials")
    float uvTransformExt[30][4];     // 15 extension slots x 2 rows (TEX_EXT_* order of material_ext.hlsli)
    uint32_t texCoordSetsExt[4][4];  // 15 slots, 4 per uint4: UvStreams input | extSamplers index << 8
};
static_assert(sizeof(MaterialExtCB) == 704);
enum ExtBit : uint32_t { kExtClearcoat = 1, kExtSheen = 2, kExtSpecular = 4, kExtIridescence = 8, kExtAnisotropy = 16,
                         kExtRetroreflection = 32, kExtTransmission = 64, kExtVolume = 128, kExtDispersion = 256,
                         kExtDiffuseTransmission = 512 };
inline constexpr uint32_t kExtLayerBits =
    kExtClearcoat | kExtSheen | kExtSpecular | kExtIridescence | kExtAnisotropy | kExtRetroreflection;
inline constexpr uint32_t kExtTransBits = kExtTransmission | kExtVolume | kExtDispersion | kExtDiffuseTransmission;
// The kExt* bits of a material: each extension it has whose r.Material.* / r.Transmission.Enable switch is on.
uint32_t materialExtBits(const asset::Material& m, const MaterialSettings& s);
// Plan F6 Task 4 review: the kExt* bits whose r.Material.* / r.Transmission.Enable switch is on (materialExtBits(m, s)
// = materialExtBits(m, MaterialSettings{}) & materialExtSwitches(s)).
uint32_t materialExtSwitches(const MaterialSettings& s);
// MaterialKeyBits of a material from its kExt* bits with every switch on (`extBits`) and its KHR_materials_unlit flag:
// the one rule of materialKeyBits(m, s) below, shared with the resolver's group drop (AssetUsage::materialExtensions).
MaterialKeyBits materialKeyBits(uint32_t extBits, bool unlit, const MaterialSettings& s);
// MaterialKeyBits from the material and the r.Material.* / r.Transmission.Enable cvars:
//   layer = any of the LAYER bits set; transmission = any of the TRANS bits set; unlit wins over both (exclusive).
MaterialKeyBits materialKeyBits(const asset::Material& m, const MaterialSettings& s);
// Plan F10 Task 14: the texture slots of a material without a device. The handles are numbers: equal ones for the same image in
// the same colour space, and for samplers with the same values. fitMaterial() works with these for the draws and for the
// capability rows; GpuMaterial::packed has the real handles in the same way.
MaterialSlots materialSlots(const asset::ModelData& model, const asset::Material& m);

inline constexpr uint32_t kObjectUnlit = 1u;       // ObjectCB::morphInfo[3] bits (shaders/common/bindings.hlsli)
inline constexpr uint32_t kObjectNoNormalMap = 2u;
inline constexpr uint32_t kObjectFlatNormal = 4u; // GpuPrimitive::flatNormal (plan F4 Task 6)
struct ObjectCB {
    float world[16];
    float normalMatrix[16];
    uint32_t morphInfo[4]; // active targets, vertex count, morph delta stride (3 / 5), w = kObjectUnlit | kObjectNoNormalMap
    float morphWeights[2][4];
};
struct FrameCB {
    float viewProj[16];
    float envRotation[16];
    float cameraPosition[4];
    float iblParams[4]; // exposure, environment intensity, specular mip count
    uint32_t frameFlags[4]; // x = 1: gamma 2.2 output encode (UNORM target), y = tonemap operator; plan F6 Task 7:
                            // z = the transmission target (transmissionFrameFlags: edge in bits 0..15, bit 16 =
                            // approximate blur; 0 = none), w = 1: LINEAR_OUTPUT (the transmission pass)
    float shIrradiance[9][4]; // plan F8 Task 9: IblSh.h, 0 without r.IBL.DiffuseMode = SH
    uint32_t featureFlags[4]; // x bit 0 = SH irradiance, bit 1 = SSAO, bit 2 = clustered lighting
    float clusterScale[4];    // tile size in pixels (x, y), depth slice scale, bias
    uint32_t clusterDim[4];   // clusters per axis, lights in the scene list
    float aoScale[4];         // 1 / render width, 1 / render height
};
struct SkyCB {
    float cameraToWorld[16];
    float rayParams[4];
    float outputParams[4];
    uint32_t outputFlags[4];
};
static_assert(sizeof(MaterialCB) == 304 && sizeof(ObjectCB) == 176 && sizeof(FrameCB) == 176 + 144 + 64 && sizeof(SkyCB) == 112);

struct PbrVertex {
    float position[3];
    float normal[3];
    float tangent[4];
    float uv0[2];
    float uv1[2];
    float color[4];
};
struct SkinVertex {
    uint16_t joints[8]; // JOINTS_0, JOINTS_1 (plan F4 Task 4)
    float weights[8];   // WEIGHTS_0, WEIGHTS_1 (zeros without JOINTS_1)
};
static_assert(sizeof(SkinVertex) == 48);
inline constexpr uint32_t kT0MaxMorphTargets = 8; // bindings.hlsli T0_MAX_MORPH_TARGETS
inline constexpr uint32_t kT0MaxJoints = 64;      // bindings.hlsli T0_MAX_JOINTS

struct GpuPrimitive {
    rhi::BufferHandle vertices, skin, morphAttributes, morphDeltas, indices;
    uint32_t indexCount = 0;
    uint32_t vertexCount = 0;
    rhi::PrimitiveTopology topology = rhi::PrimitiveTopology::TriangleList;
    bool triangles = true;
    bool skinned = false;          // JOINTS_0 + WEIGHTS_0 present
    uint32_t targetCount = 0;      // morph targets (T0: <= 8 uploaded)
    bool tangentDeltas = false;
    uint32_t morphStride = 3;      // T1/T2 float4s per target vertex (5 with TEXCOORD / COLOR_0 deltas)
    // POINTS / LINES (Sample-Renderer renderer.js NOT_TRIANGLE): without NORMAL drawn unlit (emissive + base colour),
    // with NORMAL but no TANGENT the normal texture is ignored.
    bool unlitNoNormal = false;
    bool ignoreNormalMap = false;
    // Plan F4 Task 6: a skinned / morphed triangle primitive without NORMAL (the loader's flat normals are rest-pose
    // face normals): the pixel stage takes the deformed face normal from screen derivatives, as Sample-Renderer's
    // getNormalInfo without HAS_NORMAL_VEC3 (cross(dFdx(v_Position), dFdy(v_Position))). Static primitives keep the
    // loader's flat normals (the same face normal: F2 / F3 renders unchanged).
    bool flatNormal = false;
    int material = -1;             // -1 = the glTF default material
    asset::Bounds bounds;
};

struct GpuMaterial {
    MaterialCB constants{};
    rhi::BufferHandle cbuffer;
    // baseColor, metallicRoughness, normal, occlusion, emissive (TEX_* order of bindings.hlsli)
    std::array<rhi::TextureHandle, 5> textures{};
    std::array<rhi::SamplerHandle, 5> samplers{};
    // Plan F6 Task 4: the MaterialExt constants and the extension textures (TEX_EXT_* order; 1 x 1 defaults: white,
    // the clearcoat normal flat (0.5, 0.5, 1)) and samplers (one per extension, or the material's distinct samplers:
    // kExtSamplers above).
    MaterialExtCB ext{};
    rhi::BufferHandle extCbuffer;
    std::array<rhi::TextureHandle, kExtSlots> extTextures{};
    std::array<rhi::SamplerHandle, kExtSamplers> extSamplers{};
    // Plan F10 Task 14: the feature groups of its draws on this device (fitMaterial). With one of them on a device that has
    // packed slots: the units (one without a texture has the white one, as every binding needs a resource) and their cbuffer.
    MaterialKeyBits key;
    PackedMaterial packed;
    rhi::BufferHandle slotsCbuffer;
    asset::AlphaMode alphaMode = asset::AlphaMode::Opaque;
    bool doubleSided = false;
};

class GpuModel {
public:
    // `tier` = the device's (Vulkan T2 storage-buffer morph, D3D11 T1, T0 vertex-attribute morph).
    // Plan F6 Task 8: `variant` = the KHR_materials_variants selection (-1 = the glTF default materials): each
    // primitive's GpuPrimitive::material is its mapping for that variant when it has one, else its own material.
    static Result<std::unique_ptr<GpuModel>> create(rhi::IDevice& device, const asset::ModelData& model,
                                                    std::vector<asset::Diagnostic>& diags, int variant = -1,
                                                    double* textureMs = nullptr); // + the time of the textures
    ~GpuModel();
    GpuModel(const GpuModel&) = delete;
    GpuModel& operator=(const GpuModel&) = delete;

    const std::vector<std::vector<GpuPrimitive>>& meshes() const { return meshes_; } // [mesh][primitive]
    const GpuMaterial& material(int index) const;                                    // -1 = default material
    // Plan F6 Task 2 review: the anisotropy the samplers were built with (effectiveMaxAnisotropy at init).
    uint32_t samplerAnisotropy() const { return samplerAnisotropy_; }
    // Plan F9 Task 8: makes a second set of samplers with SamplerDesc::mipLodBias = `bias` and destroys the one before; 0 =
    // only the samplers of the materials. True: it changed, so bind groups with biased() samplers must be made again.
    Result<bool> setMipBias(float bias);
    rhi::SamplerHandle biased(rhi::SamplerHandle sampler) const; // the same without a bias

private:
    explicit GpuModel(rhi::IDevice& d) : dev_(d) {}
    Result<void> init(const asset::ModelData& model, std::vector<asset::Diagnostic>& diags, int variant, double& textureMs);
    template <class H>
    H keep(H h) {
        owned_.push_back(h);
        return h;
    }
    Result<rhi::BufferHandle> buffer(std::span<const std::byte> data, rhi::BufferUsage usage, const std::string& name);

    rhi::IDevice& dev_;
    std::vector<rhi::Handle> owned_;
    std::vector<std::vector<GpuPrimitive>> meshes_;
    std::vector<GpuMaterial> materials_;
    GpuMaterial defaultMaterial_;
    uint32_t samplerAnisotropy_ = 1;
    struct Sampler {
        rhi::SamplerDesc desc;
        rhi::SamplerHandle plain, biased; // biased: null without a bias
    };
    std::vector<Sampler> samplers_;
    float mipBias_ = 0.0f;
};

} // namespace eng::renderer
