// glTF loader on Khronos glTF-Sample-Assets + the F3 fixtures (plan F3 Task 2).
//
// Suites:
//   asset.loader   Sample-Assets: Box / BoxTextured (.gltf with external .bin, .glb, data-URI embedded), the
//                  hand values of SimpleSparseAccessor, the 7 modes of MeshPrimitiveModes (fan / loop converted),
//                  MultiUVTest, VertexColorTest, MikkTSpace tangents vs the file's on NormalTangentMirrorTest,
//                  generated tangents on NormalTangentTest, Cameras / SimpleSkin / SimpleMorph parsed counts;
//                  the caps (MaxVertices, MaxTextureSize) give warnings, never errors; F16: hoverable / selectable
//                  and the KHR_interactivity text (plan F16 Task 1).
//   asset.missing  Review Focus 4 (tests/assets/f03/missing): no normals -> flat normals, no tangents with a normal
//                  map -> MikkTSpace, no UVs with a texture -> warning + UV (0, 0), no material -> default (-1);
//                  spec §7.2: unknown extension in extensionsUsed -> warning, later-phase one -> info + raw JSON kept.
//   asset.paths    Review Focus 2 (tests/assets/f03/paths): external .bin / .png in the same and in a sibling
//                  directory, non-ASCII names with spaces, percent-encoded and raw UTF-8 URIs.
// Expected values come from the files themselves (accessor counts, the SimpleSparseAccessor .bin decoded by hand,
// see the plan F3 Task 2 worklist row), never from a loader run.
#include "AssetTestEnv.h"

#include "asset/Extensions.h"
#include "asset/Geometry.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace eng::asset::detail {
uint64_t depthMeasurements(); // engine/asset/Internal.h, which needs the headers of fastgltf
}

using namespace eng::asset;
using namespace eng::asset::test;

namespace {

float len3(const Vec3& v) {
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

float dot3(const Vec3& a, const Vec3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vec3 xyz(const Vec4& v) {
    return {v[0], v[1], v[2]};
}

// Process id in the names of generated files: the win-msvc and ASan runs may overlap.
std::string processSuffix() {
#if defined(_WIN32)
    return "_" + std::to_string(GetCurrentProcessId());
#else
    return "_" + std::to_string(getpid());
#endif
}

} // namespace

TEST_SUITE("asset.loader") {

TEST_CASE("Box: .gltf (external .bin), .glb and data-URI embedded give the same model") {
    std::vector<ModelData> models;
    for (const char* variant : {"glTF", "glTF-Binary", "glTF-Embedded"}) {
        CAPTURE(variant);
        const Loaded l = load(sampleFile("Box", variant));
        const ModelData& m = ok(l);
        REQUIRE(m.meshes.size() == 1);
        REQUIRE(m.meshes[0].primitives.size() == 1);
        const Primitive& p = m.meshes[0].primitives[0];
        CHECK(p.topology == Topology::TriangleList);
        CHECK(p.vertexCount == 24);
        CHECK(p.indices.size() == 36);
        CHECK(p.normal.size() == 24);
        CHECK_FALSE(p.generatedNormals);
        CHECK(p.bounds.valid);
        CHECK(p.bounds.min == Vec3{-0.5f, -0.5f, -0.5f});
        CHECK(p.bounds.max == Vec3{0.5f, 0.5f, 0.5f});
        REQUIRE(m.materials.size() == 1);
        CHECK(p.material == 0);
        CHECK(m.scenes.size() == 1);
        CHECK(m.defaultScene == 0);
        models.push_back(m);
    }
    for (size_t i = 1; i < models.size(); ++i) {
        const Primitive& a = models[0].meshes[0].primitives[0];
        const Primitive& b = models[i].meshes[0].primitives[0];
        CHECK(a.position == b.position);
        CHECK(a.normal == b.normal);
        CHECK(a.indices == b.indices);
    }
}

TEST_CASE("BoxTextured: PNG decoded (external, GLB bufferView, data URI), baseColor image is sRGB") {
    for (const char* variant : {"glTF", "glTF-Binary", "glTF-Embedded"}) {
        CAPTURE(variant);
        const Loaded l = load(sampleFile("BoxTextured", variant));
        const ModelData& m = ok(l);
        REQUIRE(m.images.size() == 1);
        const Image& img = m.images[0];
        CHECK(img.decoded);
        CHECK(img.width == 256);
        CHECK(img.height == 256);
        CHECK(img.rgba8.size() == size_t{256} * 256 * 4);
        CHECK(img.colorSpace == ColorSpace::Srgb);
        CHECK(img.usedAsSrgb);
        CHECK_FALSE(img.usedAsLinear);
        REQUIRE(m.materials.size() == 1);
        CHECK(m.materials[0].baseColor.image == 0);
        CHECK(m.materials[0].baseColor.texCoord == 0);
        const Primitive& p = m.meshes[0].primitives[0];
        CHECK(p.texCoord[0].size() == p.vertexCount);
        CHECK(l.diags.empty());
    }
}

TEST_CASE("SimpleSparseAccessor: sparse positions equal the file's base + substituted values") {
    // The file has no NORMAL, so the loader de-indexes for flat normals: generated vertex k is the file's vertex
    // indices[k]. The 36 uint16 indices are bytes [0, 72) of SimpleSparseAccessor.bin, read here by hand.
    std::vector<uint16_t> fileIndices(36);
    {
        std::ifstream bin(sampleModels() / "SimpleSparseAccessor" / "glTF" / "SimpleSparseAccessor.bin", std::ios::binary);
        bin.read(reinterpret_cast<char*>(fileIndices.data()), 72);
        REQUIRE(bin.gcount() == 72);
    }
    // Base grid: vertex i = (i % 7, i / 7, 0) for i < 14; sparse indices 8, 10, 12 -> (1, 2, 0), (3, 3, 0), (5, 4, 0).
    const auto want = [](uint32_t i) {
        if (i == 8) {
            return Vec3{1.0f, 2.0f, 0.0f};
        }
        if (i == 10) {
            return Vec3{3.0f, 3.0f, 0.0f};
        }
        if (i == 12) {
            return Vec3{5.0f, 4.0f, 0.0f};
        }
        return Vec3{static_cast<float>(i % 7), static_cast<float>(i / 7), 0.0f};
    };
    for (const char* variant : {"glTF", "glTF-Embedded"}) {
        CAPTURE(variant);
        const Loaded l = load(sampleFile("SimpleSparseAccessor", variant));
        const ModelData& m = ok(l);
        const Primitive& p = m.meshes.at(0).primitives.at(0);
        CHECK(p.generatedNormals);
        REQUIRE(p.vertexCount == 36);
        for (uint32_t k = 0; k < 36; ++k) {
            CAPTURE(k);
            REQUIRE(fileIndices[k] < 14);
            CHECK(p.position[k] == want(fileIndices[k]));
        }
        CHECK(p.bounds.max == Vec3{6.0f, 4.0f, 0.0f});
    }
}

TEST_CASE("MeshPrimitiveModes: all 7 modes; LINE_LOOP and TRIANGLE_FAN become index lists") {
    const Loaded l = load(sampleFile("MeshPrimitiveModes", "glTF"));
    const ModelData& m = ok(l);
    REQUIRE(m.meshes.size() == 7);
    // Mesh i has one primitive of mode i; index counts in the file: 7 12 7 7 18 6 8 (7 vertices each).
    // Loop of 7 indices -> 7 segments = 14 indices; fan of 8 indices -> 6 triangles = 18. The file has no NORMAL:
    // the triangle modes get flat normals, which de-indexes them (strip -> list first: 6 strip indices = 4 triangles
    // = 12), so their vertex count is their index count.
    const Topology topo[7] = {Topology::PointList,    Topology::LineList,     Topology::LineList, Topology::LineStrip,
                              Topology::TriangleList, Topology::TriangleList, Topology::TriangleList};
    const size_t count[7] = {7, 12, 14, 7, 18, 12, 18};
    for (size_t i = 0; i < 7; ++i) {
        CAPTURE(i);
        REQUIRE(m.meshes[i].primitives.size() == 1);
        const Primitive& p = m.meshes[i].primitives[0];
        CHECK(p.topology == topo[i]);
        CHECK(p.indices.size() == count[i]);
        CHECK(p.vertexCount == (i >= 4 ? count[i] : 7));
        CHECK(p.generatedNormals == (i >= 4));
        for (const uint32_t idx : p.indices) {
            CHECK(idx < p.vertexCount);
        }
    }
}

TEST_CASE("MultiUVTest: TEXCOORD_0 and TEXCOORD_1, a texture on set 1") {
    const Loaded l = load(sampleFile("MultiUVTest", "glTF"));
    const ModelData& m = ok(l);
    const Primitive& p = m.meshes.at(0).primitives.at(0);
    CHECK(p.texCoord[0].size() == p.vertexCount);
    CHECK(p.texCoord[1].size() == p.vertexCount);
    CHECK(p.texCoord[2].empty());
    bool set1 = false;
    for (const Material& mat : m.materials) {
        for (const TextureRef* t : {&mat.baseColor, &mat.metallicRoughness, &mat.normal, &mat.occlusion, &mat.emissive}) {
            set1 = set1 || (t->valid() && t->texCoord == 1);
        }
    }
    CHECK(set1);
}

TEST_CASE("VertexColorTest: COLOR_0 on the second primitive only, VEC4 float colours") {
    const Loaded l = load(sampleFile("VertexColorTest", "glTF"));
    const ModelData& m = ok(l);
    size_t withColor = 0, total = 0;
    for (const Mesh& mesh : m.meshes) {
        for (const Primitive& p : mesh.primitives) {
            ++total;
            if (!p.color0.empty()) {
                ++withColor;
                CHECK(p.color0.size() == p.vertexCount);
                for (const Vec4& c : p.color0) {
                    for (const float v : c) {
                        CHECK(v >= 0.0f);
                        CHECK(v <= 1.0f);
                    }
                }
            }
        }
    }
    CHECK(total == 2);
    CHECK(withColor == 1);
}

TEST_CASE("MikkTSpace on NormalTangentMirrorTest with its tangents stripped equals the file's within 1e-3 on >= 99%") {
    // Plan deviation (recorded): NormalTangentTest has no TANGENT attribute at the pinned commit, so the strip /
    // compare runs on NormalTangentMirrorTest (POSITION NORMAL TANGENT TEXCOORD_0, mirrored UVs).
    const Loaded l = load(sampleFile("NormalTangentMirrorTest", "glTF"));
    const ModelData& m = ok(l);
    const Primitive& file = m.meshes.at(0).primitives.at(0);
    REQUIRE(file.tangent.size() == file.vertexCount);
    REQUIRE_FALSE(file.generatedTangents);
    Primitive stripped = file;
    stripped.tangent.clear();
    std::string why;
    REQUIRE_MESSAGE(generateTangents(stripped, 0, &why), why);
    CHECK(stripped.generatedTangents);
    // generateTangents de-indexes: generated vertex k is the file's vertex file.indices[k].
    REQUIRE(stripped.vertexCount == file.indices.size());
    size_t close = 0;
    for (size_t k = 0; k < file.indices.size(); ++k) {
        const Vec4& want = file.tangent[file.indices[k]];
        const Vec4& got = stripped.tangent[k];
        bool same = got[3] == want[3];
        for (int c = 0; c < 3; ++c) {
            same = same && std::abs(got[c] - want[c]) <= 1e-3f;
        }
        if (!same && close + 8 > k) { // the first mismatches, for the log
            MESSAGE("vertex " << k << ": file (" << want[0] << ", " << want[1] << ", " << want[2] << ", " << want[3]
                              << ") MikkTSpace (" << got[0] << ", " << got[1] << ", " << got[2] << ", " << got[3] << ")");
        }
        close += same ? 1u : 0u;
    }
    const double ratio = static_cast<double>(close) / static_cast<double>(file.indices.size());
    MESSAGE("MikkTSpace vs file tangents: " << close << " / " << file.indices.size() << " within 1e-3");
    CHECK(ratio >= 0.99);
}

TEST_CASE("NormalTangentTest (normal map, no TANGENT): MikkTSpace tangents generated, unit and orthogonal to N") {
    const Loaded l = load(sampleFile("NormalTangentTest", "glTF"));
    const ModelData& m = ok(l);
    const Primitive& p = m.meshes.at(0).primitives.at(0);
    CHECK(p.generatedTangents);
    REQUIRE(p.tangent.size() == p.vertexCount);
    REQUIRE(p.normal.size() == p.vertexCount);
    size_t good = 0;
    for (uint32_t i = 0; i < p.vertexCount; ++i) {
        const Vec3 t = xyz(p.tangent[i]);
        good += std::abs(len3(t) - 1.0f) < 1e-3f && std::abs(dot3(t, p.normal[i])) < 1e-3f &&
                        std::abs(std::abs(p.tangent[i][3]) - 1.0f) == 0.0f
                    ? 1u
                    : 0u;
    }
    CHECK(good == p.vertexCount);
    CHECK(l.has(Diagnostic::Info, "MikkTSpace"));
}

TEST_CASE("Cameras, SimpleSkin, SimpleMorph: parsed counts and values") {
    {
        const Loaded l1 = load(sampleFile("Cameras", "glTF"));
        const ModelData& m = ok(l1);
        REQUIRE(m.cameras.size() == 2);
        CHECK(m.cameras[0].type == Camera::Type::Perspective);
        CHECK(m.cameras[0].yfov == doctest::Approx(0.7f));
        CHECK(m.cameras[0].aspectRatio == doctest::Approx(1.0f));
        CHECK(m.cameras[0].znear == doctest::Approx(0.01f));
        CHECK(m.cameras[0].zfar == doctest::Approx(100.0f));
        CHECK(m.cameras[1].type == Camera::Type::Orthographic);
        CHECK(m.cameras[1].xmag == doctest::Approx(1.0f));
        CHECK(m.cameras[1].ymag == doctest::Approx(1.0f));
        CHECK(m.nodes.size() == 3);
    }
    {
        const Loaded l2 = load(sampleFile("SimpleSkin", "glTF"));
        const ModelData& m = ok(l2);
        REQUIRE(m.skins.size() == 1);
        CHECK(m.skins[0].joints.size() == 2);
        CHECK(m.skins[0].inverseBindMatrices.size() == 2);
        CHECK(m.animations.size() == 1);
        const Primitive& p = m.meshes.at(0).primitives.at(0);
        CHECK(p.joints[0].size() == p.vertexCount);
        CHECK(p.weights[0].size() == p.vertexCount);
        CHECK(m.nodes.size() == 3);
        int skinned = 0;
        for (const Node& n : m.nodes) {
            skinned += n.skin == 0 ? 1 : 0;
        }
        CHECK(skinned == 1);
        CHECK(m.nodes[2].parent == 1); // node 1 (joint) -> child 2 (joint)
    }
    {
        const Loaded l3 = load(sampleFile("SimpleMorph", "glTF"));
        const ModelData& m = ok(l3);
        REQUIRE(m.meshes.size() == 1);
        CHECK(m.meshes[0].weights == std::vector<float>{0.5f, 0.5f});
        const Primitive& p = m.meshes[0].primitives.at(0);
        REQUIRE(p.targets.size() == 2);
        CHECK(p.targets[0].position.size() == 3);
        CHECK(p.targets[1].position.size() == 3);
        CHECK(p.targets[0].normal.empty());
        REQUIRE(m.animations.size() == 1);
        REQUIRE(m.animations[0].channels.size() == 1);
        CHECK(m.animations[0].channels[0].path == AnimationChannel::Path::Weights);
    }
}

TEST_CASE("caps: MaxVertices drops a primitive, MaxTextureSize downscales, both with a warning") {
    LoadOptions o;
    o.maxVertices = 23; // Box has 24
    const Loaded box = load(sampleFile("Box", "glTF"), o);
    const ModelData& m = ok(box);
    CHECK(m.meshes.at(0).primitives.empty());
    CHECK(box.has(Diagnostic::Warning, "r.Asset.MaxVertices"));

    LoadOptions t;
    t.maxTextureSize = 64; // BoxTextured's image is 256 x 256
    const Loaded tex = load(sampleFile("BoxTextured", "glTF-Binary"), t);
    const ModelData& mt = ok(tex);
    CHECK(mt.images.at(0).width == 64);
    CHECK(mt.images.at(0).height == 64);
    CHECK(mt.images.at(0).rgba8.size() == size_t{64} * 64 * 4);
    CHECK(tex.has(Diagnostic::Warning, "r.Asset.MaxTextureSize"));

    LoadOptions f;
    f.maxFileBytes = 100; // Box.gltf is larger
    const Loaded big = load(sampleFile("Box", "glTF"), f);
    REQUIRE_FALSE(big.model.has_value());
    CHECK(big.model.error().exitCode == 2);
    CHECK(big.model.error().message.find("r.Asset.MaxFileBytes") != std::string::npos);
}

// Plan F16 Task 1: KHR_node_hoverability / KHR_node_selectability / KHR_interactivity on generated files.
TEST_CASE("F16: hoverable / selectable and the KHR_interactivity text") {
    const auto loadText = [](const char* name, const std::string& json) {
        const std::filesystem::path tmp =
            std::filesystem::temp_directory_path() / u8path("eng_f16t1_" + std::string(name) + processSuffix() + ".gltf");
        std::ofstream(tmp, std::ios::binary) << json;
        Loaded l = load(tmp);
        std::filesystem::remove(tmp);
        return l;
    };
    const std::string head = R"({"asset":{"version":"2.0"},"extensionsUsed":["KHR_interactivity","KHR_node_hoverability",)"
                             R"("KHR_node_selectability"],)";
    SUBCASE("a non-boolean value warns and stays true; booleans are used") {
        const Loaded l = loadText("bools", head + R"("nodes":[
            {"extensions":{"KHR_node_hoverability":{"hoverable":"no"},"KHR_node_selectability":{"selectable":0}}},
            {"extensions":{"KHR_node_hoverability":{"hoverable":false},"KHR_node_selectability":{"selectable":false}}},
            {"extensions":{"KHR_node_hoverability":{},"KHR_node_selectability":{"selectable":true}}},
            {}]})");
        const ModelData& m = ok(l);
        REQUIRE(m.nodes.size() == 4);
        CHECK(m.nodes[0].hoverable);
        CHECK(m.nodes[0].selectable);
        CHECK_FALSE(m.nodes[1].hoverable);
        CHECK_FALSE(m.nodes[1].selectable);
        CHECK((m.nodes[2].hoverable && m.nodes[2].selectable));
        CHECK((m.nodes[3].hoverable && m.nodes[3].selectable));
        CHECK_MESSAGE(l.has(Diagnostic::Warning, "node 0: KHR_node_hoverability hoverable is not a boolean"), l.all());
        CHECK_MESSAGE(l.has(Diagnostic::Warning, "node 0: KHR_node_selectability selectable is not a boolean"), l.all());
        CHECK_FALSE(l.has(Diagnostic::Warning, "node 1:"));
        CHECK_FALSE(l.has(Diagnostic::Warning, "node 2:"));
        CHECK(m.interactivityJson.empty()); // listed in extensionsUsed, but no root object
    }
    SUBCASE("a non-boolean value in a file nested deeper than fastgltf reads is refused without recursion") {
        // Many such values: the depth is measured once, not once per value.
        const std::string node = R"({"extensions":{"KHR_node_hoverability":{"hoverable":0}}})";
        std::string nodes = node;
        for (int i = 1; i < 20000; ++i) {
            nodes += "," + node;
        }
        const uint64_t before = detail::depthMeasurements();
        const Loaded l = loadText("deepbool", head + R"("nodes":[)" + nodes + R"(],"extras":)" + std::string(200000, '[') +
                                                  std::string(200000, ']') + "}");
        CHECK_FALSE(l.model.has_value());
        CHECK(detail::depthMeasurements() - before == 2); // load() reads the file twice
    }
    SUBCASE("the extension object is kept as text") {
        const Loaded l = loadText("text", head + R"("extensions":{"KHR_interactivity":{"graphs":[{}],"graph":0}}})");
        CHECK(ok(l).interactivityJson == R"({"graph":0,"graphs":[{}]})");
    }
    const auto nested = [&](int levels) { // the extension object is level 1, `levels - 1` arrays inside it
        const std::string open(static_cast<size_t>(levels - 1), '[');
        const std::string close(static_cast<size_t>(levels - 1), ']');
        return head + R"("extensions":{"KHR_interactivity":{"graphs":)" + open + close + "}}}";
    };
    SUBCASE("128 levels are kept, 129 and 200 leave the text empty with a warning") {
        const Loaded keep = loadText("deep128", nested(128));
        CHECK_FALSE(ok(keep).interactivityJson.empty());
        for (const int levels : {129, 200}) {
            CAPTURE(levels);
            const Loaded l = loadText("deep", nested(levels));
            CHECK(ok(l).interactivityJson.empty());
            CHECK(ok(l).interactivityProblem == "nested deeper than 128 levels");
            CHECK_MESSAGE(l.has(Diagnostic::Warning, "KHR_interactivity is nested deeper than 128 levels"), l.all());
        }
    }
}

// Plan F16 Task 6: fastgltf 1.0.1 does not know these names and refuses a file that requires one.
TEST_CASE("F16: a file loads that requires an extension fastgltf does not know") {
    const auto loadBytes = [](const std::string& name, const std::string& bytes) {
        const std::filesystem::path tmp = std::filesystem::temp_directory_path() / u8path("eng_f16t6_" + processSuffix() + name);
        std::ofstream(tmp, std::ios::binary) << bytes;
        Loaded l = load(tmp);
        std::filesystem::remove(tmp);
        return l;
    };
    const auto glb = [](std::string json, std::string bin) {
        json.resize((json.size() + 3) / 4 * 4, ' ');
        bin.resize((bin.size() + 3) / 4 * 4, '\0');
        const auto u32 = [](size_t v) {
            std::string s;
            for (int k = 0; k < 4; ++k) {
                s.push_back(static_cast<char>(v >> (8 * k) & 0xFF));
            }
            return s;
        };
        return "glTF" + u32(2) + u32(12 + 8 + json.size() + 8 + bin.size()) + u32(json.size()) + "JSON" + json +
               u32(bin.size()) + std::string("BIN\0", 4) + bin;
    };
    const auto text = [](const std::string& names, const std::string& rest) {
        return R"({"asset":{"version":"2.0"},"extensionsUsed":[)" + names + R"(],"extensionsRequired":[)" + names + "]" + rest + "}";
    };
    for (const std::string name : {"KHR_interactivity", "KHR_node_hoverability", "KHR_node_selectability", "KHR_materials_retroreflection"}) {
        CAPTURE(name);
        const Loaded l = loadBytes(name + ".gltf", text('"' + name + '"', R"(,"nodes":[{"name":"n"}])"));
        const ModelData& m = ok(l);
        CHECK(m.extensionsRequired == std::vector<std::string>{name});
        CHECK(m.nodes.size() == 1);
    }
    SUBCASE("as glb, with an extension that fastgltf knows, keeps the binary chunk") {
        const std::string names = R"("KHR_node_visibility","KHR_interactivity","KHR_node_hoverability")";
        const std::string rest = R"(,"buffers":[{"byteLength":36}],"bufferViews":[{"buffer":0,"byteLength":36}],"accessors":[)"
                                 R"({"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]}],)"
                                 R"("meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],"nodes":[{"mesh":0}])";
        const float positions[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
        const Loaded l = loadBytes(".glb", glb(text(names, rest), std::string(reinterpret_cast<const char*>(positions), 36)));
        const ModelData& m = ok(l);
        CHECK(m.extensionsRequired == std::vector<std::string>{"KHR_node_visibility", "KHR_interactivity", "KHR_node_hoverability"});
        REQUIRE((m.meshes.size() == 1 && m.meshes[0].primitives.size() == 1));
        CHECK(m.meshes[0].primitives[0].vertexCount == 3);
    }
    SUBCASE("an unknown or a later extension beside it is still refused, a name that is not a string too") {
        CHECK_FALSE(loadBytes("a.gltf", text(R"("KHR_interactivity","EXT_does_not_exist")", "")).model.has_value());
        CHECK_FALSE(loadBytes("b.gltf", text(R"("KHR_interactivity","ENG_test_later_phase")", "")).model.has_value());
        CHECK_FALSE(loadBytes("c.gltf", text(R"("KHR_interactivity",3)", "")).model.has_value());
    }
    SUBCASE("in a file nested deeper than fastgltf reads: refused without recursion") {
        const std::string deep = std::string(200000, '[') + std::string(200000, ']');
        CHECK_FALSE(loadBytes("deep.gltf", text(R"("KHR_interactivity")", R"(,"extras":)" + deep)).model.has_value());
    }
}

} // TEST_SUITE

TEST_SUITE("asset.missing") {

TEST_CASE("no NORMAL -> flat normals (+Z for the counter-clockwise triangle)") {
    const Loaded l4 = load(f03Dir() / "missing" / "no_normals.gltf");
    const ModelData& m = ok(l4);
    const Primitive& p = m.meshes.at(0).primitives.at(0);
    CHECK(p.generatedNormals);
    REQUIRE(p.normal.size() == p.vertexCount);
    for (const Vec3& n : p.normal) {
        CHECK(n == Vec3{0.0f, 0.0f, 1.0f});
    }
}

TEST_CASE("normal map without TANGENT -> MikkTSpace tangents") {
    const Loaded l = load(f03Dir() / "missing" / "no_tangents_normal_map.gltf");
    const ModelData& m = ok(l);
    const Primitive& p = m.meshes.at(0).primitives.at(0);
    CHECK(p.generatedTangents);
    REQUIRE(p.tangent.size() == p.vertexCount);
    // UV u grows along +X, v along +Y in position space: tangent +X, bitangent sign +1.
    for (const Vec4& t : p.tangent) {
        CHECK(t[0] == doctest::Approx(1.0f));
        CHECK(t[1] == doctest::Approx(0.0f));
        CHECK(t[2] == doctest::Approx(0.0f));
        CHECK(std::abs(t[3]) == 1.0f);
    }
    CHECK(m.images.at(0).colorSpace == ColorSpace::Linear); // a normal map
}

TEST_CASE("texture without its TEXCOORD -> warning, UV (0, 0)") {
    const Loaded l = load(f03Dir() / "missing" / "no_uv_with_texture.gltf");
    const ModelData& m = ok(l);
    const Primitive& p = m.meshes.at(0).primitives.at(0);
    CHECK(p.generatedTexCoord);
    REQUIRE(p.texCoord[0].size() == p.vertexCount);
    for (const Vec2& uv : p.texCoord[0]) {
        CHECK(uv == Vec2{0.0f, 0.0f});
    }
    CHECK_MESSAGE(l.has(Diagnostic::Warning, "TEXCOORD_0"), l.all());
}

TEST_CASE("non-finite POSITION / UV with a normal map and no TANGENT: loads, finite generated tangents") {
    const Loaded l = load(f03Dir() / "missing" / "nonfinite_tangent_input.gltf");
    const ModelData& m = ok(l);
    const Primitive& p = m.meshes.at(0).primitives.at(0);
    CHECK(p.generatedTangents);
    REQUIRE(p.tangent.size() == p.vertexCount);
    for (const Vec4& t : p.tangent) {
        for (const float v : t) {
            CHECK(std::isfinite(v));
        }
    }
}

TEST_CASE("no material -> the default material (-1), loads without diagnostics") {
    const Loaded l = load(f03Dir() / "missing" / "no_material.gltf");
    const ModelData& m = ok(l);
    CHECK(m.materials.empty());
    CHECK(m.meshes.at(0).primitives.at(0).material == -1);
    CHECK_MESSAGE(l.diags.empty(), l.all());
}

TEST_CASE("unknown extension in extensionsUsed -> warning, ignored") {
    const Loaded l = load(f03Dir() / "missing" / "unknown_used_extension.gltf");
    const ModelData& m = ok(l);
    CHECK(m.extensionsUsed == std::vector<std::string>{"EXT_does_not_exist"});
    CHECK_MESSAGE(l.has(Diagnostic::Warning, "EXT_does_not_exist"), l.all());
}

// Plan F6 Task 5: KHR_materials_clearcoat (the fixture's F3 later-phase extension) is Supported now: no info line, no
// warning; the raw JSON is still kept. The later-phase info path is checked with TransmissionTest (asset.f06).
TEST_CASE("an F3 later-phase extension in extensionsUsed (clearcoat, Supported since F6 Task 5): no info, raw JSON kept") {
    const Loaded l = load(f03Dir() / "missing" / "later_phase_used_extension.gltf");
    const ModelData& m = ok(l);
    CHECK_MESSAGE(!l.has(Diagnostic::Info, "KHR_materials_clearcoat"), l.all());
    CHECK_FALSE(l.has(Diagnostic::Warning, "KHR_materials_clearcoat"));
    REQUIRE(m.materials.size() == 1);
    CHECK(m.materials[0].extensionsJson.find("clearcoatFactor") != std::string::npos);
}

} // TEST_SUITE

TEST_SUITE("asset.paths") {

TEST_CASE("external .bin / .png: non-ASCII names with spaces, percent-encoded and raw UTF-8, same and sibling dir") {
    for (const char* rel : {"paths/çıktı klasörü/model with spaces.gltf", "paths/çıktı klasörü/raw utf8 uri.gltf",
                            "paths/sahne ı/sibling dir.gltf"}) {
        CAPTURE(rel);
        const Loaded l = load(f03Dir() / u8path(rel));
        const ModelData& m = ok(l);
        const Primitive& p = m.meshes.at(0).primitives.at(0);
        CHECK(p.vertexCount == 3);
        CHECK(p.position.at(1) == Vec3{1.0f, 0.0f, 0.0f});
        REQUIRE(m.images.size() == 1);
        CHECK(m.images[0].decoded);
        CHECK(m.images[0].width == 2);
        CHECK(m.images[0].rgba8.at(0) == 255); // first pixel red
        CHECK(m.images[0].rgba8.at(1) == 0);
        CHECK_MESSAGE(l.diags.empty(), l.all());
    }
}

} // TEST_SUITE

// --- plan F6 Task 2: material extension data, KHR_texture_transform, variants, visibility, instancing ----------------

TEST_SUITE("asset.f06") {

TEST_CASE("ClearCoatTest: clearcoat factors and its texture slots (factor / roughness / normal texture)") {
    const Loaded l = load(sampleFile("ClearCoatTest", "glTF"));
    const ModelData& m = ok(l);
    REQUIRE(m.materials.size() > 16);
    const Material& partial = m.materials[4]; // Partial_Coated: clearcoatTexture 5
    REQUIRE(partial.clearcoat.has_value());
    CHECK(partial.clearcoat->factor == 1.0f);
    CHECK(partial.clearcoat->roughnessFactor == doctest::Approx(0.03f));
    CHECK(partial.clearcoat->texture.valid());
    CHECK_FALSE(partial.clearcoat->roughnessTexture.valid());
    CHECK(partial.clearcoat->roughnessFactor == doctest::Approx(0.03f));
    const Material& rough = m.materials[7]; // RoughVariations_Coated: clearcoatRoughnessTexture 1
    REQUIRE(rough.clearcoat.has_value());
    CHECK(rough.clearcoat->roughnessTexture.valid());
    const Material& norm = m.materials[13]; // CoatNorm_Coated: clearcoatNormalTexture 3
    REQUIRE(norm.clearcoat.has_value());
    CHECK(norm.clearcoat->normalTexture.valid());
    CHECK(norm.clearcoat->normalTexture.scale == 1.0f);
    CHECK(norm.clearcoat->normalTexture.transform.scale == Vec2{1.0f, 1.0f}); // no transform: identity
    CHECK_FALSE(m.materials[0].clearcoat.has_value());
    // Extension textures set their image's colour space by usage (all linear here).
    CHECK(m.images.at(static_cast<size_t>(norm.clearcoat->normalTexture.image)).usedAsLinear);
    const std::vector<MaterialTextureSlot> slots = extensionTextureSlots(norm);
    REQUIRE(slots.size() == 3);
    CHECK(std::string(slots[2].name) == "KHR_materials_clearcoat.clearcoatNormalTexture");
    CHECK_FALSE(slots[2].srgb);
}

TEST_CASE("variants_normal_map: MikkTSpace tangents for the variants' normal maps, one per UV set, no warning") {
    // The default material has no normal map. Before the fix the loader looked at it only: no tangent was generated and
    // both variants were lit with the constant (1, 0, 0, 1) of a missing TANGENT.
    const Loaded l = load(f06Dir() / "variants_normal_map.gltf");
    const ModelData& m = ok(l);
    const Primitive& p = m.meshes.at(0).primitives.at(0);
    REQUIRE(p.variantMaterials == std::vector<int>{1, 2});
    CHECK(p.generatedTangents);
    CHECK_FALSE(l.has(Diagnostic::Warning, "TANGENT"));
    CHECK_MESSAGE(l.has(Diagnostic::Info, "material 1 (KHR_materials_variants) normal map without TANGENT"), l.all());
    CHECK_MESSAGE(l.has(Diagnostic::Info, "material 2 (KHR_materials_variants) normal map without TANGENT"), l.all());
    const auto all = [&](const std::vector<Vec4>& t, const Vec4& want) {
        REQUIRE(t.size() == p.vertexCount);
        for (const Vec4& v : t) {
            for (size_t k = 0; k < 4; ++k) {
                CHECK(v[k] == doctest::Approx(want[k]).epsilon(1e-5));
            }
        }
    };
    all(tangentsFor(p, &m.materials.at(1)), Vec4{0.0f, 1.0f, 0.0f, 1.0f});  // "up": TEXCOORD_0
    all(tangentsFor(p, &m.materials.at(2)), Vec4{-1.0f, 0.0f, 0.0f, 1.0f}); // "left": TEXCOORD_1
    CHECK(&tangentsFor(p, &m.materials.at(0)) == &p.tangent);
    CHECK(&tangentsFor(p, nullptr) == &p.tangent);
}

TEST_CASE("texcoord_2_3: TEXCOORD_2 / 3 and the TEXCOORD_2 morph deltas are kept, no warning") {
    const Loaded l = load(f06Dir() / "texcoord_2_3.gltf");
    const ModelData& m = ok(l);
    const Primitive& p = m.meshes.at(0).primitives.at(0);
    CHECK(m.materials.at(0).baseColor.texCoord == 2u);
    CHECK(m.materials.at(0).emissive.texCoord == 3u);
    REQUIRE(p.texCoord[3].size() == p.vertexCount);
    CHECK(p.texCoord[3][0] == Vec2{0.75f, 0.5f});
    REQUIRE(p.targets.size() == 1);
    REQUIRE(p.targets[0].texCoord[2].size() == p.vertexCount);
    CHECK(p.targets[0].texCoord[2][0] == Vec2{0.5f, 0.0f});
    CHECK(p.targets[0].texCoord[0].empty());
    CHECK_FALSE(l.has(Diagnostic::Warning, "TEXCOORD"));
}

TEST_CASE("TextureTransformTest: offset / rotation / scale / texCoord of the base colour texture") {
    const Loaded l = load(sampleFile("TextureTransformTest", "glTF"));
    const ModelData& m = ok(l);
    CHECK(m.materials.at(0).baseColor.transform.offset == Vec2{0.5f, 0.0f});
    CHECK(m.materials.at(1).baseColor.transform.offset == Vec2{0.0f, 0.5f});
    CHECK(m.materials.at(2).baseColor.transform.offset == Vec2{0.5f, 0.5f});
    CHECK(m.materials.at(3).baseColor.transform.rotation == doctest::Approx(0.39269908f));
    CHECK(m.materials.at(3).baseColor.transform.scale == Vec2{1.0f, 1.0f});
    CHECK(m.materials.at(3).baseColor.transform.texCoord == -1);
    CHECK_FALSE(l.has(Diagnostic::Info, "KHR_texture_transform")); // Supported from F6 Task 2: no "parsed and ignored"
    CHECK_FALSE(l.has(Diagnostic::Warning, "KHR_texture_transform"));
}

TEST_CASE("SheenChair / SpecularTest / IridescenceLamp / AnisotropyStrengthTest / TransmissionTest / "
          "AttenuationTest / DispersionTest / DiffuseTransmissionTest / UnlitTest / EmissiveStrengthTest: parsed") {
    {
        const Loaded l1 = load(sampleFile("SheenChair", "glTF"));
        const ModelData& m = ok(l1);
        const auto it = std::find_if(m.materials.begin(), m.materials.end(), [](const Material& x) { return x.sheen.has_value(); });
        REQUIRE(it != m.materials.end());
        CHECK(it->sheen->roughnessFactor >= 0.0f);
        if (it->sheen->colorTexture.valid()) {
            CHECK(m.images.at(static_cast<size_t>(it->sheen->colorTexture.image)).usedAsSrgb); // sheen colour: sRGB
        }
        CHECK(m.variants.size() == 2);
    }
    {
        const Loaded l2 = load(sampleFile("SpecularTest", "glTF"));
        const ModelData& m = ok(l2);
        CHECK(std::any_of(m.materials.begin(), m.materials.end(), [](const Material& x) { return x.specular.has_value(); }));
    }
    {
        const Loaded l3 = load(sampleFile("IridescenceLamp", "glTF"));
        const ModelData& m = ok(l3);
        const auto it = std::find_if(m.materials.begin(), m.materials.end(),
                                     [](const Material& x) { return x.iridescence.has_value(); });
        REQUIRE(it != m.materials.end());
        CHECK(it->iridescence->thicknessMax >= it->iridescence->thicknessMin);
        CHECK(std::any_of(m.materials.begin(), m.materials.end(), [](const Material& x) { return x.hasIor; }));
    }
    {
        const Loaded l4 = load(sampleFile("AnisotropyStrengthTest", "glTF"));
        const ModelData& m = ok(l4);
        CHECK(std::any_of(m.materials.begin(), m.materials.end(),
                          [](const Material& x) { return x.anisotropy && x.anisotropy->strength > 0.0f; }));
    }
    {
        const Loaded l5 = load(sampleFile("TransmissionTest", "glTF"));
        const ModelData& m = ok(l5);
        CHECK(std::any_of(m.materials.begin(), m.materials.end(),
                          [](const Material& x) { return x.transmission && x.transmission->factor > 0.0f; }));
    }
    {
        const Loaded l6 = load(sampleFile("AttenuationTest", "glTF"));
        const ModelData& m = ok(l6);
        CHECK(std::any_of(m.materials.begin(), m.materials.end(), [](const Material& x) {
            return x.volume && std::isfinite(x.volume->attenuationDistance) && x.volume->attenuationDistance > 0.0f;
        }));
    }
    {
        const Loaded l7 = load(sampleFile("DispersionTest", "glTF"));
        const ModelData& m = ok(l7);
        CHECK(std::any_of(m.materials.begin(), m.materials.end(), [](const Material& x) { return x.dispersion > 0.0f; }));
    }
    {
        const Loaded l8 = load(sampleFile("DiffuseTransmissionTest", "glTF"));
        const ModelData& m = ok(l8);
        CHECK(std::any_of(m.materials.begin(), m.materials.end(),
                          [](const Material& x) { return x.diffuseTransmission.has_value(); }));
        CHECK(std::any_of(m.materials.begin(), m.materials.end(), [](const Material& x) { return x.unlit; }));
    }
    {
        const Loaded l9 = load(sampleFile("EmissiveStrengthTest", "glTF"));
        const ModelData& m = ok(l9);
        CHECK(std::any_of(m.materials.begin(), m.materials.end(), [](const Material& x) { return x.emissiveStrength > 1.0f; }));
    }
}

TEST_CASE("MaterialsVariantsShoe: 3 variants, every primitive maps them") {
    const Loaded l10 = load(sampleFile("MaterialsVariantsShoe", "glTF"));
    const ModelData& m = ok(l10);
    CHECK(m.variants == std::vector<std::string>{"midnight", "beach", "street"});
    const Primitive& p = m.meshes.at(0).primitives.at(0);
    CHECK(p.variantMaterials == std::vector<int>{0, 1, 2});
}

TEST_CASE("CubeVisibility: node 1 visible = false, node 5 visible = true, the others default true") {
    const Loaded l11 = load(sampleFile("CubeVisibility", "glTF"));
    const ModelData& m = ok(l11);
    REQUIRE(m.nodes.size() > 5);
    CHECK_FALSE(m.nodes[1].visible);
    CHECK(m.nodes[5].visible);
    CHECK(m.nodes[0].visible);
}

TEST_CASE("SimpleInstancing: 125 instances with their TRS; r.Asset.MaxInstances keeps the first N with a warning") {
    const Loaded l = load(sampleFile("SimpleInstancing", "glTF"));
    const ModelData& m = ok(l);
    CHECK(m.nodes.at(0).instances.size() == 125);
    const Loaded five = load(f06Dir() / "instancing5.gltf");
    const ModelData& m5 = ok(five);
    REQUIRE(m5.nodes.at(0).instances.size() == 5);
    CHECK(m5.nodes[0].instances[3][12] == 6.0f); // TRANSLATION (6, 0, 0)
    CHECK(m5.nodes[0].instances[3][0] == 1.0f);  // identity rotation / scale
    LoadOptions o;
    o.maxInstances = 2;
    const Loaded capped = load(f06Dir() / "instancing5.gltf", o);
    CHECK(ok(capped).nodes.at(0).instances.size() == 2);
    CHECK_MESSAGE(capped.has(Diagnostic::Warning, "5 instances exceed r.Asset.MaxInstances (2)"), capped.all());
}

TEST_CASE("KHR_materials_retroreflection from the raw JSON: factor and texture with its transform") {
    const Loaded l = load(f06Dir() / "retroreflection.gltf");
    const ModelData& m = ok(l);
    REQUIRE(m.materials.at(0).retroreflection.has_value());
    const Retroreflection& r = *m.materials[0].retroreflection;
    CHECK(r.retroreflectionFactor == 0.75f);
    REQUIRE(r.retroreflectionTexture.valid());
    CHECK(r.retroreflectionTexture.transform.offset == Vec2{0.25f, 0.5f});
    CHECK(r.retroreflectionTexture.transform.rotation == 0.5f);
    CHECK(r.retroreflectionTexture.transform.scale == Vec2{2.0f, 3.0f});
    CHECK(r.retroreflectionTexture.sampler == 0);
    // Plan F6 Task 6: Supported (no "parsed and ignored" info line).
    CHECK_MESSAGE(!l.has(Diagnostic::Info, "KHR_materials_retroreflection"), l.all());
}

TEST_CASE("Extensions.cpp: KHR_texture_transform and EXT_lights_image_based Supported (no info line)") {
    const Loaded tt = load(sampleFile("TextureTransformTest", "glTF"));
    CHECK_FALSE(tt.has(Diagnostic::Info, "KHR_texture_transform"));
    const Loaded ibl = load(sampleFile("EnvironmentTest", "glTF-IBL"));
    CHECK_FALSE_MESSAGE(ibl.has(Diagnostic::Info, "EXT_lights_image_based"), ibl.all());
}

TEST_CASE("Extensions.cpp (plan F6 Task 3): unlit, emissive_strength, ior, KHR_node_visibility, EXT_mesh_gpu_instancing "
          "Supported (no info line); a required KHR_node_visibility loads") {
    const std::pair<const char*, const char*> cases[] = {
        {"UnlitTest", "KHR_materials_unlit"},
        {"EmissiveStrengthTest", "KHR_materials_emissive_strength"},
        {"IORTestGrid", "KHR_materials_ior"},
        {"NodeVisibilityTest", "KHR_node_visibility"},
        {"SimpleInstancing", "EXT_mesh_gpu_instancing"},
    };
    for (const auto& [model, ext] : cases) {
        CAPTURE(model);
        const Loaded l = load(sampleFile(model, "glTF"));
        (void)ok(l);
        CHECK_MESSAGE(!l.has(Diagnostic::Info, ext), l.all());
    }
    // CubeVisibility lists KHR_node_visibility in extensionsRequired: refused while it was LaterPhase (exit 2).
    const Loaded cv = load(sampleFile("CubeVisibility", "glTF"));
    (void)ok(cv);
    CHECK_MESSAGE(!cv.has(Diagnostic::Info, "KHR_node_visibility"), cv.all());
    // Plan F6 Task 5: clearcoat, sheen, specular Supported (no info line); Task 6: iridescence, anisotropy,
    // retroreflection.
    for (const auto& [model, ext] : {std::pair{"ClearCoatTest", "KHR_materials_clearcoat"},
                                     std::pair{"SheenChair", "KHR_materials_sheen"},
                                     std::pair{"SpecularTest", "KHR_materials_specular"},
                                     // Plan F6 Task 6.
                                     std::pair{"IridescenceMetallicSpheres", "KHR_materials_iridescence"},
                                     std::pair{"AnisotropyStrengthTest", "KHR_materials_anisotropy"},
                                     std::pair{"TrafficCone", "KHR_materials_retroreflection"},
                                     // Plan F6 Task 7.
                                     std::pair{"TransmissionTest", "KHR_materials_transmission"},
                                     std::pair{"AttenuationTest", "KHR_materials_volume"},
                                     std::pair{"DispersionTest", "KHR_materials_dispersion"},
                                     // Plan F6 Task 8.
                                     std::pair{"DiffuseTransmissionTest", "KHR_materials_diffuse_transmission"},
                                     std::pair{"MaterialsVariantsShoe", "KHR_materials_variants"}}) {
        CAPTURE(model);
        const Loaded l = load(sampleFile(model, "glTF"));
        (void)ok(l);
        CHECK_MESSAGE(!l.has(Diagnostic::Info, ext), l.all());
    }
    // Plan F6 Task 8: no F6 extension is LaterPhase any more; a later phase's extension keeps the info line.
    using St = eng::asset::ExtensionInfo::Status;
    CHECK(eng::asset::extensionInfo("KHR_materials_diffuse_transmission").status == St::Supported);
    CHECK(eng::asset::extensionInfo("KHR_materials_variants").status == St::Supported);
    CHECK(eng::asset::extensionInfo("KHR_interactivity").status == St::Supported); // plan F16 Task 6
    CHECK(eng::asset::extensionInfo("EXT_lights_image_based").status == St::Supported); // plan F8 Task 9
    // Plan F8 Task 9: no real extension is left for a later phase, the entry ENG_test_later_phase stands for one.
    CHECK(eng::asset::extensionInfo("ENG_test_later_phase").status == St::LaterPhase);
    // No Sample-Asset uses a later-phase extension without requiring it any more (unit.asset.conformance's info
    // checks count 0 since plan F6 Task 8), so the info rule is checked here on a minimal file: a used later-phase
    // extension loads with the "parsed and ignored, supported from <phase>" info line.
    const std::filesystem::path tmp = tempFile("eng_f06t8_later_phase ç", ".gltf");
    {
        std::ofstream out(tmp, std::ios::binary);
        out << R"({"asset": {"version": "2.0"}, "extensionsUsed": ["ENG_test_later_phase"]})";
    }
    const Loaded lp = load(tmp);
    std::filesystem::remove(tmp);
    (void)ok(lp);
    CHECK_MESSAGE(lp.has(Diagnostic::Info, "ENG_test_later_phase"), lp.all());
    CHECK_MESSAGE(lp.has(Diagnostic::Info, "supported from F99"), lp.all());
}

} // TEST_SUITE
