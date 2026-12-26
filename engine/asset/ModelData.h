#pragma once
// CPU glTF model (plan F3 Task 2): plain data, no GPU types. GltfLoader.cpp fills it from fastgltf's parse;
// every vertex stream is decoded (normalized integers and sparse accessors resolved) and bounds-checked.
//
// Conventions:
//   - matrices are column-major float[16] (glTF order); quaternions (x, y, z, w);
//   - indices into the arrays of ModelData, -1 = none;
//   - every primitive has a uint32 index list (generated 0..n-1 when the file has none); LINE_LOOP and
//     TRIANGLE_FAN are converted to LineList / TriangleList here, so Topology has no loop / fan;
//   - streams are either empty (attribute absent) or exactly vertexCount long.
#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace eng::asset {

using Vec2 = std::array<float, 2>;
using Vec3 = std::array<float, 3>;
using Vec4 = std::array<float, 4>;
using Mat4 = std::array<float, 16>; // column-major

enum class Topology : uint8_t { PointList, LineList, LineStrip, TriangleList, TriangleStrip };

struct Bounds {
    Vec3 min{0.0f, 0.0f, 0.0f};
    Vec3 max{0.0f, 0.0f, 0.0f};
    bool valid = false; // false for an empty primitive
};

inline constexpr uint32_t kMaxTexCoords = 4; // TEXCOORD_0..3 kept; more are ignored with a warning

// Morph target deltas (each empty or vertexCount long).
struct MorphTarget {
    std::vector<Vec3> position;
    std::vector<Vec3> normal;
    std::vector<Vec3> tangent;
    // Plan F4 Task 4: TEXCOORD_0..3 and COLOR_0 deltas (a VEC3 colour delta gets alpha delta 0).
    std::array<std::vector<Vec2>, kMaxTexCoords> texCoord;
    std::vector<Vec4> color0;
};

// KHR_gaussian_splatting (plan F6b Task 1, Splats.cpp): the decoded splats of one primitive. Every value is finite and in
// range (hostile data is clamped or dropped with a warning).
enum class SplatColorSpace : uint8_t { SrgbRec709Display, LinRec709Display };
struct SplatCloud { // one per splat primitive, file order (through the index list), every array `count` long
    uint32_t count = 0;
    int shDegree = 0; // 0..3
    SplatColorSpace colorSpace = SplatColorSpace::SrgbRec709Display;
    std::vector<Vec3> position;
    std::vector<std::array<float, 6>> covariance; // C * C^T, local space: xx, xy, xz, yy, yz, zz
    std::vector<float> opacity;                   // [0, 1]; 0 = dropped at load
    std::vector<float> importance;                // opacity * (sx * sy + sy * sz + sz * sx)
    std::vector<Vec3> sh; // count * (shDegree + 1)^2, splat-major, coefficients in README order (degree, then order m)
};

struct Primitive {
    Topology topology = Topology::TriangleList;
    uint32_t vertexCount = 0;
    std::vector<Vec3> position;
    std::vector<Vec3> normal;
    std::vector<Vec4> tangent; // xyz + handedness w (+-1)
    std::array<std::vector<Vec2>, kMaxTexCoords> texCoord;
    std::vector<Vec4> color0;  // VEC3 colours get alpha 1
    std::array<std::vector<std::array<uint16_t, 4>>, 2> joints; // JOINTS_0 / JOINTS_1
    std::array<std::vector<Vec4>, 2> weights;                   // WEIGHTS_0 / WEIGHTS_1
    std::vector<uint32_t> indices;
    std::vector<MorphTarget> targets;
    int material = -1; // -1 = the glTF default material
    // KHR_materials_variants (plan F6 Task 2): [variant] -> material (-1 = keep `material`); empty = no mapping.
    std::vector<int> variantMaterials;
    // MikkTSpace follows the UV set of the normal texture, and a variant's material may use another set than the one
    // `tangent` was generated from: [UV set] -> the tangents of that set (empty: `tangent` is right). Read them through
    // tangentsFor(). Never filled when the file has TANGENT.
    std::array<std::vector<Vec4>, kMaxTexCoords> variantTangents;
    Bounds bounds;     // of `position`
    // The POSITION accessor's min / max from the JSON (dequantized when normalized), as glTF-Sample-Renderer's
    // getExtentsFromAccessor reads them for the fit camera (plan F3 Task 6); invalid when the accessor has none.
    Bounds accessorBounds;
    // What the loader generated (Review Focus 4): flat normals (no NORMAL), MikkTSpace tangents (no TANGENT with a
    // normal map), a 0..n-1 index list (no indices), a zero UV set (a texture's TEXCOORD_n missing).
    bool generatedNormals = false;
    bool generatedTangents = false;
    bool generatedIndices = false;
    bool generatedTexCoord = false;
    // Plan F6b Task 1: the splats of a KHR_gaussian_splatting primitive, null = not one. The members above then hold
    // the README's fallback, the same primitive as a point cloud (`bounds`: of the splats that were kept).
    std::shared_ptr<const SplatCloud> splats;
};

struct Mesh {
    std::string name;
    std::vector<Primitive> primitives;
    std::vector<float> weights; // default morph weights
};

struct Node {
    std::string name;
    int parent = -1;
    std::vector<int> children;
    bool hasMatrix = false;
    Mat4 matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    Vec3 translation{0.0f, 0.0f, 0.0f};
    Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};
    Vec3 scale{1.0f, 1.0f, 1.0f};
    int mesh = -1;
    int camera = -1;
    int skin = -1;
    int light = -1; // KHR_lights_punctual
    std::vector<float> weights;
    bool visible = true;         // KHR_node_visibility (plan F6 Task 2; rendered from Task 3)
    bool hoverable = true;       // KHR_node_hoverability, own value (plan F16; inherited by the subtree at run time)
    bool selectable = true;      // KHR_node_selectability, like hoverable
    std::vector<Mat4> instances; // EXT_mesh_gpu_instancing local TRS per instance; empty = none (rendered from Task 3)
};

struct Scene {
    std::string name;
    std::vector<int> nodes; // root nodes
    int imageBasedLight = -1; // EXT_lights_image_based: into ModelData::imageBasedLights
};

enum class ColorSpace : uint8_t { Linear, Srgb };

// KHR_texture_transform (plan F6 Task 2; identity when absent). Sample-Viewer texturesShader: the UV matrix is
// T(offset) * R(rotation) * S(scale), applied to the texture's UV set.
struct TextureTransform {
    Vec2 offset{0.0f, 0.0f};
    float rotation = 0.0f;
    Vec2 scale{1.0f, 1.0f};
    int texCoord = -1; // override of TextureRef::texCoord, -1 = none (the loader already applied it to texCoord)
    bool present = false; // the textureInfo has the extension (Sample-Viewer HAS_<slot>_UV_TRANSFORM; animatable)
};

struct TextureRef {
    int image = -1;   // ModelData::images
    int sampler = -1; // ModelData::samplers, -1 = default (repeat, linear, mipmapped)
    uint32_t texCoord = 0; // the UV set used: textureInfo.texCoord, or the KHR_texture_transform texCoord override
    float scale = 1.0f; // normalTexture.scale / occlusionTexture.strength / clearcoatNormalTexture.scale, else 1
    TextureTransform transform;
    bool valid() const { return image >= 0; }
};

// Material extensions (plan F6 Task 2, engine/asset/Materials.cpp). Defaults are the extension schemas'; colour spaces
// (Images usage flags): sheen colour, specular colour and diffuse-transmission colour are sRGB, every other extension
// texture is linear.
struct Clearcoat {           // KHR_materials_clearcoat
    float factor = 0, roughnessFactor = 0;
    TextureRef texture, roughnessTexture, normalTexture;
};
struct Sheen {               // KHR_materials_sheen
    Vec3 colorFactor{0, 0, 0};
    float roughnessFactor = 0;
    TextureRef colorTexture, roughnessTexture;
};
struct Specular {            // KHR_materials_specular
    float factor = 1;
    Vec3 colorFactor{1, 1, 1};
    TextureRef texture, colorTexture;
};
struct Iridescence {         // KHR_materials_iridescence
    float factor = 0, ior = 1.3f, thicknessMin = 100, thicknessMax = 400;
    TextureRef texture, thicknessTexture;
};
struct Anisotropy {          // KHR_materials_anisotropy
    float strength = 0, rotation = 0;
    TextureRef texture;
};
struct Transmission {        // KHR_materials_transmission
    float factor = 0;
    TextureRef texture;
};
struct Volume {              // KHR_materials_volume
    float thicknessFactor = 0;
    TextureRef thicknessTexture;
    float attenuationDistance = std::numeric_limits<float>::infinity();
    Vec3 attenuationColor{1, 1, 1};
};
struct DiffuseTransmission { // KHR_materials_diffuse_transmission
    float factor = 0;
    TextureRef texture;
    Vec3 colorFactor{1, 1, 1};
    TextureRef colorTexture;
};
// KHR_materials_retroreflection (registry README at KhronosGroup/glTF da88a3b, "Properties" table, copied verbatim):
//   retroreflectionFactor   number       "Linear blend between forward microfacet (0.0) and retroreflective microfacet
//                                         (1.0). Range [0, 1]."  default 0.0
//   retroreflectionTexture  textureInfo  "Per-texel multiplier for retroreflectionFactor, sampled from the R channel."
struct Retroreflection {
    float retroreflectionFactor = 0.0f;
    TextureRef retroreflectionTexture;
};

enum class AlphaMode : uint8_t { Opaque, Mask, Blend };

struct Material {
    std::string name;
    Vec4 baseColorFactor{1.0f, 1.0f, 1.0f, 1.0f};
    float metallicFactor = 1.0f;
    float roughnessFactor = 1.0f;
    Vec3 emissiveFactor{0.0f, 0.0f, 0.0f};
    TextureRef baseColor;         // sRGB
    TextureRef metallicRoughness; // linear
    TextureRef normal;            // linear
    TextureRef occlusion;         // linear
    TextureRef emissive;          // sRGB
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
    std::string extensionsJson; // the material's raw "extensions" object ("" if none), for F6
    // Plan F6 Task 2 (Materials.cpp).
    bool unlit = false;            // KHR_materials_unlit
    float emissiveStrength = 1;    // KHR_materials_emissive_strength
    bool hasEmissiveStrength = false; // KHR_materials_emissive_strength present (plan F6 Task 3: pointer rest value)
    bool hasIor = false;           // KHR_materials_ior present
    float ior = 1.5f;              // KHR_materials_ior: >= 1, or exactly 0 (the schema's special value)
    float dispersion = 0;          // KHR_materials_dispersion
    bool hasDispersion = false;    // KHR_materials_dispersion present (plan F6 Task 4: the TRANS key bit)
    std::optional<Clearcoat> clearcoat;
    std::optional<Sheen> sheen;
    std::optional<Specular> specular;
    std::optional<Iridescence> iridescence;
    std::optional<Anisotropy> anisotropy;
    std::optional<Transmission> transmission;
    std::optional<Volume> volume;
    std::optional<DiffuseTransmission> diffuseTransmission;
    std::optional<Retroreflection> retroreflection;
};

struct Image {
    std::string name;
    std::string mimeType;  // image/png, image/jpeg, image/ktx2, image/webp, ...
    std::string uri;       // external file / data-URI marker ("" for bufferView images)
    // Usage (plan F3 Review Focus 3): baseColor / emissive -> sRGB, the other slots -> linear. `colorSpace` is sRGB
    // when any material uses the image as sRGB; both flags set = used both ways (warned).
    ColorSpace colorSpace = ColorSpace::Linear;
    bool usedAsSrgb = false;
    bool usedAsLinear = false;
    bool decoded = false;          // rgba8 holds the pixels
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba8;    // decoded PNG / JPEG / WebP, rows top-down
    // KHR_texture_basisu (plan F3 Task 3): `encoded` is the whole KTX2 file (Basis Universal ETC1S or UASTC payload),
    // kept compressed and transcoded at upload to a format the device samples (Ktx2.h). width / height are those of
    // level ktx2BaseLevel (r.Asset.MaxTextureSize skips larger levels), ktx2Levels the mip levels from there on.
    // ktx2Srgb = the DFD transfer function is sRGB: it decides the GPU view (sRGB or UNORM), not the usage flags.
    bool ktx2 = false;
    bool ktx2Srgb = false;
    uint32_t ktx2BaseLevel = 0;
    uint32_t ktx2Levels = 0;
    std::vector<uint8_t> encoded;
};

enum class Filter : uint8_t { Nearest, Linear };
enum class MipFilter : uint8_t { None, Nearest, Linear };
enum class Wrap : uint8_t { Repeat, ClampToEdge, MirroredRepeat };

struct Sampler {
    Filter magFilter = Filter::Linear;
    Filter minFilter = Filter::Linear;
    MipFilter mipFilter = MipFilter::Linear;
    Wrap wrapS = Wrap::Repeat;
    Wrap wrapT = Wrap::Repeat;
};

struct Camera {
    enum class Type : uint8_t { Perspective, Orthographic };
    std::string name;
    Type type = Type::Perspective;
    float yfov = 0.0f;        // perspective, radians
    float aspectRatio = 0.0f; // perspective, 0 = the viewport's
    float xmag = 0.0f, ymag = 0.0f; // orthographic
    float znear = 0.0f;
    float zfar = 0.0f;        // 0 = infinite (perspective only)
};

struct Skin {
    std::string name;
    std::vector<int> joints;
    std::vector<Mat4> inverseBindMatrices; // joints.size() entries (identity when the file has none)
    int skeleton = -1;
};

struct AnimationSampler {
    enum class Interpolation : uint8_t { Linear, Step, CubicSpline };
    Interpolation interpolation = Interpolation::Linear;
    std::vector<float> input;  // key times
    std::vector<float> output; // decoded to float, `outputComponents` per element
    uint32_t outputComponents = 0;
};

struct AnimationChannel {
    enum class Path : uint8_t { Translation, Rotation, Scale, Weights, Pointer };
    int sampler = -1;
    int node = -1;
    Path path = Path::Translation;
    // KHR_animation_pointer (plan F4 Task 2): the JSON pointer as written (RFC 6901, ~0 / ~1 still escaped; validated
    // by the loader); set only for Path::Pointer. `path` comes from the raw JSON target.path.
    std::string pointer;
};

struct Animation {
    std::string name;
    std::vector<AnimationChannel> channels;
    std::vector<AnimationSampler> samplers;
};

struct Light {
    enum class Type : uint8_t { Directional, Point, Spot };
    std::string name;
    Type type = Type::Point;
    Vec3 color{1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float range = 0.0f; // 0 = infinite
    float innerConeAngle = 0.0f;
    float outerConeAngle = 0.785398163f; // pi / 4
};

// Every extension texture slot of a material that has its extension (plan F6 Task 2, Materials.cpp): the slot, its
// colour space (sRGB: sheen colour, specular colour, diffuse-transmission colour) and "<extension>.<property>".
struct MaterialTextureSlot {
    const TextureRef* ref;
    bool srgb;
    const char* name;
};
std::vector<MaterialTextureSlot> extensionTextureSlots(const Material& m);

// The tangents primitive `p` is drawn with under `material` (the selected KHR_materials_variants mapping, or its own;
// nullptr = the glTF default material): those generated from that material's normal-texture UV set, else p.tangent.
const std::vector<Vec4>& tangentsFor(const Primitive& p, const Material* material);

// EXT_lights_image_based (plan F8 Task 9), as the file has it. The renderer does not use it yet: how the texels are encoded
// and what the coefficients include is an open question of that plan.
struct ImageBasedLight {
    std::string name;
    float intensity = 1.0f;
    std::array<float, 4> rotation{0, 0, 0, 1}; // a unit quaternion
    std::array<Vec3, 9> irradiance{};          // the coefficients l00, l1-1, l10, l11, l2-2, l2-1, l20, l21, l22
    uint32_t specularSize = 0;                 // edge of mip 0, a power of two
    std::vector<std::array<int, 6>> specular;  // image per mip and face (+X -X +Y -Y +Z -Z), each decoded and of the mip's size
};

struct ModelData {
    std::vector<Scene> scenes;
    int defaultScene = -1; // gltf.scene, -1 when absent (the renderer then uses scene 0)
    std::vector<Node> nodes;
    std::vector<Mesh> meshes;
    std::vector<Material> materials;
    std::vector<Image> images;
    std::vector<Sampler> samplers;
    std::vector<Camera> cameras;
    std::vector<Skin> skins;
    std::vector<Animation> animations; // plan F4: engine/scene/Animation.h plays them
    std::vector<Light> lights;         // KHR_lights_punctual
    std::vector<ImageBasedLight> imageBasedLights;
    std::vector<std::string> extensionsUsed;
    std::vector<std::string> extensionsRequired;
    std::vector<std::string> variants; // KHR_materials_variants names, file order (plan F6 Task 2)
    // The root KHR_interactivity object as JSON text (plan F16; engine/interactivity parses it), empty when absent.
    std::string interactivityJson;
    std::string interactivityProblem; // why interactivityJson is empty although the asset has the object
};

} // namespace eng::asset
