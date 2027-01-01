// glTF 2.0 loader (plan F3 Task 2; spec §7.1). Order:
//   1. the file (size cap r.Asset.MaxFileBytes), GLB container check (header / chunk lengths vs the file size);
//   2. the JSON parsed once with nlohmann (malformed JSON is an error) for the extension policy (Extensions.cpp),
//      the data-URI base64 check (fastgltf only reports "InvalidURI" without naming the buffer / image) and the
//      raw material "extensions" objects kept for F6;
//   3. fastgltf (pinned v1.0.1) parses the structure with every extension it knows enabled (the policy already
//      rejected the unsupported required ones); external buffers / images are read here, not by fastgltf, so URIs
//      (percent-encoded or raw UTF-8) resolve relative to the file and the size cap applies to them too;
//   4. conversion to ModelData: every index into another array is checked, accessors are decoded with bounds
//      checks (Accessors.cpp), primitives post-processed (Primitives.cpp), images decoded (Images.cpp).
// Every failure is Error{2, message}; nothing here throws past loadGltf (fastgltf is noexcept, nlohmann is used in
// non-throwing mode, std::bad_alloc is caught).
#include "Extensions.h"
#include "Internal.h"

#include "core/CVar.h"
#include "core/Progress.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <new>
#include <optional>
#include <system_error>

namespace eng::asset {

namespace detail {

namespace {

std::string u8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

int hexValue(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

bool isBase64Char(unsigned char ch) {
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '+' || ch == '/';
}

// "data:<mime>;base64,<payload>": the payload is strict base64 (length % 4 == 0, '=' only as 1-2 trailing pads).
bool validBase64DataUri(std::string_view uri) {
    const size_t comma = uri.find(',');
    if (comma == std::string_view::npos) {
        return false;
    }
    const std::string_view header = uri.substr(0, comma);
    if (header.size() < 12 || header.substr(header.size() - 7) != ";base64") {
        return false;
    }
    const std::string_view payload = uri.substr(comma + 1);
    if (payload.size() < 4 || payload.size() % 4 != 0) {
        return false;
    }
    size_t pad = 0;
    while (pad < 2 && payload[payload.size() - 1 - pad] == '=') {
        ++pad;
    }
    for (size_t i = 0; i < payload.size() - pad; ++i) {
        if (!isBase64Char(static_cast<unsigned char>(payload[i]))) {
            return false;
        }
    }
    return true;
}

Result<void> checkDataUris(const nlohmann::json& doc, uint64_t cap) {
    for (const char* key : {"buffers", "images"}) {
        const auto it = doc.find(key);
        if (it == doc.end() || !it->is_array()) {
            continue;
        }
        for (size_t i = 0; i < it->size(); ++i) {
            const auto& e = (*it)[i];
            if (!e.is_object() || !e.contains("uri") || !e["uri"].is_string()) {
                continue;
            }
            const std::string& uri = e["uri"].get_ref<const std::string&>();
            if (uri.rfind("data:", 0) != 0) {
                continue;
            }
            const std::string what = std::format("{} {}", std::string_view(key).substr(0, std::strlen(key) - 1), i);
            if (!validBase64DataUri(uri)) {
                return std::unexpected(fail(what + ": data URI is not valid base64 (\"data:<mime>;base64,<payload>\")"));
            }
            if (uri.size() / 4 * 3 > cap) {
                return std::unexpected(
                    fail(std::format("{}: data URI decodes to more than r.Asset.MaxFileBytes ({} bytes)", what, cap)));
            }
        }
    }
    return {};
}

// GLB container (glTF 2.0 §4.4): 12-byte header, chunk 0 JSON, optional chunk 1 BIN, lengths within the file.
Result<std::string_view> glbJson(std::span<const std::byte> f) {
    const auto u32 = [&](size_t off) {
        uint32_t v = 0;
        std::memcpy(&v, f.data() + off, 4);
        return v;
    };
    if (f.size() < 12) {
        return std::unexpected(fail(std::format("GLB: {} bytes, shorter than the 12-byte header (truncated)", f.size())));
    }
    if (u32(4) != 2) {
        return std::unexpected(fail(std::format("GLB: container version {} (2 expected)", u32(4))));
    }
    const uint64_t length = u32(8);
    if (length > f.size()) {
        return std::unexpected(fail(std::format("GLB: header length {} > file size {} (truncated)", length, f.size())));
    }
    if (length < f.size()) {
        return std::unexpected(fail(std::format("GLB: header length {} != file size {}", length, f.size())));
    }
    uint64_t pos = 12;
    std::string_view json;
    for (int chunk = 0; pos < length; ++chunk) {
        if (pos + 8 > length) {
            return std::unexpected(fail(std::format("GLB chunk {}: header at byte {} past the end (truncated)", chunk, pos)));
        }
        const uint64_t clen = u32(static_cast<size_t>(pos));
        const uint32_t type = u32(static_cast<size_t>(pos) + 4);
        if (pos + 8 + clen > length) {
            return std::unexpected(fail(std::format("GLB chunk {}: length {} at byte {} extends past the end of the {}-byte "
                                                    "file (truncated)",
                                                    chunk, clen, pos, length)));
        }
        if (chunk == 0) {
            if (type != 0x4E4F534Au) { // "JSON"
                return std::unexpected(fail("GLB chunk 0 is not JSON"));
            }
            json = std::string_view(reinterpret_cast<const char*>(f.data() + pos + 8), static_cast<size_t>(clen));
        } else if (chunk == 1 && type != 0x004E4942u) { // "BIN\0"
            // Unknown chunk types are skipped (§4.4.3.3); only a second chunk that claims to be BIN is used.
        }
        pos += 8 + clen;
    }
    if (json.empty()) {
        return std::unexpected(fail("GLB: no JSON chunk"));
    }
    return json;
}

const nlohmann::json* arrayAt(const nlohmann::json& doc, const char* key) {
    const auto it = doc.find(key);
    return it != doc.end() && it->is_array() ? &*it : nullptr;
}

} // namespace

TextureRef textureRef(const Context& c, const fastgltf::TextureInfo& t, float scale, const std::string& what,
                      Result<void>& err) {
    TextureRef r;
    r.texCoord = static_cast<uint32_t>(t.texCoordIndex);
    r.scale = scale;
    if (t.textureIndex >= c.asset.textures.size()) {
        err = std::unexpected(fail(std::format("{}: texture {} does not exist", what, t.textureIndex)));
        return r;
    }
    const fastgltf::Texture& tex = c.asset.textures[t.textureIndex];
    // KHR_texture_basisu / EXT_texture_webp (plan F3 Task 3, both decoded here): the extension's source is preferred;
    // the core `source`, when present, is the fallback for loaders without the extension.
    const auto src = tex.basisuImageIndex ? tex.basisuImageIndex
                     : tex.webpImageIndex ? tex.webpImageIndex
                                          : tex.imageIndex;
    if (src) {
        if (*src >= c.asset.images.size()) {
            err = std::unexpected(fail(std::format("{}: texture {} image {} does not exist", what, t.textureIndex, *src)));
            return r;
        }
        r.image = static_cast<int>(*src);
    }
    if (tex.samplerIndex) {
        if (*tex.samplerIndex >= c.asset.samplers.size()) {
            err = std::unexpected(
                fail(std::format("{}: texture {} sampler {} does not exist", what, t.textureIndex, *tex.samplerIndex)));
            return r;
        }
        r.sampler = static_cast<int>(*tex.samplerIndex);
    }
    applyTextureTransform(c, t, what, r); // plan F6 Task 2 (Materials.cpp)
    return r;
}

void readInteractivity(const Context& c, ModelData& m) {
    const auto extensions = c.json.find("extensions");
    if (extensions == c.json.end() || !extensions->is_object()) {
        return;
    }
    const auto graph = extensions->find("KHR_interactivity");
    if (graph == extensions->end()) {
        return;
    }
    constexpr uint32_t kMaxDepth = 128; // engine/interactivity Graph.h kMaxJsonDepth
    if (nestedDeeperThan(*graph, kMaxDepth)) {
        m.interactivityProblem = std::format("nested deeper than {} levels", kMaxDepth);
        c.warn(std::format("KHR_interactivity is {}: loaded without interactivity", m.interactivityProblem));
        return;
    }
    m.interactivityJson = graph->dump();
}

namespace {
std::atomic<uint64_t> depthMeasurementCount{0};
}

uint64_t depthMeasurements() {
    return depthMeasurementCount;
}

bool nestedDeeperThan(const nlohmann::json& value, uint32_t levels) {
    ++depthMeasurementCount;
    std::vector<std::pair<const nlohmann::json*, uint32_t>> stack{{&value, 1u}};
    while (!stack.empty()) {
        const auto [v, level] = stack.back();
        stack.pop_back();
        if (!v->is_structured()) {
            continue;
        }
        if (level > levels) {
            return true;
        }
        for (const nlohmann::json& child : *v) {
            if (child.is_structured()) {
                stack.emplace_back(&child, level + 1);
            }
        }
    }
    return false;
}

namespace {

Mat4 identity() {
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

Result<ModelData> convert(Context& c) {
    const fastgltf::Asset& a = c.asset;
    ModelData m;
    m.extensionsUsed = a.extensionsUsed;
    // Of the file: fastgltf gets a copy without the names that it does not know (loadGltf). They are all strings here.
    if (const nlohmann::json* required = arrayAt(c.json, "extensionsRequired")) {
        m.extensionsRequired = required->get<std::vector<std::string>>();
    }
    m.variants = a.materialVariants; // KHR_materials_variants (plan F6 Task 2)
    readInteractivity(c, m);
    const auto checkIndex = [](size_t i, size_t n, const std::string& what) -> Result<void> {
        if (i >= n) {
            return std::unexpected(fail(std::format("{} {} does not exist ({} available)", what, i, n)));
        }
        return {};
    };

    // Samplers.
    for (const fastgltf::Sampler& s : a.samplers) {
        Sampler o;
        if (s.magFilter) {
            o.magFilter = *s.magFilter == fastgltf::Filter::Nearest ? Filter::Nearest : Filter::Linear;
        }
        if (s.minFilter) {
            switch (*s.minFilter) {
            case fastgltf::Filter::Nearest: o.minFilter = Filter::Nearest, o.mipFilter = MipFilter::None; break;
            case fastgltf::Filter::Linear: o.minFilter = Filter::Linear, o.mipFilter = MipFilter::None; break;
            case fastgltf::Filter::NearestMipMapNearest: o.minFilter = Filter::Nearest, o.mipFilter = MipFilter::Nearest; break;
            case fastgltf::Filter::LinearMipMapNearest: o.minFilter = Filter::Linear, o.mipFilter = MipFilter::Nearest; break;
            case fastgltf::Filter::NearestMipMapLinear: o.minFilter = Filter::Nearest, o.mipFilter = MipFilter::Linear; break;
            case fastgltf::Filter::LinearMipMapLinear: o.minFilter = Filter::Linear, o.mipFilter = MipFilter::Linear; break;
            }
        }
        const auto wrap = [](fastgltf::Wrap w) {
            return w == fastgltf::Wrap::ClampToEdge      ? Wrap::ClampToEdge
                   : w == fastgltf::Wrap::MirroredRepeat ? Wrap::MirroredRepeat
                                                         : Wrap::Repeat;
        };
        o.wrapS = wrap(s.wrapS);
        o.wrapT = wrap(s.wrapT);
        m.samplers.push_back(o);
    }

    // Materials (before images: colour space by usage; before meshes: missing UV sets, tangents).
    const nlohmann::json* jm = arrayAt(c.json, "materials");
    for (size_t i = 0; i < a.materials.size(); ++i) {
        const fastgltf::Material& s = a.materials[i];
        const std::string what = std::format("material {}", i);
        Material o;
        o.name = s.name;
        o.baseColorFactor = {s.pbrData.baseColorFactor[0], s.pbrData.baseColorFactor[1], s.pbrData.baseColorFactor[2],
                             s.pbrData.baseColorFactor[3]};
        o.metallicFactor = s.pbrData.metallicFactor;
        o.roughnessFactor = s.pbrData.roughnessFactor;
        o.emissiveFactor = {s.emissiveFactor[0], s.emissiveFactor[1], s.emissiveFactor[2]};
        Result<void> err;
        if (s.pbrData.baseColorTexture) {
            o.baseColor = textureRef(c, *s.pbrData.baseColorTexture, 1.0f, what, err);
        }
        if (s.pbrData.metallicRoughnessTexture) {
            o.metallicRoughness = textureRef(c, *s.pbrData.metallicRoughnessTexture, 1.0f, what, err);
        }
        if (s.normalTexture) {
            o.normal = textureRef(c, *s.normalTexture, s.normalTexture->scale, what, err);
        }
        if (s.occlusionTexture) {
            o.occlusion = textureRef(c, *s.occlusionTexture, s.occlusionTexture->strength, what, err);
        }
        if (s.emissiveTexture) {
            o.emissive = textureRef(c, *s.emissiveTexture, 1.0f, what, err);
        }
        if (!err) {
            return std::unexpected(err.error());
        }
        o.alphaMode = s.alphaMode == fastgltf::AlphaMode::Mask    ? AlphaMode::Mask
                      : s.alphaMode == fastgltf::AlphaMode::Blend ? AlphaMode::Blend
                                                                  : AlphaMode::Opaque;
        o.alphaCutoff = s.alphaCutoff;
        o.doubleSided = s.doubleSided;
        const nlohmann::json* ext = nullptr;
        if (jm && i < jm->size() && (*jm)[i].is_object() && (*jm)[i].contains("extensions")) {
            ext = &(*jm)[i]["extensions"];
            o.extensionsJson = ext->dump();
        }
        if (auto r = convertMaterialExtensions(c, i, s, ext, o); !r) { // plan F6 Task 2 (Materials.cpp)
            return std::unexpected(r.error());
        }
        m.materials.push_back(std::move(o));
    }

    if (auto r = readImageBasedLights(c, m); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = loadImages(c, m); !r) {
        return std::unexpected(r.error());
    }

    // Meshes.
    size_t primitives = 0, primitivesDone = 0;
    for (const fastgltf::Mesh& mesh : a.meshes) {
        primitives += mesh.primitives.size();
    }
    for (size_t i = 0; i < a.meshes.size(); ++i) {
        const fastgltf::Mesh& s = a.meshes[i];
        Mesh o;
        o.name = s.name;
        o.weights.assign(s.weights.begin(), s.weights.end());
        for (size_t p = 0; p < s.primitives.size(); ++p) {
            reportProgress(LoadProgress::Stage::Geometry, primitivesDone++, primitives);
            if (auto r = checkCancel(c.options); !r) {
                return std::unexpected(r.error());
            }
            Primitive prim;
            auto ok = buildPrimitive(c, m, i, p, s.primitives[p], prim);
            if (!ok) {
                return std::unexpected(ok.error());
            }
            if (*ok) {
                if (!o.weights.empty() && prim.targets.size() != o.weights.size()) {
                    c.warn(std::format("mesh {} primitive {}: {} morph targets, mesh.weights has {}", i, p,
                                       prim.targets.size(), o.weights.size()));
                }
                o.primitives.push_back(std::move(prim));
            }
        }
        m.meshes.push_back(std::move(o));
    }
    reportProgress(LoadProgress::Stage::Geometry, primitives, primitives);

    // Cameras.
    for (const fastgltf::Camera& s : a.cameras) {
        Camera o;
        o.name = s.name;
        if (const auto* p = std::get_if<fastgltf::Camera::Perspective>(&s.camera)) {
            o.type = Camera::Type::Perspective;
            o.yfov = p->yfov;
            o.aspectRatio = p->aspectRatio ? *p->aspectRatio : 0.0f;
            o.znear = p->znear;
            o.zfar = p->zfar ? *p->zfar : 0.0f;
        } else if (const auto* q = std::get_if<fastgltf::Camera::Orthographic>(&s.camera)) {
            o.type = Camera::Type::Orthographic;
            o.xmag = q->xmag;
            o.ymag = q->ymag;
            o.znear = q->znear;
            o.zfar = q->zfar;
        }
        m.cameras.push_back(std::move(o));
    }

    // Lights (KHR_lights_punctual).
    for (const fastgltf::Light& s : a.lights) {
        Light o;
        o.name = s.name;
        o.type = s.type == fastgltf::LightType::Directional ? Light::Type::Directional
                 : s.type == fastgltf::LightType::Spot      ? Light::Type::Spot
                                                            : Light::Type::Point;
        o.color = {s.color[0], s.color[1], s.color[2]};
        o.intensity = s.intensity;
        o.range = s.range ? *s.range : 0.0f;
        o.innerConeAngle = s.innerConeAngle ? *s.innerConeAngle : 0.0f;
        o.outerConeAngle = s.outerConeAngle ? *s.outerConeAngle : 0.785398163f;
        m.lights.push_back(std::move(o));
    }

    // Nodes: indices checked, parent links set, every node at most one parent and no cycles.
    m.nodes.resize(a.nodes.size());
    for (size_t i = 0; i < a.nodes.size(); ++i) {
        const fastgltf::Node& s = a.nodes[i];
        Node& o = m.nodes[i];
        const std::string what = std::format("node {}", i);
        o.name = s.name;
        if (s.meshIndex) {
            if (auto r = checkIndex(*s.meshIndex, a.meshes.size(), what + ": mesh"); !r) {
                return std::unexpected(r.error());
            }
            o.mesh = static_cast<int>(*s.meshIndex);
        }
        if (s.cameraIndex) {
            if (auto r = checkIndex(*s.cameraIndex, a.cameras.size(), what + ": camera"); !r) {
                return std::unexpected(r.error());
            }
            o.camera = static_cast<int>(*s.cameraIndex);
        }
        if (s.skinIndex) {
            if (auto r = checkIndex(*s.skinIndex, a.skins.size(), what + ": skin"); !r) {
                return std::unexpected(r.error());
            }
            o.skin = static_cast<int>(*s.skinIndex);
        }
        if (s.lightIndex) {
            if (auto r = checkIndex(*s.lightIndex, a.lights.size(), what + ": light"); !r) {
                return std::unexpected(r.error());
            }
            o.light = static_cast<int>(*s.lightIndex);
        }
        o.weights.assign(s.weights.begin(), s.weights.end());
        if (auto r = convertNodeExtensions(c, i, s, o); !r) { // KHR_node_visibility, EXT_mesh_gpu_instancing (F6)
            return std::unexpected(r.error());
        }
        if (const auto* trs = std::get_if<fastgltf::TRS>(&s.transform)) {
            o.translation = {trs->translation[0], trs->translation[1], trs->translation[2]};
            o.rotation = {trs->rotation[0], trs->rotation[1], trs->rotation[2], trs->rotation[3]};
            o.scale = {trs->scale[0], trs->scale[1], trs->scale[2]};
        } else if (const auto* mat = std::get_if<fastgltf::math::nmat4x4>(&s.transform)) {
            o.hasMatrix = true;
            for (size_t col = 0; col < 4; ++col) {
                for (size_t row = 0; row < 4; ++row) {
                    o.matrix[col * 4 + row] = (*mat)[col][row];
                }
            }
        }
        for (const size_t ch : s.children) {
            if (auto r = checkIndex(ch, a.nodes.size(), what + ": child node"); !r) {
                return std::unexpected(r.error());
            }
            o.children.push_back(static_cast<int>(ch));
        }
    }
    for (size_t i = 0; i < m.nodes.size(); ++i) {
        for (const int ch : m.nodes[i].children) {
            if (m.nodes[ch].parent != -1 || static_cast<size_t>(ch) == i) {
                return std::unexpected(fail(std::format("node {} has more than one parent (glTF requires a tree)", ch)));
            }
            m.nodes[ch].parent = static_cast<int>(i);
        }
    }
    // Cycle check in linear time: walk each parent chain once, colouring nodes (0 = unvisited, 1 = on the current
    // chain, 2 = known to reach a root). Every node has at most one parent (checked above).
    {
        std::vector<uint8_t> state(m.nodes.size(), 0);
        std::vector<size_t> chain;
        for (size_t i = 0; i < m.nodes.size(); ++i) {
            chain.clear();
            size_t n = i;
            for (;;) {
                if (state[n] == 2) {
                    break;
                }
                if (state[n] == 1) {
                    return std::unexpected(fail(std::format("node {}: the node hierarchy has a cycle", n)));
                }
                state[n] = 1;
                chain.push_back(n);
                if (m.nodes[n].parent < 0) {
                    break;
                }
                n = static_cast<size_t>(m.nodes[n].parent);
            }
            for (const size_t k : chain) {
                state[k] = 2;
            }
        }
    }

    // Scenes.
    for (size_t i = 0; i < a.scenes.size(); ++i) {
        Scene o;
        o.name = a.scenes[i].name;
        for (const size_t n : a.scenes[i].nodeIndices) {
            if (auto r = checkIndex(n, a.nodes.size(), std::format("scene {}: node", i)); !r) {
                return std::unexpected(r.error());
            }
            o.nodes.push_back(static_cast<int>(n));
        }
        m.scenes.push_back(std::move(o));
    }
    if (auto r = readSceneLights(c, m); !r) {
        return std::unexpected(r.error());
    }
    if (a.defaultScene) {
        if (auto r = checkIndex(*a.defaultScene, a.scenes.size(), "default scene"); !r) {
            return std::unexpected(r.error());
        }
        m.defaultScene = static_cast<int>(*a.defaultScene);
    }

    // Skins.
    for (size_t i = 0; i < a.skins.size(); ++i) {
        const fastgltf::Skin& s = a.skins[i];
        const std::string what = std::format("skin {}", i);
        Skin o;
        o.name = s.name;
        for (const size_t j : s.joints) {
            if (auto r = checkIndex(j, a.nodes.size(), what + ": joint node"); !r) {
                return std::unexpected(r.error());
            }
            o.joints.push_back(static_cast<int>(j));
        }
        if (s.skeleton) {
            if (auto r = checkIndex(*s.skeleton, a.nodes.size(), what + ": skeleton node"); !r) {
                return std::unexpected(r.error());
            }
            o.skeleton = static_cast<int>(*s.skeleton);
        }
        o.inverseBindMatrices.assign(o.joints.size(), identity());
        if (s.inverseBindMatrices) {
            uint32_t comps = 0;
            auto f = readFloats(c, *s.inverseBindMatrices, comps);
            if (!f) {
                return std::unexpected(f.error());
            }
            if (comps != 16 || f->size() / 16 < o.joints.size()) {
                return std::unexpected(fail(std::format("{}: inverseBindMatrices must be MAT4 with {} elements", what,
                                                        o.joints.size())));
            }
            for (size_t j = 0; j < o.joints.size(); ++j) {
                std::copy_n(f->begin() + static_cast<ptrdiff_t>(j * 16), 16, o.inverseBindMatrices[j].begin());
            }
        }
        m.skins.push_back(std::move(o));
    }

    // Skin caps and the JOINTS check (plan F4 Task 2, Review Focus 1). A skin with more than r.Asset.MaxJoints joints is
    // ignored: its nodes draw unskinned (warning). For every node with a (kept) skin and a mesh, every JOINTS_0 / 1
    // value must index one of the skin's joints, whatever its weight (glTF-Validator ACCESSOR_JOINTS_INDEX_OOB checks
    // every value, also those with weight 0): an out-of-range index never reaches the GPU. The largest JOINTS value of
    // a mesh is computed once (on the first skinned node that uses it) and each node compares that one number with its
    // skin's joint count, so many nodes sharing one large mesh stay linear (f04.t02 review round 3: a per-node scan was
    // nodes x vertices). Only a failing node rescans its mesh once, for the first offending value, then the load stops.
    std::vector<uint8_t> skinIgnored(m.skins.size(), 0);
    for (size_t i = 0; i < m.skins.size(); ++i) {
        if (m.skins[i].joints.size() > c.options.maxJoints) {
            skinIgnored[i] = 1;
            c.warn(std::format("skin {}: {} joints exceed r.Asset.MaxJoints ({}): the skin is ignored, its nodes draw "
                               "unskinned",
                               i, m.skins[i].joints.size(), c.options.maxJoints));
        }
    }
    std::vector<std::optional<int64_t>> maxJointValue(m.meshes.size()); // per mesh: largest JOINTS value, -1 = none
    for (size_t n = 0; n < m.nodes.size(); ++n) {
        Node& node = m.nodes[n];
        if (node.skin < 0) {
            continue;
        }
        if (skinIgnored[node.skin]) {
            node.skin = -1;
            continue;
        }
        if (node.mesh < 0) {
            continue;
        }
        const size_t count = m.skins[node.skin].joints.size();
        const std::vector<Primitive>& prims = m.meshes[node.mesh].primitives;
        if (std::any_of(prims.begin(), prims.end(), [](const Primitive& p) { return p.splats != nullptr; })) {
            c.warn(std::format("node {}: the skin is ignored by KHR_gaussian_splatting primitives", n)); // plan F6b Task 1
        }
        if (!maxJointValue[node.mesh]) {
            uint32_t mx = 0;
            bool any = false;
            for (const Primitive& prim : prims) {
                for (size_t set = 0; set < 2; ++set) {
                    for (const auto& j : prim.joints[set]) {
                        for (size_t k = 0; k < 4; ++k) {
                            mx = std::max<uint32_t>(mx, j[k]);
                            any = true;
                        }
                    }
                }
            }
            maxJointValue[node.mesh] = any ? int64_t(mx) : -1;
        }
        if (*maxJointValue[node.mesh] < 0 || uint64_t(*maxJointValue[node.mesh]) < count) {
            continue;
        }
        for (const Primitive& prim : prims) {
            for (size_t set = 0; set < 2; ++set) {
                for (const auto& j : prim.joints[set]) {
                    for (size_t k = 0; k < 4; ++k) {
                        if (j[k] >= count) {
                            return std::unexpected(fail(std::format("node {}: JOINTS index {} >= skin {} joint count {}",
                                                                    n, j[k], node.skin, count)));
                        }
                    }
                }
            }
        }
    }

    // Animations (plan F4 Task 2). Channel targets come from the raw JSON (fastgltf v1.0.1 leaves AnimationChannel::path
    // uninitialised for "pointer"), samplers are checked before and after decoding (exit 2 = what the glTF-Validator
    // rejects; caps give a warning):
    //   bounds of both accessors (no allocation) -> r.Asset.MaxAnimationKeys (the sampler and its channels dropped) ->
    //   decode -> input SCALAR, finite, >= 0, strictly increasing; output finite -> per channel: the output type of
    //   the path and its element count (keys x (CUBICSPLINE ? 3 : 1) x (weights ? morph targets : 1)).
    // The morph target count of each mesh (its largest primitive's), once: a weights channel reads it instead of
    // walking the mesh's primitives (channels x primitives otherwise, f04.t02 review round 3).
    std::vector<uint64_t> meshTargets(a.meshes.size(), 0);
    for (size_t i = 0; i < a.meshes.size(); ++i) {
        for (const fastgltf::Primitive& fp : a.meshes[i].primitives) {
            meshTargets[i] = std::max<uint64_t>(meshTargets[i], fp.targets.size());
        }
    }
    const nlohmann::json* janims = arrayAt(c.json, "animations");
    if (!a.animations.empty() && (!janims || janims->size() != a.animations.size())) {
        return std::unexpected(fail("animations: the JSON and the parsed document disagree"));
    }
    for (size_t i = 0; i < a.animations.size(); ++i) {
        if (auto r = checkCancel(c.options); !r) {
            return std::unexpected(r.error());
        }
        const fastgltf::Animation& s = a.animations[i];
        const std::string what = std::format("animation {}", i);
        const nlohmann::json* jch = arrayAt((*janims)[i], "channels");
        if (s.channels.size() != (jch ? jch->size() : 0)) {
            return std::unexpected(fail(what + ": the JSON and the parsed channel lists disagree"));
        }
        Animation o;
        o.name = s.name;
        std::vector<uint8_t> dropped(s.samplers.size(), 0);
        std::vector<uint32_t> keys(s.samplers.size(), 0);
        for (size_t k = 0; k < s.samplers.size(); ++k) {
            const fastgltf::AnimationSampler& sm = s.samplers[k];
            const std::string ws = std::format("{} sampler {}", what, k);
            AnimationSampler os;
            os.interpolation = sm.interpolation == fastgltf::AnimationInterpolation::Step ? AnimationSampler::Interpolation::Step
                               : sm.interpolation == fastgltf::AnimationInterpolation::CubicSpline
                                   ? AnimationSampler::Interpolation::CubicSpline
                                   : AnimationSampler::Interpolation::Linear;
            if (sm.inputAccessor >= a.accessors.size() || sm.outputAccessor >= a.accessors.size()) {
                return std::unexpected(fail(ws + ": accessor does not exist"));
            }
            if (a.accessors[sm.inputAccessor].type != fastgltf::AccessorType::Scalar) {
                return std::unexpected(fail(ws + ": input must be SCALAR"));
            }
            // glTF 2.0 section 3.11: key times are FLOAT (validator ANIMATION_SAMPLER_INPUT_ACCESSOR_INVALID_FORMAT).
            if (a.accessors[sm.inputAccessor].componentType != fastgltf::ComponentType::Float) {
                return std::unexpected(fail(ws + ": input must be FLOAT"));
            }
            for (const size_t acc : {sm.inputAccessor, sm.outputAccessor}) {
                if (auto r = validateAccessor(c, acc); !r) {
                    return std::unexpected(r.error());
                }
            }
            const uint64_t n = a.accessors[sm.inputAccessor].count;
            if (n > c.options.maxAnimationKeys) {
                dropped[k] = 1;
                c.warn(std::format("{}: {} keys exceed r.Asset.MaxAnimationKeys ({}): the sampler and its channels are "
                                   "dropped",
                                   ws, n, c.options.maxAnimationKeys));
                o.samplers.push_back(std::move(os));
                continue;
            }
            uint32_t comps = 0;
            auto in = readFloats(c, sm.inputAccessor, comps);
            if (!in) {
                return std::unexpected(in.error());
            }
            auto out = readFloats(c, sm.outputAccessor, comps);
            if (!out) {
                return std::unexpected(out.error());
            }
            for (size_t t = 0; t < in->size(); ++t) {
                const float v = (*in)[t];
                if (!std::isfinite(v)) {
                    return std::unexpected(fail(std::format("{}: non-finite value in input (key {})", ws, t)));
                }
                if (v < 0.0f) {
                    return std::unexpected(fail(std::format("{}: input time < 0 (key {}: {})", ws, t, v)));
                }
                if (t > 0 && !(v > (*in)[t - 1])) {
                    return std::unexpected(fail(std::format("{}: input times must be strictly increasing (key {}: {} after "
                                                            "{})",
                                                            ws, t, v, (*in)[t - 1])));
                }
            }
            for (size_t t = 0; t < out->size(); ++t) {
                if (!std::isfinite((*out)[t])) {
                    return std::unexpected(fail(std::format("{}: non-finite value in output (element {})", ws, t / comps)));
                }
            }
            keys[k] = static_cast<uint32_t>(in->size());
            os.input = std::move(*in);
            os.output = std::move(*out);
            os.outputComponents = comps;
            o.samplers.push_back(std::move(os));
        }
        for (size_t k = 0; k < s.channels.size(); ++k) {
            const fastgltf::AnimationChannel& ch = s.channels[k];
            const std::string wc = std::format("{} channel {}", what, k);
            const nlohmann::json& jc = (*jch)[k];
            AnimationChannel oc;
            if (auto r = checkIndex(ch.samplerIndex, s.samplers.size(), wc + ": sampler"); !r) {
                return std::unexpected(r.error());
            }
            oc.sampler = static_cast<int>(ch.samplerIndex);
            const nlohmann::json* target = jc.contains("target") && jc["target"].is_object() ? &jc["target"] : nullptr;
            const std::string path =
                target && target->contains("path") && (*target)["path"].is_string() ? (*target)["path"].get<std::string>() : "";
            if (path == "translation") {
                oc.path = AnimationChannel::Path::Translation;
            } else if (path == "rotation") {
                oc.path = AnimationChannel::Path::Rotation;
            } else if (path == "scale") {
                oc.path = AnimationChannel::Path::Scale;
            } else if (path == "weights") {
                oc.path = AnimationChannel::Path::Weights;
            } else if (path == "pointer") {
                oc.path = AnimationChannel::Path::Pointer;
            } else {
                c.warn(std::format("{}: target.path '{}' is not supported: the channel is ignored", wc, path));
                continue;
            }
            if (ch.nodeIndex && oc.path != AnimationChannel::Path::Pointer) {
                if (auto r = checkIndex(*ch.nodeIndex, a.nodes.size(), wc + ": node"); !r) {
                    return std::unexpected(r.error());
                }
                oc.node = static_cast<int>(*ch.nodeIndex);
            }
            if (oc.path == AnimationChannel::Path::Pointer) {
                // KHR_animation_pointer: target.extensions.KHR_animation_pointer.pointer, a JSON pointer (RFC 6901):
                // a leading '/', '~' only as ~0 / ~1 (the extension schema's pattern; the validator's PATTERN_MISMATCH).
                // Kept as written (escaped); the property is resolved in plan F4 Task 5.
                const nlohmann::json* ext = target->contains("extensions") && (*target)["extensions"].is_object() &&
                                                    (*target)["extensions"].contains("KHR_animation_pointer")
                                                ? &(*target)["extensions"]["KHR_animation_pointer"]
                                                : nullptr;
                if (ext && ext->is_object() && ext->contains("pointer") && (*ext)["pointer"].is_string()) {
                    oc.pointer = (*ext)["pointer"].get<std::string>();
                }
            }
            if (oc.node < 0 && oc.pointer.empty()) {
                c.info(std::format("{}: neither a node nor a pointer: the channel is ignored", wc));
                continue;
            }
            if (oc.path == AnimationChannel::Path::Pointer) {
                const std::string& ptr = oc.pointer;
                if (ptr.front() != '/') {
                    return std::unexpected(fail(std::format("{}: KHR_animation_pointer pointer '{}' must start with '/'",
                                                            wc, ptr)));
                }
                for (size_t q = 0; q < ptr.size(); ++q) {
                    if (ptr[q] == '~' && (q + 1 >= ptr.size() || (ptr[q + 1] != '0' && ptr[q + 1] != '1'))) {
                        return std::unexpected(fail(std::format("{}: KHR_animation_pointer pointer '{}': bad '~' escape "
                                                                "(only ~0 and ~1)",
                                                                wc, ptr)));
                    }
                }
            }
            if (dropped[oc.sampler]) {
                continue; // warned with the sampler
            }
            if (oc.path != AnimationChannel::Path::Pointer) {
                // Output type of the path and the element count (glTF 2.0 §3.11; validator
                // ANIMATION_SAMPLER_OUTPUT_ACCESSOR_INVALID_FORMAT / _INVALID_COUNT).
                const fastgltf::Accessor& out = a.accessors[s.samplers[oc.sampler].outputAccessor];
                const bool rot = oc.path == AnimationChannel::Path::Rotation;
                const bool wts = oc.path == AnimationChannel::Path::Weights;
                const fastgltf::AccessorType want = rot   ? fastgltf::AccessorType::Vec4
                                                    : wts ? fastgltf::AccessorType::Scalar
                                                          : fastgltf::AccessorType::Vec3;
                if (out.type != want) {
                    return std::unexpected(fail(std::format("{}: {} output must be {}", wc, path,
                                                            rot ? "VEC4" : wts ? "SCALAR" : "VEC3")));
                }
                // Component type (glTF 2.0 section 3.11, validator ANIMATION_SAMPLER_OUTPUT_ACCESSOR_INVALID_FORMAT;
                // f04.t02 review round 3): translation / scale FLOAT only; rotation / weights FLOAT or a normalized
                // BYTE / UNSIGNED_BYTE / SHORT / UNSIGNED_SHORT (pinned validator measured on each combination).
                const fastgltf::ComponentType ct = out.componentType;
                const bool normInt = out.normalized && (ct == fastgltf::ComponentType::Byte ||
                                                        ct == fastgltf::ComponentType::UnsignedByte ||
                                                        ct == fastgltf::ComponentType::Short ||
                                                        ct == fastgltf::ComponentType::UnsignedShort);
                if (ct != fastgltf::ComponentType::Float && !((rot || wts) && normInt)) {
                    return std::unexpected(fail(std::format("{}: {} output must be FLOAT{}", wc, path,
                                                            rot || wts ? " or a normalized BYTE / UNSIGNED_BYTE / SHORT / "
                                                                         "UNSIGNED_SHORT"
                                                                       : "")));
                }
                uint64_t targets = 1;
                if (wts) {
                    const int mesh = m.nodes[oc.node].mesh;
                    targets = mesh >= 0 ? meshTargets[mesh] : 0;
                }
                const bool cubic = o.samplers[oc.sampler].interpolation == AnimationSampler::Interpolation::CubicSpline;
                const uint64_t expected = uint64_t(keys[oc.sampler]) * (cubic ? 3u : 1u) * targets;
                if (out.count != expected) {
                    return std::unexpected(fail(std::format("{}: output has {} elements, expected {}", wc, out.count,
                                                            expected)));
                }
            }
            o.channels.push_back(std::move(oc));
        }
        m.animations.push_back(std::move(o));
    }

    // Morph target cap (plan F4 Task 2, after the weights counts above, which use the file's target count): a
    // primitive with more than r.Asset.MaxMorphTargets targets keeps the first ones (warning). node / mesh weights keep
    // the file's length (animation outputs are laid out by it); the renderer uses the first targets' weights.
    for (size_t i = 0; i < m.meshes.size(); ++i) {
        for (size_t p = 0; p < m.meshes[i].primitives.size(); ++p) {
            Primitive& prim = m.meshes[i].primitives[p];
            if (prim.targets.size() > c.options.maxMorphTargets) {
                c.warn(std::format("mesh {} primitive {}: {} morph targets exceed r.Asset.MaxMorphTargets ({}): the first "
                                   "{} are used",
                                   i, p, prim.targets.size(), c.options.maxMorphTargets, c.options.maxMorphTargets));
                prim.targets.resize(c.options.maxMorphTargets);
            }
        }
    }
    return m;
}

} // namespace

Result<std::vector<std::byte>> readFileCapped(const std::filesystem::path& p, uint64_t cap, const std::string& what) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(p, ec)) {
        return std::unexpected(fail(std::format("{}: cannot open '{}': not a file", what, u8(p))));
    }
    const uint64_t size = std::filesystem::file_size(p, ec);
    if (ec) {
        return std::unexpected(fail(std::format("{}: cannot read '{}': {}", what, u8(p), ec.message())));
    }
    if (size > cap) {
        return std::unexpected(fail(std::format("{}: '{}' is {} bytes, more than r.Asset.MaxFileBytes ({} bytes)", what,
                                                u8(p), size, cap)));
    }
    std::ifstream in(p, std::ios::binary);
    if (!in) {
        return std::unexpected(fail(std::format("{}: cannot open '{}'", what, u8(p))));
    }
    std::vector<std::byte> bytes(static_cast<size_t>(size));
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    if (static_cast<uint64_t>(in.gcount()) != size) {
        return std::unexpected(fail(std::format("{}: short read of '{}'", what, u8(p))));
    }
    return bytes;
}

Result<std::filesystem::path> resolveUri(const std::filesystem::path& baseDir, const std::string& uri,
                                         const std::string& what) {
    if (uri.empty()) {
        return std::unexpected(fail(what + ": empty URI"));
    }
    if (uri.find("://") != std::string::npos || uri.rfind("file:", 0) == 0) {
        return std::unexpected(fail(std::format("{}: URI '{}' is not a relative path (remote / file URIs are not "
                                                "loaded)",
                                                what, uri)));
    }
    std::string decoded;
    for (size_t i = 0; i < uri.size(); ++i) {
        if (uri[i] == '%' && i + 2 < uri.size() && hexValue(uri[i + 1]) >= 0 && hexValue(uri[i + 2]) >= 0) {
            decoded.push_back(static_cast<char>(hexValue(uri[i + 1]) * 16 + hexValue(uri[i + 2])));
            i += 2;
        } else {
            decoded.push_back(uri[i]);
        }
    }
    if (decoded.find('\0') != std::string::npos) {
        return std::unexpected(fail(what + ": URI contains a NUL byte"));
    }
    const std::filesystem::path rel(std::u8string(decoded.begin(), decoded.end()));
    if (rel.is_absolute() || rel.has_root_name() || rel.has_root_directory()) {
        return std::unexpected(fail(std::format("{}: URI '{}' is an absolute path", what, uri)));
    }
    return (baseDir / rel).lexically_normal();
}

} // namespace detail

Result<ModelData> loadGltf(const std::filesystem::path& path, const LoadOptions& options, std::vector<Diagnostic>* diags) {
    using namespace detail;
    try {
        LoadOptions opts = options;
        opts.maxTextureSize = std::max(1u, opts.maxTextureSize);
        auto file = readFileCapped(path, opts.maxFileBytes, "glTF file");
        if (!file) {
            return std::unexpected(file.error());
        }
        if (auto r = checkCancel(opts); !r) {
            return std::unexpected(r.error());
        }
        const std::span<const std::byte> bytes(*file);
        if (bytes.empty()) {
            return std::unexpected(fail(std::format("'{}': empty file", u8(path))));
        }
        const bool glb = bytes.size() >= 4 && std::memcmp(bytes.data(), "glTF", 4) == 0;
        std::string_view jsonText;
        if (glb) {
            auto j = glbJson(bytes);
            if (!j) {
                return std::unexpected(j.error());
            }
            jsonText = *j;
        } else {
            jsonText = std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            if (jsonText.size() >= 3 && static_cast<unsigned char>(jsonText[0]) == 0xEF &&
                static_cast<unsigned char>(jsonText[1]) == 0xBB && static_cast<unsigned char>(jsonText[2]) == 0xBF) {
                jsonText.remove_prefix(3); // UTF-8 BOM
            }
        }
        const nlohmann::json doc = nlohmann::json::parse(jsonText, nullptr, /*allow_exceptions=*/false);
        if (doc.is_discarded() || !doc.is_object()) {
            return std::unexpected(fail(std::format("'{}': invalid JSON (not a glTF JSON object)", u8(path))));
        }
        std::vector<Diagnostic> local;
        std::vector<Diagnostic>* d = diags ? diags : &local;
        if (auto r = checkExtensions(doc, d); !r) {
            return std::unexpected(r.error());
        }
        if (auto r = checkDataUris(doc, opts.maxFileBytes); !r) {
            return std::unexpected(r.error());
        }

        // Plan F6 Task 2 review (Review Focus 1, F3 parity rule): the pinned validator does not check
        // KHR_node_visibility, so a non-boolean `visible` is a warning and the schema default true, not exit 2.
        // convertNodeExtensions reads every node's `visible` from the raw JSON (nodeExtensionValue). fastgltf refuses
        // such a file (InvalidGltf); plan F6 Task 3: it parses a copy of the file whose non-boolean values are `true`
        // instead (Task 2 disabled the extension in fastgltf, which fails with MissingExtensions once the file lists
        // KHR_node_visibility in extensionsRequired; the f06 fixture bad/visible_not_bool_required.gltf).
        // Plan F16 Task 1: the same for `hoverable` and `selectable`. A file nested deeper than fastgltf reads (1024
        // levels) is left as it is and refused below: the copy would recurse.
        // Plan F16 Task 6: the copy also leaves out of extensionsRequired the names that this loader supports and fastgltf
        // does not know (KHR_interactivity, KHR_node_hoverability, KHR_node_selectability, KHR_materials_retroreflection,
        // KHR_gaussian_splatting): it fails with UnknownRequiredExtension, whatever its parser options are. checkExtensions
        // above has already refused every name that the loader does not support.
        std::vector<std::byte> patched;
        {
            nlohmann::json fixed;
            bool any = false;
            std::optional<bool> tooDeep; // measured once, at the first change
            if (const nlohmann::json* required = arrayAt(doc, "extensionsRequired")) {
                const auto unknownToFastgltf = [](const nlohmann::json& v) {
                    if (!v.is_string()) {
                        return false; // refused by fastgltf
                    }
                    const std::string& name = v.get_ref<const std::string&>();
                    return std::none_of(fastgltf::extensionStrings.begin(), fastgltf::extensionStrings.end(),
                                        [&](const auto& e) { return e.first == name; });
                };
                if (std::any_of(required->begin(), required->end(), unknownToFastgltf)) {
                    tooDeep = nestedDeeperThan(doc, 1024);
                    if (!*tooDeep) {
                        fixed = doc;
                        any = true;
                        nlohmann::json names = nlohmann::json::array();
                        std::remove_copy_if(required->begin(), required->end(), std::back_inserter(names), unknownToFastgltf);
                        if (names.empty()) {
                            fixed.erase("extensionsRequired");
                        } else {
                            fixed["extensionsRequired"] = std::move(names);
                        }
                    }
                }
            }
            if (const nlohmann::json* jn = arrayAt(doc, "nodes")) {
                for (size_t i = 0; i < jn->size(); ++i) {
                    for (const auto& [extension, key] : {std::pair{"KHR_node_visibility", "visible"},
                                                         std::pair{"KHR_node_hoverability", "hoverable"},
                                                         std::pair{"KHR_node_selectability", "selectable"}}) {
                        const nlohmann::json* v = nodeExtensionValue((*jn)[i], extension, key);
                        if (!v || v->is_boolean()) {
                            continue;
                        }
                        d->push_back({Diagnostic::Warning,
                                      std::format("node {}: {} {} is not a boolean: the node stays {} (default true)", i,
                                                  extension, key, key)});
                        if (!tooDeep) {
                            tooDeep = nestedDeeperThan(doc, 1024);
                        }
                        if (*tooDeep) {
                            continue;
                        }
                        if (!any) {
                            fixed = doc;
                            any = true;
                        }
                        fixed["nodes"][i]["extensions"][extension][key] = true;
                    }
                }
            }
            if (any) {
                std::string text = fixed.dump();
                if (glb) {
                    // The same GLB with the new JSON chunk (space-padded to 4 bytes) and the original chunks after it.
                    while (text.size() % 4) {
                        text.push_back(' ');
                    }
                    const size_t jsonAt = static_cast<size_t>(reinterpret_cast<const std::byte*>(jsonText.data()) -
                                                              bytes.data());
                    uint32_t oldLen = 0;
                    std::memcpy(&oldLen, bytes.data() + jsonAt - 8, 4);
                    const size_t restAt = jsonAt + oldLen;
                    const auto put32 = [&](uint32_t v) {
                        const auto* p = reinterpret_cast<const std::byte*>(&v);
                        patched.insert(patched.end(), p, p + 4);
                    };
                    patched.insert(patched.end(), bytes.begin(), bytes.begin() + 8); // magic, version
                    put32(static_cast<uint32_t>(12 + 8 + text.size() + (bytes.size() - restAt)));
                    put32(static_cast<uint32_t>(text.size()));
                    put32(0x4E4F534Au); // "JSON"
                    const auto* t = reinterpret_cast<const std::byte*>(text.data());
                    patched.insert(patched.end(), t, t + text.size());
                    patched.insert(patched.end(), bytes.begin() + static_cast<std::ptrdiff_t>(restAt), bytes.end());
                } else {
                    const auto* t = reinterpret_cast<const std::byte*>(text.data());
                    patched.assign(t, t + text.size());
                }
            }
        }
        const std::span<const std::byte> parseBytes = patched.empty() ? bytes : std::span<const std::byte>(patched);
        // fastgltf: every extension it knows (the policy above already rejected unsupported required ones).
        constexpr auto kAll = static_cast<fastgltf::Extensions>((uint64_t{1} << 37) - 2); // bits 1..36 = every enumerator
        fastgltf::Parser parser(kAll);
        auto data = fastgltf::GltfDataBuffer::FromBytes(parseBytes.data(), parseBytes.size());
        if (data.error() != fastgltf::Error::None) {
            return std::unexpected(fail(std::format("'{}': fastgltf: {}", u8(path), fastgltf::getErrorMessage(data.error()))));
        }
        const std::filesystem::path baseDir = path.parent_path();
        auto asset = parser.loadGltf(data.get(), baseDir, fastgltf::Options::None, fastgltf::Category::All);
        if (asset.error() != fastgltf::Error::None) {
            return std::unexpected(fail(std::format("'{}': glTF parse error ({}): {}", u8(path),
                                                    fastgltf::getErrorName(asset.error()),
                                                    fastgltf::getErrorMessage(asset.error()))));
        }
        Context c{asset.get(), doc, opts, d, baseDir, {}, {}};

        // Buffers: bytes of each glTF buffer, exactly byteLength long.
        const nlohmann::json* jb = arrayAt(doc, "buffers");
        c.owned.reserve(asset->buffers.size());
        for (size_t i = 0; i < asset->buffers.size(); ++i) {
            const fastgltf::Buffer& b = asset->buffers[i];
            const std::string what = std::format("buffer {}", i);
            std::span<const std::byte> s;
            if (const auto* arr = std::get_if<fastgltf::sources::Array>(&b.data)) {
                s = std::span<const std::byte>(arr->bytes.data(), arr->bytes.size());
            } else if (const auto* vec = std::get_if<fastgltf::sources::Vector>(&b.data)) {
                s = vec->bytes;
            } else if (const auto* view = std::get_if<fastgltf::sources::ByteView>(&b.data)) {
                s = view->bytes;
            } else if (std::holds_alternative<fastgltf::sources::URI>(b.data)) {
                std::string uri;
                if (jb && i < jb->size() && (*jb)[i].contains("uri") && (*jb)[i]["uri"].is_string()) {
                    uri = (*jb)[i]["uri"].get<std::string>();
                }
                auto p = resolveUri(baseDir, uri, what);
                if (!p) {
                    return std::unexpected(p.error());
                }
                auto f = readFileCapped(*p, opts.maxFileBytes, what);
                if (!f) {
                    return std::unexpected(f.error());
                }
                c.owned.push_back(std::move(*f));
                s = c.owned.back();
            } else if (std::holds_alternative<fastgltf::sources::Fallback>(b.data)) {
                // EXT / KHR_meshopt_compression fallback buffer: no data (Meshopt.cpp). Its byteLength still bounds
                // the compressed views placed in it, so it is capped like a buffer with data.
                if (b.byteLength > opts.maxFileBytes) {
                    return std::unexpected(fail(std::format("{}: fallback buffer byteLength {} exceeds "
                                                            "r.Asset.MaxFileBytes ({} bytes)",
                                                            what, b.byteLength, opts.maxFileBytes)));
                }
                c.buffers.emplace_back();
                continue;
            } else {
                return std::unexpected(fail(what + ": no data (a GLB without a BIN chunk, or no uri)"));
            }
            if (s.size() < b.byteLength) {
                return std::unexpected(fail(std::format("{}: {} bytes of data, byteLength says {} (truncated)", what,
                                                        s.size(), b.byteLength)));
            }
            c.buffers.push_back(s.first(b.byteLength));
        }
        // EXT / KHR_meshopt_compression views (plan F3 Task 3): decoded once, before any accessor is read.
        if (auto r = decodeMeshoptViews(c); !r) {
            return std::unexpected(r.error());
        }
        if (auto r = checkCancel(opts); !r) {
            return std::unexpected(r.error());
        }
        return convert(c);
    } catch (const std::bad_alloc&) {
        return std::unexpected(detail::fail(std::format("'{}': out of memory while loading", detail::u8(path))));
    } catch (const std::exception& e) {
        return std::unexpected(detail::fail(std::format("'{}': {}", detail::u8(path), e.what())));
    }
}

LoadOptions loadOptionsFromCVars() {
    CVarRegistry& reg = CVarRegistry::get();
    const LoadOptions def;
    CVar* tex = reg.find("r.Asset.MaxTextureSize");
    if (!tex) {
        tex = reg.registerInt("r.Asset.MaxTextureSize", static_cast<int32_t>(def.maxTextureSize),
                              "Largest glTF image edge kept; larger images are downscaled with a warning", CVarFlags::None,
                              1, 65536);
    }
    CVar* verts = reg.find("r.Asset.MaxVertices");
    if (!verts) {
        verts = reg.registerInt("r.Asset.MaxVertices", static_cast<int32_t>(def.maxVertices),
                                "Largest glTF primitive vertex count; larger primitives are skipped with a warning",
                                CVarFlags::None, 1, INT32_MAX);
    }
    // Plan F4 Task 2 caps (a larger count is a warning, never a crash; GltfLoader.h LoadOptions).
    const auto capInt = [&](const char* name, int32_t def, const char* help) {
        CVar* v = reg.find(name);
        return v ? v : reg.registerInt(name, def, help, CVarFlags::None, 1, INT32_MAX);
    };
    CVar* keys = capInt("r.Asset.MaxAnimationKeys", static_cast<int32_t>(def.maxAnimationKeys),
                        "Most keys per animation sampler; a larger sampler and its channels are dropped with a warning");
    CVar* joints = capInt("r.Asset.MaxJoints", static_cast<int32_t>(def.maxJoints),
                          "Most joints per skin; a larger skin is ignored (its nodes draw unskinned) with a warning");
    CVar* targets = capInt("r.Asset.MaxMorphTargets", static_cast<int32_t>(def.maxMorphTargets),
                           "Most morph targets per primitive; the first ones are used, with a warning");
    CVar* instances = capInt("r.Asset.MaxInstances", static_cast<int32_t>(def.maxInstances),
                             "Most EXT_mesh_gpu_instancing instances per node; the first ones are used, with a warning "
                             "(plan F6 Task 2)");
    CVar* splats = reg.find("r.Asset.MaxSplats"); // plan F6b Task 1
    if (!splats) {
        splats = reg.registerInt("r.Asset.MaxSplats", static_cast<int32_t>(def.maxSplats),
                                 "Most splats per KHR_gaussian_splatting primitive; the first ones are used, with a warning",
                                 CVarFlags::None, 1, static_cast<int32_t>(def.maxSplats));
    }
    CVar* mib = reg.find("r.Asset.MaxFileBytes");
    if (!mib) {
        mib = reg.registerInt("r.Asset.MaxFileBytes", static_cast<int32_t>(def.maxFileBytes >> 20),
                              "Largest glTF / bin / image file in MiB; a larger file is refused (exit 2)",
                              CVarFlags::None, 1, 1 << 20);
    }
    LoadOptions o;
    o.maxTextureSize = static_cast<uint32_t>(tex->getInt());
    o.maxVertices = static_cast<uint64_t>(verts->getInt());
    o.maxFileBytes = static_cast<uint64_t>(mib->getInt()) << 20;
    o.maxAnimationKeys = static_cast<uint64_t>(keys->getInt());
    o.maxJoints = static_cast<uint32_t>(joints->getInt());
    o.maxMorphTargets = static_cast<uint32_t>(targets->getInt());
    o.maxInstances = static_cast<uint32_t>(instances->getInt());
    o.maxSplats = static_cast<uint32_t>(splats->getInt());
    return o;
}

} // namespace eng::asset
