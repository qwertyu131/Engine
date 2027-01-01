// GPU upload of a ModelData (plan F3 Task 4). See GpuModel.h.
#include "GpuModel.h"

#include "CpuDeform.h"
#include "RenderSettings.h"
#include "Splats.h"
#include "StageTimer.h"
#include "asset/Geometry.h"
#include "core/Progress.h"
#include "scene/Animation.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <map>

namespace eng::renderer {

namespace {

using namespace rhi;

constexpr int kTexBase = 0, kTexMr = 1, kTexNormal = 2, kTexOcclusion = 3, kTexEmissive = 4;
constexpr bool kSrgbSlot[kBaseSlots] = {true, false, false, false, true};

// Plan F6 Task 4: the extension texture slots (shaders/pbr/material_ext.hlsli TEX_EXT_* order), the extension sampler
// each uses (GpuMaterial::extSamplers order) and the colour space (sRGB: sheen colour, specular colour, diffuse
// transmission colour; linear: every other extension texture).
constexpr uint32_t kExtSlotClearcoatNormal = 2;
constexpr uint32_t kSmpClearcoat = 0, kSmpSheen = 1, kSmpSpecular = 2, kSmpIridescence = 3, kSmpAnisotropy = 4,
                   kSmpTransmission = 5, kSmpDiffuseTransmission = 6;
struct ExtSlotInfo {
    const char* name; // "<extension>.<textureInfo>"
    uint32_t sampler;
    bool srgb;
};
constexpr ExtSlotInfo kExtSlotInfo[kExtSlots] = {
    {"KHR_materials_clearcoat.clearcoatTexture", kSmpClearcoat, false},
    {"KHR_materials_clearcoat.clearcoatRoughnessTexture", kSmpClearcoat, false},
    {"KHR_materials_clearcoat.clearcoatNormalTexture", kSmpClearcoat, false},
    {"KHR_materials_sheen.sheenColorTexture", kSmpSheen, true},
    {"KHR_materials_sheen.sheenRoughnessTexture", kSmpSheen, false},
    {"KHR_materials_specular.specularTexture", kSmpSpecular, false},
    {"KHR_materials_specular.specularColorTexture", kSmpSpecular, true},
    {"KHR_materials_iridescence.iridescenceTexture", kSmpIridescence, false},
    {"KHR_materials_iridescence.iridescenceThicknessTexture", kSmpIridescence, false},
    {"KHR_materials_anisotropy.anisotropyTexture", kSmpAnisotropy, false},
    {"KHR_materials_transmission.transmissionTexture", kSmpTransmission, false},
    {"KHR_materials_volume.thicknessTexture", kSmpTransmission, false}, // shares the transmission sampler
    {"KHR_materials_diffuse_transmission.diffuseTransmissionTexture", kSmpDiffuseTransmission, false},
    {"KHR_materials_diffuse_transmission.diffuseTransmissionColorTexture", kSmpDiffuseTransmission, true},
    // Plan F6 Task 6: shares the anisotropy sampler (the 16-sampler D3D11 budget is full).
    {"KHR_materials_retroreflection.retroreflectionTexture", kSmpAnisotropy, false},
};

// The TextureRef of extension slot `slot` (an invalid one when the material lacks the extension).
const asset::TextureRef* extSlotRef(const asset::Material& m, uint32_t slot) {
    static const asset::TextureRef none;
    switch (slot) {
    case 0: return m.clearcoat ? &m.clearcoat->texture : &none;
    case 1: return m.clearcoat ? &m.clearcoat->roughnessTexture : &none;
    case 2: return m.clearcoat ? &m.clearcoat->normalTexture : &none;
    case 3: return m.sheen ? &m.sheen->colorTexture : &none;
    case 4: return m.sheen ? &m.sheen->roughnessTexture : &none;
    case 5: return m.specular ? &m.specular->texture : &none;
    case 6: return m.specular ? &m.specular->colorTexture : &none;
    case 7: return m.iridescence ? &m.iridescence->texture : &none;
    case 8: return m.iridescence ? &m.iridescence->thicknessTexture : &none;
    case 9: return m.anisotropy ? &m.anisotropy->texture : &none;
    case 10: return m.transmission ? &m.transmission->texture : &none;
    case 11: return m.volume ? &m.volume->thicknessTexture : &none;
    case 12: return m.diffuseTransmission ? &m.diffuseTransmission->texture : &none;
    case 13: return m.diffuseTransmission ? &m.diffuseTransmission->colorTexture : &none;
    case 14: return m.retroreflection ? &m.retroreflection->retroreflectionTexture : &none; // plan F6 Task 6
    default: return &none;
    }
}
struct ExtSlot {
    const asset::TextureRef* ref;
    uint32_t slot;
    uint32_t sampler;
    bool srgb;
    const char* name;
};
// Every extension slot of `m` in schema order.
std::array<ExtSlot, kExtSlots> extSlots(const asset::Material& m) {
    std::array<ExtSlot, kExtSlots> out{};
    for (uint32_t s = 0; s < kExtSlots; ++s) {
        out[s] = {extSlotRef(m, s), s, kExtSlotInfo[s].sampler, kExtSlotInfo[s].srgb, kExtSlotInfo[s].name};
    }
    return out;
}

// The input that a texture on TEXCOORD_`texCoord` is sampled with; warns when the material has no input left for it.
uint32_t uvInput(const UvStreams& uv, uint32_t texCoord, int material, std::string_view slot, auto& warn) {
    const int stream = uv.stream(texCoord);
    if (stream >= 0) {
        return static_cast<uint32_t>(stream);
    }
    warn(std::format("material {} {} uses TEXCOORD_{}: a material's textures can use 2 UV sets of TEXCOORD_0..{}, sampled "
                     "with TEXCOORD_{}",
                     material, slot, texCoord, asset::kMaxTexCoords - 1, uv.set[0]));
    return 0;
}

bool sameSampler(const asset::Sampler& a, const asset::Sampler& b) {
    return a.magFilter == b.magFilter && a.minFilter == b.minFilter && a.mipFilter == b.mipFilter && a.wrapS == b.wrapS &&
           a.wrapT == b.wrapT;
}

// The glTF sampler that `s` stands for: the first one with the same values, -1 = the glTF default (asset::Sampler).
int sameGltfSampler(const asset::ModelData& model, int s) {
    if (s < 0 || size_t(s) >= model.samplers.size() || sameSampler(model.samplers[size_t(s)], asset::Sampler{})) {
        return -1;
    }
    int first = 0;
    while (!sameSampler(model.samplers[size_t(first)], model.samplers[size_t(s)])) {
        ++first;
    }
    return first;
}

SamplerDesc samplerOf(const asset::Sampler& s, bool& usesMips, uint32_t maxAnisotropy) {
    SamplerDesc d;
    // Plan F6 Task 2 (Sample-Viewer gltfWebGl.setSampler): anisotropic filtering only for LINEAR mag with
    // NEAREST_MIPMAP_LINEAR / LINEAR_MIPMAP_LINEAR min.
    d.maxAnisotropy = s.magFilter == asset::Filter::Linear && s.mipFilter == asset::MipFilter::Linear ? maxAnisotropy : 1u;
    d.magFilter = s.magFilter == asset::Filter::Nearest ? Filter::Nearest : Filter::Linear;
    d.minFilter = s.minFilter == asset::Filter::Nearest ? Filter::Nearest : Filter::Linear;
    usesMips = s.mipFilter != asset::MipFilter::None;
    // No mipmapping in glTF (minFilter NEAREST / LINEAR): level 0 only, also when the texture has more levels because
    // another sampler mipmaps it or because it is a KTX2 file with levels.
    d.mipFilter = s.mipFilter == asset::MipFilter::Linear ? Filter::Linear : Filter::Nearest;
    d.maxLod = usesMips ? kNoLodClamp : 0.25f;
    const auto wrap = [](asset::Wrap w) {
        return w == asset::Wrap::ClampToEdge      ? AddressMode::ClampToEdge
               : w == asset::Wrap::MirroredRepeat ? AddressMode::MirroredRepeat
                                                  : AddressMode::Repeat;
    };
    d.addressU = wrap(s.wrapS);
    d.addressV = wrap(s.wrapT);
    d.addressW = AddressMode::Repeat;
    return d;
}

} // namespace

uint32_t materialExtBits(const asset::Material& m, const MaterialSettings& s) {
    uint32_t b = 0;
    b |= m.clearcoat && s.clearcoat ? kExtClearcoat : 0u;
    b |= m.sheen && s.sheen ? kExtSheen : 0u;
    b |= m.specular && s.specular ? kExtSpecular : 0u;
    b |= m.iridescence && s.iridescence ? kExtIridescence : 0u;
    b |= m.anisotropy && s.anisotropy ? kExtAnisotropy : 0u;
    b |= m.retroreflection && s.retroreflection ? kExtRetroreflection : 0u;
    b |= m.transmission && s.transmission ? kExtTransmission : 0u;
    b |= m.volume && s.volume ? kExtVolume : 0u;
    b |= m.hasDispersion && s.dispersion ? kExtDispersion : 0u;
    b |= m.diffuseTransmission && s.diffuseTransmission ? kExtDiffuseTransmission : 0u;
    return b;
}

uint32_t materialExtSwitches(const MaterialSettings& s) {
    uint32_t b = 0;
    b |= s.clearcoat ? kExtClearcoat : 0u;
    b |= s.sheen ? kExtSheen : 0u;
    b |= s.specular ? kExtSpecular : 0u;
    b |= s.iridescence ? kExtIridescence : 0u;
    b |= s.anisotropy ? kExtAnisotropy : 0u;
    b |= s.retroreflection ? kExtRetroreflection : 0u;
    b |= s.transmission ? kExtTransmission : 0u;
    b |= s.volume ? kExtVolume : 0u;
    b |= s.dispersion ? kExtDispersion : 0u;
    b |= s.diffuseTransmission ? kExtDiffuseTransmission : 0u;
    return b;
}

MaterialKeyBits materialKeyBits(uint32_t extBits, bool unlit, const MaterialSettings& s) {
    MaterialKeyBits k;
    k.unlit = unlit && s.unlit;
    if (!k.unlit) { // FG_UNLIT excludes the lit groups (permutations.json "exclusive")
        const uint32_t b = extBits & materialExtSwitches(s);
        k.layer = (b & kExtLayerBits) != 0;
        k.transmission = (b & kExtTransBits) != 0;
    }
    return k;
}

MaterialKeyBits materialKeyBits(const asset::Material& m, const MaterialSettings& s) {
    return materialKeyBits(materialExtBits(m, MaterialSettings{}), m.unlit, s);
}

MaterialSlots materialSlots(const asset::ModelData& model, const asset::Material& m) {
    MaterialSlots out = emptySlots();
    const auto set = [&](uint32_t slot, const asset::TextureRef& t, bool srgb) {
        if (t.valid() && size_t(t.image) < model.images.size()) {
            out[slot].texture.id = uint32_t(t.image) * 2u + (srgb ? 2u : 1u);
            out[slot].sampler.id = uint32_t(sameGltfSampler(model, t.sampler) + 2);
            out[slot].present = true;
        }
    };
    const asset::TextureRef* base[kBaseSlots] = {&m.baseColor, &m.metallicRoughness, &m.normal, &m.occlusion, &m.emissive};
    for (uint32_t s = 0; s < kBaseSlots; ++s) {
        set(s, *base[s], kSrgbSlot[s]);
    }
    for (const ExtSlot& e : extSlots(m)) {
        set(kBaseSlots + e.slot, *e.ref, e.srgb);
    }
    return out;
}

float clampEmissiveStrength(float emissiveStrength) {
    if (std::isnan(emissiveStrength)) {
        return 1.0f;
    }
    return std::clamp(emissiveStrength, 0.0f, kMaxEmissiveStrength);
}

float clampIor(float ior) {
    if (!std::isfinite(ior)) {
        return 1.5f; // the extension's default
    }
    return ior == 0.0f || ior >= 1.0f ? ior : 1.0f;
}

uint32_t materialExtensionParams(const asset::Material& m, float emissiveStrength, float ior, MaterialCB& cb) {
    const RenderCVars& rc = renderCVars();
    uint32_t clamped = 0;
    const bool es = m.hasEmissiveStrength && rc.materialEmissiveStrength->getBool();
    float strength = 1.0f;
    if (es) {
        strength = clampEmissiveStrength(emissiveStrength);
        // Bitwise: a NaN input differs from its clamp (NaN != x), -0 / +0 do not count.
        clamped |= !(strength == emissiveStrength) ? kClampedEmissiveStrength : 0u;
    }
    cb.extParams0[0] = strength;
    const bool hasIor = m.hasIor && rc.materialIor->getBool();
    cb.materialFlags2[0] = hasIor ? 1u : 0u;
    float iorUsed = 1.5f;
    if (hasIor) {
        iorUsed = clampIor(ior);
        clamped |= !(iorUsed == ior) ? kClampedIor : 0u;
    }
    cb.extParams0[1] = iorUsed;
    return clamped;
}

std::string materialClampWarning(int index, uint32_t clamped, float emissiveStrength, float ior) {
    std::string s = std::format("material {}:", index);
    if (clamped & kClampedEmissiveStrength) {
        s += std::format(" KHR_materials_emissive_strength.emissiveStrength {} outside [0, {}] clamped to {};",
                         emissiveStrength, kMaxEmissiveStrength, clampEmissiveStrength(emissiveStrength));
    }
    if (clamped & kClampedIor) {
        s += std::format(" KHR_materials_ior.ior {} is neither 0 nor >= 1, clamped to {};", ior, clampIor(ior));
    }
    s.pop_back();
    return s + " (warned once per material and property)";
}

UvStreams uvStreams(const asset::Material* material) {
    UvStreams uv;
    if (!material) {
        return uv;
    }
    std::vector<uint32_t> used; // the first two sets the material samples, in texture order
    const auto use = [&](const asset::TextureRef& t) {
        if (t.valid() && t.texCoord < asset::kMaxTexCoords && used.size() < 2 &&
            std::find(used.begin(), used.end(), t.texCoord) == used.end()) {
            used.push_back(t.texCoord);
        }
    };
    for (const asset::TextureRef* t : {&material->baseColor, &material->metallicRoughness, &material->normal,
                                       &material->occlusion, &material->emissive}) {
        use(*t);
    }
    for (const ExtSlot& e : extSlots(*material)) {
        use(*e.ref);
    }
    // TEXCOORD_0 / 1 stay where they are; TEXCOORD_2 / 3 take the inputs that are left.
    const auto uses = [&](uint32_t set) { return std::find(used.begin(), used.end(), set) != used.end(); };
    uint32_t free = uses(0) ? 1u : 0u;
    for (const uint32_t set : used) {
        if (set > 1) {
            uv.set[free] = set;
            free = 1;
        }
    }
    return uv;
}

void uvTransformRows(const asset::TextureTransform& t, float r0[4], float r1[4]) {
    r0[0] = 1.0f, r0[1] = 0.0f, r0[2] = 0.0f, r0[3] = 0.0f;
    r1[0] = 0.0f, r1[1] = 1.0f, r1[2] = 0.0f, r1[3] = 0.0f;
    if (!t.present) {
        return;
    }
    const double s = std::sin(static_cast<double>(t.rotation));
    const double c = std::cos(static_cast<double>(t.rotation));
    r0[0] = static_cast<float>(c * t.scale[0]);
    r0[1] = static_cast<float>(s * t.scale[1]);
    r0[2] = t.offset[0];
    r1[0] = static_cast<float>(-s * t.scale[0]);
    r1[1] = static_cast<float>(c * t.scale[1]);
    r1[2] = t.offset[1];
}

namespace {

void identityUv(MaterialCB& cb) {
    for (int slot = 0; slot < 5; ++slot) {
        float* r0 = cb.uvTransform[2 * slot];
        float* r1 = cb.uvTransform[2 * slot + 1];
        r0[0] = 1.0f, r0[1] = 0.0f, r0[2] = 0.0f, r0[3] = 0.0f;
        r1[0] = 0.0f, r1[1] = 1.0f, r1[2] = 0.0f, r1[3] = 0.0f;
    }
}

} // namespace

GpuModel::~GpuModel() {
    for (const Sampler& s : samplers_) {
        if (s.biased) {
            dev_.destroy(s.biased);
        }
    }
    for (auto it = owned_.rbegin(); it != owned_.rend(); ++it) {
        dev_.destroy(*it);
    }
}

Result<bool> GpuModel::setMipBias(float bias) {
    if (bias == mipBias_) {
        return false;
    }
    std::vector<SamplerHandle> made(samplers_.size());
    for (size_t i = 0; bias != 0.0f && i < samplers_.size(); ++i) {
        SamplerDesc d = samplers_[i].desc;
        d.mipLodBias = bias;
        auto s = dev_.createSampler(d);
        if (!s) {
            for (size_t k = 0; k < i; ++k) {
                dev_.destroy(made[k]);
            }
            return std::unexpected(s.error());
        }
        made[i] = *s;
    }
    for (size_t i = 0; i < samplers_.size(); ++i) {
        if (const SamplerHandle old = std::exchange(samplers_[i].biased, made[i])) {
            dev_.destroy(old);
        }
    }
    mipBias_ = bias;
    return true;
}

SamplerHandle GpuModel::biased(SamplerHandle sampler) const {
    if (mipBias_ != 0.0f) {
        for (const Sampler& s : samplers_) {
            if (s.plain.id == sampler.id) {
                return s.biased;
            }
        }
    }
    return sampler;
}

const GpuMaterial& GpuModel::material(int index) const {
    return index >= 0 && static_cast<size_t>(index) < materials_.size() ? materials_[index] : defaultMaterial_;
}

Result<rhi::BufferHandle> GpuModel::buffer(std::span<const std::byte> data, rhi::BufferUsage usage,
                                           const std::string& name) {
    BufferDesc bd;
    bd.size = std::max<uint64_t>(data.size(), 16);
    bd.usage = usage;
    bd.debugName = name;
    std::vector<std::byte> padded;
    if (data.size() < bd.size) {
        padded.assign(bd.size, std::byte{0});
        std::copy(data.begin(), data.end(), padded.begin());
        data = padded;
    }
    auto b = dev_.createBuffer(bd, data);
    if (!b) {
        return std::unexpected(b.error());
    }
    return keep(*b);
}

Result<std::unique_ptr<GpuModel>> GpuModel::create(rhi::IDevice& device, const asset::ModelData& model,
                                                   std::vector<asset::Diagnostic>& diags, int variant, double* textureMs) {
    std::unique_ptr<GpuModel> m(new GpuModel(device));
    double unused = 0.0;
    if (auto r = m->init(model, diags, variant, textureMs ? *textureMs : unused); !r) {
        return std::unexpected(r.error());
    }
    return m;
}

Result<void> GpuModel::init(const asset::ModelData& model, std::vector<asset::Diagnostic>& diags, int variant, double& textureMs) {
    const auto warn = [&](std::string s) { diags.push_back({asset::Diagnostic::Warning, std::move(s)}); };
    const MaterialSettings settings = materialSettings(); // plan F6 Task 4 (a change rebuilds the scene)
    const DeviceCaps& caps = dev_.caps();
    const bool t0 = caps.tier == 0;

    // Samplers: one per glTF sampler, + the default (repeat, linear, mipmapped: LINEAR / LINEAR_MIPMAP_LINEAR, so it
    // gets the anisotropy too, as Sample-Viewer's default gltfSampler).
    const uint32_t anisotropy = effectiveMaxAnisotropy(caps);
    samplerAnisotropy_ = anisotropy;
    std::vector<SamplerHandle> samplers;
    std::vector<bool> samplerMips;
    for (const asset::Sampler& s : model.samplers) {
        bool mips = true;
        const SamplerDesc desc = samplerOf(s, mips, anisotropy);
        auto h = dev_.createSampler(desc);
        if (!h) {
            return std::unexpected(h.error());
        }
        samplers.push_back(keep(*h));
        samplers_.push_back({desc, *h, {}});
        samplerMips.push_back(mips);
    }
    SamplerDesc defDesc;
    defDesc.maxAnisotropy = anisotropy;
    auto defSampler = dev_.createSampler(defDesc);
    if (!defSampler) {
        return std::unexpected(defSampler.error());
    }
    const SamplerHandle defaultSampler = keep(*defSampler);
    samplers_.push_back({defDesc, defaultSampler, {}});
    const auto samplerFor = [&](int s) { return s >= 0 && size_t(s) < samplers.size() ? samplers[s] : defaultSampler; };

    // Default 1 x 1 textures (bindings.hlsli: missing textures are white; the normal map is only read with
    // materialFlags.z = 1).
    const uint8_t white[4] = {255, 255, 255, 255};
    const SubresourceData whiteInit{std::as_bytes(std::span(white)), 0};
    TextureDesc wd;
    wd.format = Format::RGBA8_UNORM;
    wd.usage = TextureUsage::Sampled;
    wd.debugName = "default white";
    auto whiteTex = dev_.createTexture(wd, {&whiteInit, 1});
    if (!whiteTex) {
        return std::unexpected(whiteTex.error());
    }
    const TextureHandle whiteTexture = keep(*whiteTex);
    // Plan F6 Task 4: the clearcoat normal default, a flat tangent-space normal (0.5, 0.5, 1).
    const uint8_t flat[4] = {128, 128, 255, 255};
    const SubresourceData flatInit{std::as_bytes(std::span(flat)), 0};
    wd.debugName = "default flat normal";
    auto flatTex = dev_.createTexture(wd, {&flatInit, 1});
    if (!flatTex) {
        return std::unexpected(flatTex.error());
    }
    const TextureHandle flatNormalTexture = keep(*flatTex);

    // Which images need mips (any sampler using them mipmaps): a texture used only with non-mipmapping samplers gets one
    // level (memory only: those samplers read level 0 in any case, samplerOf).
    std::vector<bool> imageMips(model.images.size(), false);
    for (const asset::Material& mat : model.materials) {
        const auto mark = [&](const asset::TextureRef* t) {
            if (t->valid() && size_t(t->image) < imageMips.size()) {
                imageMips[t->image] = imageMips[t->image] || t->sampler < 0 || size_t(t->sampler) >= samplerMips.size() ||
                                      samplerMips[t->sampler];
            }
        };
        for (const asset::TextureRef* t : {&mat.baseColor, &mat.metallicRoughness, &mat.normal, &mat.occlusion, &mat.emissive}) {
            mark(t);
        }
        for (const ExtSlot& e : extSlots(mat)) { // plan F6 Task 4: the extension textures
            mark(e.ref);
        }
    }
    // Textures: one per (image, view), made on first use. An image without pixels (over the decode budget) or a KTX2
    // that does not transcode gets the default texture and a warning.
    std::map<std::pair<int, bool>, TextureHandle> textures;
    const auto texture = [&](int image, bool srgb) -> Result<TextureHandle> {
        const auto key = std::make_pair(image, srgb);
        if (auto it = textures.find(key); it != textures.end()) {
            return it->second;
        }
        const StageTimer timer(textureMs);
        reportProgress(LoadProgress::Stage::Textures, textures.size(), model.images.size());
        const asset::Image& img = model.images[image];
        auto data = prepareTexture(img, caps, srgb, imageMips[image]);
        if (!data) {
            warn(std::format("image {}: {}: the default texture is used", image, data.error().message));
            textures[key] = whiteTexture;
            return whiteTexture;
        }
        auto t = createTexture(dev_, *data);
        if (!t) {
            return std::unexpected(t.error());
        }
        textures[key] = keep(*t);
        return *t;
    };

    // Materials.
    const auto makeMaterial = [&](const asset::Material& in, int index, GpuMaterial& out) -> Result<void> {
        MaterialCB& cb = out.constants;
        std::memset(&cb, 0, sizeof(cb));
        std::copy(in.baseColorFactor.begin(), in.baseColorFactor.end(), cb.baseColorFactor);
        cb.emissiveFactor[0] = in.emissiveFactor[0];
        cb.emissiveFactor[1] = in.emissiveFactor[1];
        cb.emissiveFactor[2] = in.emissiveFactor[2];
        cb.pbrParams[0] = in.metallicFactor;
        cb.pbrParams[1] = in.roughnessFactor;
        cb.pbrParams[2] = in.normal.valid() ? in.normal.scale : 1.0f;
        cb.pbrParams[3] = in.occlusion.valid() ? in.occlusion.scale : 1.0f;
        cb.alphaParams[0] = in.alphaCutoff;
        cb.materialFlags[0] = in.alphaMode == asset::AlphaMode::Mask ? 1u : in.alphaMode == asset::AlphaMode::Blend ? 2u : 0u;
        cb.materialFlags[1] = in.doubleSided ? 1u : 0u;
        cb.materialFlags[2] = in.normal.valid() ? 1u : 0u;
        // Plan F6 Task 3. The loader range-checks the file's values (ior: exit 2; emissive strength: [0, inf)): only an
        // emissive strength above kMaxEmissiveStrength clamps here; ModelRenderer warns (once per material).
        (void)materialExtensionParams(in, in.emissiveStrength, in.hasIor ? in.ior : 1.5f, cb);
        identityUv(cb);
        out.alphaMode = in.alphaMode;
        out.doubleSided = in.doubleSided;
        const asset::TextureRef* refs[5] = {&in.baseColor, &in.metallicRoughness, &in.normal, &in.occlusion, &in.emissive};
        const char* slotName[5] = {"baseColorTexture", "metallicRoughnessTexture", "normalTexture", "occlusionTexture",
                                 "emissiveTexture"};
        const UvStreams uv = uvStreams(&in);
        uint32_t sets[5] = {0, 0, 0, 0, 0};
        for (int s = 0; s < 5; ++s) {
            out.textures[s] = whiteTexture;
            out.samplers[s] = defaultSampler;
            const asset::TextureRef& t = *refs[s];
            if (!t.valid() || size_t(t.image) >= model.images.size()) {
                continue;
            }
            auto tex = texture(t.image, kSrgbSlot[s]);
            if (!tex) {
                return std::unexpected(tex.error());
            }
            out.textures[s] = *tex;
            out.samplers[s] = samplerFor(t.sampler);
            uvTransformRows(t.transform, cb.uvTransform[2 * s], cb.uvTransform[2 * s + 1]); // plan F6 Task 2
            sets[s] = uvInput(uv, t.texCoord, index, slotName[s], warn);
        }
        cb.texCoordSets[0] = sets[kTexBase];
        cb.texCoordSets[1] = sets[kTexMr];
        cb.texCoordSets[2] = sets[kTexNormal];
        cb.texCoordSets[3] = sets[kTexOcclusion];
        cb.texCoordSets2[0] = sets[kTexEmissive];
        auto b = buffer(std::as_bytes(std::span(&cb, 1)), BufferUsage::Uniform,
                        std::format("material {} constants", index));
        if (!b) {
            return std::unexpected(b.error());
        }
        out.cbuffer = *b;

        // Plan F6 Task 4: MaterialExt, the extension textures and their samplers.
        MaterialExtCB& x = out.ext;
        std::memset(&x, 0, sizeof(x));
        x.extFlags[0] = materialExtBits(in, settings);
        if (in.clearcoat) {
            x.clearcoat[0] = in.clearcoat->factor;
            x.clearcoat[1] = in.clearcoat->roughnessFactor;
            x.clearcoat[2] = in.clearcoat->normalTexture.valid() ? in.clearcoat->normalTexture.scale : 1.0f;
        }
        if (in.sheen) {
            std::copy(in.sheen->colorFactor.begin(), in.sheen->colorFactor.end(), x.sheen);
            x.sheen[3] = in.sheen->roughnessFactor;
        }
        if (in.specular) {
            std::copy(in.specular->colorFactor.begin(), in.specular->colorFactor.end(), x.specular);
            x.specular[3] = in.specular->factor;
        } else {
            x.specular[0] = x.specular[1] = x.specular[2] = x.specular[3] = 1.0f; // the extension's defaults
        }
        if (in.iridescence) {
            x.iridescence[0] = in.iridescence->factor;
            // Plan F6 Task 6 review (Review Focus 1): the loader keeps any finite ior >= 1 and thickness >= 0 (schema
            // range), so the static values are clamped here to the finite bound of scene/Animation.h, the same bound
            // as the posed values; ModelRenderer warns once per material and property (Passes.cpp materialExtData).
            x.iridescence[1] = std::min(in.iridescence->ior, scene::kMaxIridescenceIor);
            x.iridescence[2] = std::min(in.iridescence->thicknessMin, scene::kMaxIridescenceThickness);
            x.iridescence[3] = std::min(in.iridescence->thicknessMax, scene::kMaxIridescenceThickness);
        }
        if (in.anisotropy) {
            x.anisotropy[0] = in.anisotropy->strength;
            x.anisotropy[1] = in.anisotropy->rotation;
        }
        if (in.retroreflection) { // plan F6 Task 6
            x.retroreflection[0] = in.retroreflection->retroreflectionFactor;
        }
        x.transmission[0] = in.transmission ? in.transmission->factor : 0.0f;
        // Plan F6 Task 7 (Review Focus 1): dispersion and thicknessFactor clamped to the finite bounds of
        // scene/Animation.h, as the posed values (ModelRenderer warns once per material and property).
        x.transmission[1] = std::min(in.dispersion, scene::kMaxDispersion);
        x.attenuation[0] = x.attenuation[1] = x.attenuation[2] = 1.0f;
        if (in.volume) {
            x.transmission[2] = std::min(in.volume->thicknessFactor, scene::kMaxThickness);
            x.transmission[3] = std::isfinite(in.volume->attenuationDistance) ? in.volume->attenuationDistance : 0.0f;
            std::copy(in.volume->attenuationColor.begin(), in.volume->attenuationColor.end(), x.attenuation);
        }
        if (in.diffuseTransmission) {
            std::copy(in.diffuseTransmission->colorFactor.begin(), in.diffuseTransmission->colorFactor.end(),
                      x.diffuseTransmission);
            x.diffuseTransmission[3] = in.diffuseTransmission->factor;
        } else {
            x.diffuseTransmission[0] = x.diffuseTransmission[1] = x.diffuseTransmission[2] = 1.0f;
        }
        for (uint32_t s = 0; s < kExtSlots; ++s) { // identity rows (KHR_texture_transform absent)
            x.uvTransformExt[2 * s][0] = 1.0f;
            x.uvTransformExt[2 * s + 1][1] = 1.0f;
        }
        out.extTextures.fill(whiteTexture);
        out.extTextures[kExtSlotClearcoatNormal] = flatNormalTexture;
        out.extSamplers.fill(defaultSampler);
        // The glTF sampler of a texture: the file's, or the glTF default (the asset::Sampler defaults).
        const auto gltfSampler = [&](const asset::TextureRef& t) {
            return t.sampler >= 0 && size_t(t.sampler) < model.samplers.size() ? model.samplers[size_t(t.sampler)]
                                                                               : asset::Sampler{};
        };
        const auto present = [&](const asset::TextureRef& t) { return t.valid() && size_t(t.image) < model.images.size(); };
        // One sampler per extension while the textures that share it agree; else the material's distinct samplers in the
        // registers its key has (material_ext.hlsli: LAYER 0..4, TRANS 5 and 6, TRANS without LAYER also 0 and 1).
        std::array<const asset::TextureRef*, kExtSamplers> shared{};
        bool byIndex = false;
        for (const ExtSlot& e : extSlots(in)) {
            if (present(*e.ref)) {
                const asset::TextureRef*& first = shared[e.sampler];
                first = first ? first : e.ref;
                byIndex = byIndex || !sameSampler(gltfSampler(*first), gltfSampler(*e.ref));
            }
        }
        std::vector<uint32_t> registers;
        if (byIndex) {
            const bool layer = (x.extFlags[0] & kExtLayerBits) != 0, trans = (x.extFlags[0] & kExtTransBits) != 0;
            registers = layer && trans ? std::vector<uint32_t>{0, 1, 2, 3, 4, 5, 6}
                        : trans        ? std::vector<uint32_t>{5, 6, 0, 1}
                                       : std::vector<uint32_t>{0, 1, 2, 3, 4};
            x.extFlags[2] = 1u;
        }
        std::vector<asset::Sampler> distinct; // [i] is bound at registers[i]
        for (const ExtSlot& e : extSlots(in)) {
            const asset::TextureRef& t = *e.ref;
            if (!present(t)) {
                continue;
            }
            auto tex = texture(t.image, e.srgb);
            if (!tex) {
                return std::unexpected(tex.error());
            }
            out.extTextures[e.slot] = *tex;
            x.extFlags[1] |= 1u << e.slot;
            uvTransformRows(t.transform, x.uvTransformExt[2 * e.slot], x.uvTransformExt[2 * e.slot + 1]);
            const uint32_t set = uvInput(uv, t.texCoord, index, e.name, warn);
            uint32_t samplerIndex = e.sampler;
            bool bind = true;
            if (byIndex) {
                const uint32_t group = e.slot >= 10 && e.slot <= 13 ? kExtTransBits : kExtLayerBits; // slots 10..13: TRANS
                if ((x.extFlags[0] & group) == 0) {
                    continue; // switched off (r.Material.*): not in the shader, takes no register
                }
                const asset::Sampler want = gltfSampler(t);
                auto it = std::find_if(distinct.begin(), distinct.end(),
                                       [&](const asset::Sampler& d) { return sameSampler(d, want); });
                if (it == distinct.end() && distinct.size() < registers.size()) {
                    distinct.push_back(want);
                    it = distinct.end() - 1;
                } else if (it == distinct.end()) {
                    warn(std::format("material {}: {} needs a sampler beyond the {} different ones its extensions can have, "
                                     "uses the first",
                                     index, e.name, registers.size()));
                    it = distinct.begin();
                    bind = false;
                }
                samplerIndex = registers[static_cast<size_t>(it - distinct.begin())];
            }
            x.texCoordSetsExt[e.slot / 4][e.slot % 4] = set | samplerIndex << 8;
            if (bind) {
                out.extSamplers[samplerIndex] = samplerFor(t.sampler);
            }
        }
        auto xb = buffer(std::as_bytes(std::span(&x, 1)), BufferUsage::Uniform,
                         std::format("material {} extension constants", index));
        if (!xb) {
            return std::unexpected(xb.error());
        }
        out.extCbuffer = *xb;

        // Plan F10 Task 14: the groups that this device can bind, and the units of the packed slots.
        MaterialSlots slots = materialSlots(model, in);
        out.key = fitMaterial(materialKeyBits(in, settings), slots, x.extFlags[0], caps).key;
        if (hasPackedSlots(caps) && (out.key.layer || out.key.transmission)) {
            for (uint32_t s = 0; s < kMaterialSlots; ++s) {
                if (slots[s].present) {
                    const int gltf = s < kBaseSlots ? refs[s]->sampler : extSlotRef(in, s - kBaseSlots)->sampler;
                    slots[s].texture = s < kBaseSlots ? out.textures[s] : out.extTextures[s - kBaseSlots];
                    slots[s].sampler = samplerFor(sameGltfSampler(model, gltf));
                }
            }
            out.packed = packMaterial(enabledSlots(slots, x.extFlags[0]), groupSlotMask(out.key.layer, out.key.transmission));
            for (uint32_t u = out.packed.used; u < kMaterialUnits; ++u) {
                out.packed.units[u] = {whiteTexture, defaultSampler};
            }
            const MaterialSlotsCB sb = materialSlotsData(out.packed);
            auto s = buffer(std::as_bytes(std::span(&sb, 1)), BufferUsage::Uniform, std::format("material {} texture slots", index));
            if (!s) {
                return std::unexpected(s.error());
            }
            out.slotsCbuffer = *s;
        }
        return {};
    };
    materials_.resize(model.materials.size());
    for (size_t i = 0; i < model.materials.size(); ++i) {
        if (auto r = makeMaterial(model.materials[i], static_cast<int>(i), materials_[i]); !r) {
            return r;
        }
    }
    reportProgress(LoadProgress::Stage::Textures, model.images.size(), model.images.size());
    if (auto r = makeMaterial(asset::Material{}, -1, defaultMaterial_); !r) { // glTF default material
        return r;
    }

    // Meshes.
    meshes_.resize(model.meshes.size());
    for (size_t mi = 0; mi < model.meshes.size(); ++mi) {
        for (size_t pi = 0; pi < model.meshes[mi].primitives.size(); ++pi) {
            asset::Primitive p = model.meshes[mi].primitives[pi]; // copy: strips become lists below
            const std::string where = std::format("mesh {} primitive {}", mi, pi);
            asset::stripToList(p); // the RHI draws lists (TRIANGLE_STRIP / LINE_STRIP -> list, winding kept)
            GpuPrimitive g;
            g.vertexCount = p.vertexCount;
            g.material = p.material;
            // Plan F6 Task 8 (KHR_materials_variants, Sample-Renderer drawPrimitive: the mapping whose variants list
            // the selected variant, else primitive.material).
            if (variant >= 0 && static_cast<size_t>(variant) < p.variantMaterials.size() &&
                p.variantMaterials[static_cast<size_t>(variant)] >= 0) {
                g.material = p.variantMaterials[static_cast<size_t>(variant)];
            }
            g.bounds = p.bounds;
            g.triangles = p.topology == asset::Topology::TriangleList;
            const bool notTriangle = p.topology == asset::Topology::PointList ||
                                     p.topology == asset::Topology::LineList || p.topology == asset::Topology::LineStrip;
            g.unlitNoNormal = notTriangle && p.normal.empty();
            g.ignoreNormalMap = notTriangle && !p.normal.empty() && p.tangent.empty();
            g.flatNormal = !notTriangle && p.generatedNormals && (!p.joints[0].empty() || !p.targets.empty());
            g.topology = p.topology == asset::Topology::PointList  ? PrimitiveTopology::PointList
                         : p.topology == asset::Topology::LineList ? PrimitiveTopology::LineList
                                                                   : PrimitiveTopology::TriangleList;
            // Plan F6b Task 3: a primitive drawn as splats (Splats.h) has no point cloud; its bounds stay.
            const bool splats = p.splats && splatCVars().enable->getBool();
            if (p.vertexCount == 0 || p.indices.empty() || splats) {
                meshes_[mi].push_back(g); // nothing to draw
                continue;
            }
            const asset::Material* material = g.material >= 0 ? &model.materials[static_cast<size_t>(g.material)] : nullptr;
            const UvStreams uvSets = uvStreams(material);
            std::vector<PbrVertex> v(p.vertexCount);
            // CpuDeform.h: the same defaults the CPU deformer starts from
            baseVertices(p, v, material);
            auto vb = buffer(std::as_bytes(std::span(v)), BufferUsage::Vertex, where + " vertices");
            if (!vb) {
                return std::unexpected(vb.error());
            }
            g.vertices = *vb;
            auto ib = buffer(std::as_bytes(std::span(p.indices)), BufferUsage::Index, where + " indices");
            if (!ib) {
                return std::unexpected(ib.error());
            }
            g.indices = *ib;
            g.indexCount = static_cast<uint32_t>(p.indices.size());
            if (!p.joints[0].empty() && !p.weights[0].empty()) {
                // Plan F4 Task 4: 8 influences (JOINTS_1 / WEIGHTS_1; zero weights when absent).
                const bool eight = !p.joints[1].empty() && !p.weights[1].empty();
                std::vector<SkinVertex> s(p.vertexCount, SkinVertex{});
                for (uint32_t i = 0; i < p.vertexCount; ++i) {
                    std::copy(p.joints[0][i].begin(), p.joints[0][i].end(), s[i].joints);
                    std::copy(p.weights[0][i].begin(), p.weights[0][i].end(), s[i].weights);
                    if (eight) {
                        std::copy(p.joints[1][i].begin(), p.joints[1][i].end(), s[i].joints + 4);
                        std::copy(p.weights[1][i].begin(), p.weights[1][i].end(), s[i].weights + 4);
                    }
                }
                auto sb = buffer(std::as_bytes(std::span(s)), BufferUsage::Vertex, where + " skin");
                if (!sb) {
                    return std::unexpected(sb.error());
                }
                g.skin = *sb;
                g.skinned = true;
            }
            if (!p.targets.empty()) {
                g.targetCount = static_cast<uint32_t>(p.targets.size());
                if (t0) {
                    // T0: position deltas of the first 8 targets as MORPH_POSITION0..7 (the vertex-attribute path;
                    // a primitive with more targets, or other deltas, takes the CPU path: Deform.h planDeform).
                    g.targetCount = std::min(g.targetCount, kT0MaxMorphTargets);
                    std::vector<float> a(size_t(p.vertexCount) * kT0MaxMorphTargets * 3, 0.0f);
                    for (uint32_t t = 0; t < g.targetCount; ++t) {
                        if (p.targets[t].position.empty()) {
                            continue;
                        }
                        for (uint32_t i = 0; i < p.vertexCount; ++i) {
                            for (int k = 0; k < 3; ++k) {
                                a[(size_t(i) * kT0MaxMorphTargets + t) * 3 + k] = p.targets[t].position[i][k];
                            }
                        }
                    }
                    auto mb = buffer(std::as_bytes(std::span(a)), BufferUsage::Vertex, where + " morph positions");
                    if (!mb) {
                        return std::unexpected(mb.error());
                    }
                    g.morphAttributes = *mb;
                } else {
                    // Plan F4 Task 4: stride 5 when a target has TEXCOORD (of a set in use) or COLOR_0 deltas (morph.hlsli).
                    bool extra = false;
                    for (const asset::MorphTarget& mt : p.targets) {
                        extra = extra || !mt.texCoord[uvSets.set[0]].empty() || !mt.texCoord[uvSets.set[1]].empty() ||
                                !mt.color0.empty();
                    }
                    g.morphStride = extra ? 5u : 3u;
                    const size_t stride = g.morphStride;
                    std::vector<float> d(size_t(g.targetCount) * p.vertexCount * stride * 4, 0.0f);
                    for (uint32_t t = 0; t < g.targetCount; ++t) {
                        const asset::MorphTarget& mt = p.targets[t];
                        g.tangentDeltas = g.tangentDeltas || !mt.tangent.empty();
                        for (uint32_t i = 0; i < p.vertexCount; ++i) {
                            const size_t base = (size_t(t) * p.vertexCount + i) * stride;
                            const std::vector<asset::Vec3>* streams[3] = {&mt.position, &mt.normal, &mt.tangent};
                            for (int k = 0; k < 3; ++k) {
                                if (!streams[k]->empty()) {
                                    std::copy((*streams[k])[i].begin(), (*streams[k])[i].end(), &d[(base + k) * 4]);
                                }
                            }
                            if (stride == 5) {
                                float* uv = &d[(base + 3) * 4];
                                for (size_t k = 0; k < 2; ++k) {
                                    const std::vector<asset::Vec2>& delta = mt.texCoord[uvSets.set[k]];
                                    if (!delta.empty()) {
                                        std::copy(delta[i].begin(), delta[i].end(), uv + 2 * k);
                                    }
                                }
                                if (!mt.color0.empty()) {
                                    std::copy(mt.color0[i].begin(), mt.color0[i].end(), &d[(base + 4) * 4]);
                                }
                            }
                        }
                    }
                    auto db = buffer(std::as_bytes(std::span(d)), BufferUsage::Storage, where + " morph deltas");
                    if (!db) {
                        return std::unexpected(db.error());
                    }
                    g.morphDeltas = *db;
                }
            }
            meshes_[mi].push_back(g);
        }
    }
    return {};
}

} // namespace eng::renderer
