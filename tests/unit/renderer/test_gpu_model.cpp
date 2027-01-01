// GpuModel on a recording IDevice (no GPU, no shaders): what the renderer uploads and creates for a hand-made ModelData,
// for the rules a golden image shows only on a model that has the case.
//
//   renderer_gpu_model_tests [doctest options]   (ctest unit.renderer.gpu_model)
//
//   vertices     PbrVertex streams: the defaults of missing attributes; the generated tangents of the selected
//                KHR_materials_variants material.
//   mips         the levels of a decoded image: 2 x 2 box, colour averaged in linear light, byte for byte.
//   mipmapping   a glTF sampler without mipmapping reads level 0 of a texture that has more levels.
//   uv sets      TEXCOORD_2 / 3 (and their morph deltas) in the shader's two UV inputs.
//   units        plan F10 Task 14: the units and the cbuffer of a material whose key has packed slots.
//   samplers     the sampler of each extension texture: one per extension while they agree, else one per distinct sampler.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "asset/ModelData.h"
#include "renderer/CpuDeform.h"
#include "renderer/GpuModel.h"
#include "renderer/TextureUpload.h"
#include "rhi/Rhi.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace eng;
using namespace eng::renderer;

namespace {

// Keeps every resource's description and initial data; everything GpuModel does not use is an error.
class RecordingDevice final : public rhi::IDevice {
public:
    std::map<uint64_t, std::vector<std::byte>> buffers;
    std::map<uint64_t, rhi::TextureDesc> textures;
    std::map<uint64_t, rhi::SamplerDesc> samplers;

    explicit RecordingDevice(rhi::Backend backend = rhi::Backend::Vulkan) {
        caps_.backend = backend;
        caps_.tier = backend == rhi::Backend::Vulkan ? 2 : 1;
        caps_.maxBindingsPerStage.texture = 128;
        caps_.maxBindingsPerStage.sampler = 16;
        caps_.maxSamplerAnisotropy = 16;
    }
    const rhi::DeviceCaps& caps() const override { return caps_; }
    Result<rhi::BufferHandle> createBuffer(const rhi::BufferDesc&, std::span<const std::byte> init) override {
        buffers[++next_].assign(init.begin(), init.end());
        return rhi::BufferHandle{next_};
    }
    Result<rhi::TextureHandle> createTexture(const rhi::TextureDesc& d, std::span<const rhi::SubresourceData>) override {
        textures[++next_] = d;
        return rhi::TextureHandle{next_};
    }
    Result<rhi::SamplerHandle> createSampler(const rhi::SamplerDesc& d) override {
        samplers[++next_] = d;
        return rhi::SamplerHandle{next_};
    }
    void destroy(rhi::Handle) override {}
    Result<void> updateBuffer(rhi::BufferHandle, std::span<const std::byte>) override { return unused(); }
    Result<rhi::ShaderHandle> createShader(const rhi::ShaderBlob&) override { return unused(); }
    Result<rhi::PipelineHandle> createGraphicsPipeline(const rhi::GraphicsPipelineDesc&) override { return unused(); }
    Result<rhi::PipelineHandle> createComputePipeline(const rhi::ComputePipelineDesc&) override { return unused(); }
    Result<rhi::BindGroupHandle> createBindGroup(const rhi::BindGroupDesc&) override { return unused(); }
    rhi::BufferBinding allocTransient(uint64_t, uint64_t) override { return {}; }
    Result<rhi::SwapchainHandle> createSwapchain(const rhi::SwapchainDesc&) override { return unused(); }
    Result<rhi::TextureHandle> acquireNextImage(rhi::SwapchainHandle) override { return unused(); }
    Result<void> resizeSwapchain(rhi::SwapchainHandle, uint32_t, uint32_t) override { return unused(); }
    Result<void> setSwapchainVsync(rhi::SwapchainHandle, bool) override { return unused(); }
    rhi::ICommandList& beginFrame() override { std::abort(); }
    Result<void> submitAndWait() override { return unused(); }
    Result<void> present(rhi::SwapchainHandle) override { return unused(); }
    Result<rhi::Image> readback(rhi::TextureHandle) override { return unused(); }
    Result<std::vector<std::byte>> readbackSubresource(rhi::TextureHandle, uint32_t, uint32_t) override {
        return unused();
    }
    uint32_t validationErrorCount() const override { return 0; }
    rhi::NativeHandles nativeHandles() const override { return {}; }
    double gpuFrameMs() const override { return 0.0; }

private:
    static std::unexpected<Error> unused() { return std::unexpected(Error{2, "RecordingDevice: not implemented"}); }
    rhi::DeviceCaps caps_;
    uint32_t next_ = 0;
};

// A unit quad (4 vertices, 2 triangles), `materials` materials and one 4 x 4 image.
asset::ModelData quadModel(size_t materials) {
    asset::ModelData m;
    asset::Primitive p;
    p.vertexCount = 4;
    p.position = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
    p.normal.assign(4, {0.0f, 0.0f, 1.0f});
    p.indices = {0, 1, 2, 0, 2, 3};
    p.material = materials ? 0 : -1;
    asset::Mesh mesh;
    mesh.primitives.push_back(std::move(p));
    m.meshes.push_back(std::move(mesh));
    m.materials.resize(materials);
    asset::Image img;
    img.decoded = true;
    img.width = img.height = 4;
    img.rgba8.assign(4 * 4 * 4, 255);
    m.images.push_back(std::move(img));
    return m;
}

struct Built {
    std::unique_ptr<RecordingDevice> dev = std::make_unique<RecordingDevice>();
    std::vector<asset::Diagnostic> diags;
    std::unique_ptr<GpuModel> gpu;

    const GpuPrimitive& prim() const { return gpu->meshes().at(0).at(0); }
    std::vector<PbrVertex> vertices() const {
        const std::vector<std::byte>& b = dev->buffers.at(prim().vertices.id);
        std::vector<PbrVertex> v(b.size() / sizeof(PbrVertex));
        std::memcpy(v.data(), b.data(), v.size() * sizeof(PbrVertex));
        return v;
    }
};

Built build(const asset::ModelData& m, int variant = -1, rhi::Backend backend = rhi::Backend::Vulkan) {
    Built b;
    b.dev = std::make_unique<RecordingDevice>(backend);
    auto r = GpuModel::create(*b.dev, m, b.diags, variant);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    b.gpu = std::move(*r);
    return b;
}

} // namespace

TEST_SUITE("renderer.gpu_model") {

TEST_CASE("vertices: a primitive without TANGENT, TEXCOORD and COLOR_0 gets the shader's defaults") {
    const Built b = build(quadModel(0));
    const std::vector<PbrVertex> v = b.vertices();
    REQUIRE(v.size() == 4);
    CHECK(v[2].position[0] == 1.0f);
    CHECK(v[2].tangent[0] == 1.0f);
    CHECK(v[2].tangent[3] == 1.0f);
    CHECK(v[2].uv0[0] == 0.0f);
    CHECK(v[2].color[3] == 1.0f);
    CHECK(b.diags.empty());
}

TEST_CASE("vertices: generated tangents follow the normal-texture UV set of the selected variant's material") {
    asset::ModelData m = quadModel(3);
    asset::Primitive& p = m.meshes[0].primitives[0];
    p.variantMaterials = {1, 2};
    m.materials[1].normal.image = 0; // TEXCOORD_0
    m.materials[2].normal.image = 0;
    m.materials[2].normal.texCoord = 1;
    for (int set = 0; set < 2; ++set) {
        p.texCoord[static_cast<size_t>(set)].assign(4, {0.0f, 0.0f});
    }
    p.generatedTangents = true; // as the loader leaves them: set 0 in `tangent`, set 1 beside it
    p.tangent.assign(4, {0.0f, 1.0f, 0.0f, 1.0f});
    p.variantTangents[1].assign(4, {-1.0f, 0.0f, 0.0f, 1.0f});
    CHECK(build(m, 0).vertices().at(3).tangent[1] == 1.0f);
    CHECK(build(m, 1).vertices().at(3).tangent[0] == -1.0f);
    CHECK(build(m, -1).vertices().at(3).tangent[1] == 1.0f); // no normal map: any tangent
}

TEST_CASE("mipmapping: a NEAREST / LINEAR minFilter reads level 0 of an image another material uses with mipmaps") {
    asset::ModelData m = quadModel(2);
    m.samplers.resize(3);
    m.samplers[1].mipFilter = asset::MipFilter::None;    // minFilter LINEAR
    m.samplers[2].mipFilter = asset::MipFilter::Nearest; // LINEAR_MIPMAP_NEAREST
    m.materials[0].baseColor.image = 0;
    m.materials[0].baseColor.sampler = 0;
    m.materials[0].emissive.image = 0;
    m.materials[0].emissive.sampler = 2;
    m.materials[1].baseColor.image = 0;
    m.materials[1].baseColor.sampler = 1;
    const Built b = build(m);
    const auto sampler = [&](int material, size_t slot) {
        return b.dev->samplers.at(b.gpu->material(material).samplers.at(slot).id);
    };
    CHECK(b.dev->textures.at(b.gpu->material(1).textures[0].id).mipLevels == 3); // 4 x 4, shared
    CHECK(sampler(0, 0).maxLod == rhi::kNoLodClamp);
    CHECK(sampler(0, 4).maxLod == rhi::kNoLodClamp);
    CHECK(sampler(1, 0).mipFilter == rhi::Filter::Nearest);
    CHECK(sampler(1, 0).minFilter == rhi::Filter::Linear);
    CHECK(sampler(1, 0).maxLod > 0.0f); // 0 would make every sample a magnification
    CHECK(sampler(1, 0).maxLod < 0.5f); // the nearest level is 0
    CHECK(sampler(1, 0).maxAnisotropy == 1);
}

TEST_CASE("uv sets: a material's textures get the TEXCOORD sets they name") {
    asset::ModelData m = quadModel(1);
    asset::Primitive& p = m.meshes[0].primitives[0];
    for (uint32_t set = 0; set < asset::kMaxTexCoords; ++set) { // TEXCOORD_n = (n, 10 n)
        p.texCoord[set].assign(4, {float(set), 10.0f * float(set)});
    }
    asset::Material& mat = m.materials[0];
    const auto ref = [](uint32_t set) {
        asset::TextureRef t;
        t.image = 0;
        t.texCoord = set;
        return t;
    };
    // The TEXCOORD set that the constant `input` of a texture leads to.
    const auto sampled = [](const Built& b, uint32_t input) {
        const PbrVertex v = b.vertices().at(2);
        const float* uv = (input & 0xFFu) == 0u ? v.uv0 : v.uv1;
        CHECK(uv[1] == 10.0f * uv[0]);
        return static_cast<int>(uv[0]);
    };
    const auto core = [&](const Built& b, uint32_t slot) { // baseColor, metallicRoughness, normal, occlusion, emissive
        const MaterialCB& cb = b.gpu->material(0).constants;
        return sampled(b, slot < 4 ? cb.texCoordSets[slot] : cb.texCoordSets2[0]);
    };

    SUBCASE("TEXCOORD_0 / 1 keep their inputs") {
        mat.baseColor = ref(1);
        mat.emissive = ref(0);
        const Built b = build(m);
        CHECK(b.gpu->material(0).constants.texCoordSets[0] == 1u);
        CHECK(core(b, 0) == 1);
        CHECK(core(b, 4) == 0);
    }
    SUBCASE("every pair of sets") {
        for (uint32_t first = 0; first < asset::kMaxTexCoords; ++first) {
            for (uint32_t second = 0; second < asset::kMaxTexCoords; ++second) {
                CAPTURE(first);
                CAPTURE(second);
                mat.baseColor = ref(first);
                mat.normal = ref(second);
                mat.occlusion = ref(first);
                mat.clearcoat = asset::Clearcoat{1.0f, 0.0f, ref(second), {}, {}};
                const Built b = build(m);
                CHECK(core(b, 0) == int(first));
                CHECK(core(b, 2) == int(second));
                CHECK(core(b, 3) == int(first));
                CHECK(sampled(b, b.gpu->material(0).ext.texCoordSetsExt[0][0]) == int(second));
                CHECK(b.diags.empty());
            }
        }
    }
    SUBCASE("a third set warns and uses the first input") {
        mat.baseColor = ref(2);
        mat.occlusion = ref(0);
        mat.emissive = ref(3);
        const Built b = build(m);
        CHECK(core(b, 0) == 2);
        CHECK(core(b, 3) == 0);
        CHECK(b.gpu->material(0).constants.texCoordSets2[0] == 0u);
        REQUIRE(b.diags.size() == 1);
        CHECK(b.diags[0].message.find("emissiveTexture uses TEXCOORD_3") != std::string::npos);
    }
    SUBCASE("morph deltas follow their set, on the GPU and in the CPU deformer") {
        mat.baseColor = ref(3);
        mat.emissive = ref(1);
        p.targets.resize(1);
        p.targets[0].texCoord[3].assign(4, {0.5f, 0.25f});
        p.targets[0].texCoord[0].assign(4, {9.0f, 9.0f}); // not sampled
        const Built b = build(m);
        CHECK(core(b, 0) == 3);
        CHECK(core(b, 4) == 1);
        REQUIRE(b.prim().morphStride == 5u);
        const std::vector<std::byte>& raw = b.dev->buffers.at(b.prim().morphDeltas.id);
        std::vector<float> d(raw.size() / sizeof(float));
        std::memcpy(d.data(), raw.data(), raw.size());
        const float* uv = &d.at(3 * 4); // vertex 0, k = 3: (uv0.xy, uv1.xy)
        CHECK(uv[0] == 0.5f); // TEXCOORD_3 is in uv0: TEXCOORD_1 keeps uv1
        CHECK(uv[1] == 0.25f);
        CHECK(uv[2] == 0.0f);
        const float w[1] = {2.0f};
        std::vector<PbrVertex> out(4);
        deformCpu(p, {}, w, out, &mat);
        CHECK(out[0].uv0[0] == 4.0f);
        CHECK(out[0].uv0[1] == 30.5f);
        CHECK(out[0].uv1[0] == 1.0f);
    }
}

// MaterialExtCB: extFlags.z = 1 and texCoordSetsExt bits 8..15 = the extSamplers index (material_ext.hlsli). Slots:
// 0..2 clearcoat, 5 and 6 specular, 7 and 8 iridescence, 10 transmission, 11 thickness, 12 and 13 diffuse transmission.
TEST_CASE("samplers: textures of one extension keep their own glTF samplers") {
    asset::ModelData m = quadModel(1);
    m.samplers.resize(8);
    const asset::Wrap wraps[3] = {asset::Wrap::Repeat, asset::Wrap::ClampToEdge, asset::Wrap::MirroredRepeat};
    for (size_t i = 0; i < m.samplers.size(); ++i) { // 0 = the glTF defaults, all different
        m.samplers[i].wrapS = wraps[i % 3];
        m.samplers[i].wrapT = wraps[i / 3];
    }
    asset::Material& mat = m.materials[0];
    const auto ref = [](int sampler) {
        asset::TextureRef t;
        t.image = 0;
        t.sampler = sampler;
        return t;
    };
    // The glTF sampler slot `slot` is drawn with, found by the RHI sampler its index leads to (-1: none of them).
    const auto drawnWith = [&](const Built& b, uint32_t slot) {
        const GpuMaterial& g = b.gpu->material(0);
        const uint32_t index = g.ext.texCoordSetsExt[slot / 4][slot % 4] >> 8;
        const rhi::SamplerDesc& d = b.dev->samplers.at(g.extSamplers.at(index).id);
        for (size_t i = 0; i < m.samplers.size(); ++i) {
            if (static_cast<int>(m.samplers[i].wrapS) == static_cast<int>(d.addressU) &&
                static_cast<int>(m.samplers[i].wrapT) == static_cast<int>(d.addressV)) { // the enums list the same values
                return static_cast<int>(i);
            }
        }
        return -1;
    };
    const auto index = [](const Built& b, uint32_t slot) {
        return b.gpu->material(0).ext.texCoordSetsExt[slot / 4][slot % 4] >> 8;
    };

    SUBCASE("equal samplers: the extension's register, constants unchanged") {
        m.samplers[7] = m.samplers[0]; // another index, the same sampler; -1 = the glTF default, also the same
        mat.clearcoat = asset::Clearcoat{1.0f, 0.5f, ref(0), ref(7), ref(-1)};
        mat.specular = asset::Specular{1.0f, {1, 1, 1}, ref(1), ref(1)};
        const Built b = build(m);
        CHECK(b.gpu->material(0).ext.extFlags[2] == 0u);
        CHECK(drawnWith(b, 0) == 0);
        CHECK(b.dev->samplers.at(b.gpu->material(0).extSamplers.at(2).id).addressU ==
              rhi::AddressMode::ClampToEdge); // specular
        CHECK(b.diags.empty());
    }
    SUBCASE("LAYER: up to 5 different samplers") {
        mat.clearcoat = asset::Clearcoat{1.0f, 0.5f, ref(0), ref(1), ref(2)};
        mat.specular = asset::Specular{1.0f, {1, 1, 1}, ref(1), ref(3)};
        mat.iridescence = asset::Iridescence{1.0f, 1.3f, 100.0f, 400.0f, ref(4), ref(0)};
        const Built b = build(m);
        CHECK(b.gpu->material(0).ext.extFlags[2] == 1u);
        const int want[9] = {0, 1, 2, -1, -1, 1, 3, 4, 0};
        for (uint32_t slot : {0u, 1u, 2u, 5u, 6u, 7u, 8u}) {
            CAPTURE(slot);
            CHECK(drawnWith(b, slot) == want[slot]);
            CHECK(index(b, slot) < 5u); // the LAYER registers
        }
        CHECK(b.diags.empty());
    }
    SUBCASE("TRANS without LAYER: 4 textures, 4 samplers") {
        mat.transmission = asset::Transmission{1.0f, ref(1)};
        mat.volume = asset::Volume{};
        mat.volume->thicknessFactor = 1.0f;
        mat.volume->thicknessTexture = ref(2);
        mat.diffuseTransmission = asset::DiffuseTransmission{0.5f, ref(3), {1, 1, 1}, ref(4)};
        const Built b = build(m);
        CHECK(b.gpu->material(0).ext.extFlags[2] == 1u);
        for (uint32_t slot = 10; slot <= 13; ++slot) {
            CAPTURE(slot);
            CHECK(drawnWith(b, slot) == static_cast<int>(slot) - 9);
            const uint32_t i = index(b, slot);
            CHECK((i == 5u || i == 6u || i == 0u || i == 1u)); // the registers a TRANS key without LAYER declares
        }
        CHECK(b.diags.empty());
    }
    SUBCASE("LAYER + TRANS: 7 samplers, the eighth warns and uses the first") {
        mat.clearcoat = asset::Clearcoat{1.0f, 0.5f, ref(0), ref(1), ref(2)};
        mat.specular = asset::Specular{1.0f, {1, 1, 1}, ref(3), ref(4)};
        mat.transmission = asset::Transmission{1.0f, ref(5)};
        mat.volume = asset::Volume{};
        mat.volume->thicknessFactor = 1.0f;
        mat.volume->thicknessTexture = ref(6);
        mat.diffuseTransmission = asset::DiffuseTransmission{0.5f, ref(7), {1, 1, 1}, ref(6)};
        const Built b = build(m);
        const std::pair<uint32_t, int> want[] = {{0, 0}, {1, 1}, {2, 2}, {5, 3}, {6, 4}, {10, 5}, {11, 6}, {12, 0}, {13, 6}};
        for (const auto& [slot, sampler] : want) {
            CAPTURE(slot);
            CHECK(drawnWith(b, slot) == sampler);
        }
        REQUIRE(b.diags.size() == 1);
        CHECK(b.diags[0].message.find("diffuseTransmissionTexture needs a sampler beyond the 7 different ones") !=
              std::string::npos);
    }
}

// The definition of the mip chain, texel by texel (plan F3 Task 3). Golden images hold its last bit.
std::vector<uint8_t> nextLevel(const std::vector<uint8_t>& src, uint32_t w, uint32_t h, bool srgb) {
    const auto toLinear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    const auto toSrgb = [](float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f; };
    const uint32_t nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
    std::vector<uint8_t> out;
    for (uint32_t i = 0; i < nw * nh * 4; ++i) {
        const uint32_t x = i / 4 % nw, y = i / 4 / nw, c = i % 4;
        const bool colour = srgb && c < 3;
        float sum = 0.0f;
        for (uint32_t k = 0; k < 4; ++k) {
            const uint32_t sx = std::min(w - 1, 2 * x + k % 2), sy = std::min(h - 1, 2 * y + k / 2);
            const float v = src[(size_t(sy) * w + sx) * 4 + c] / 255.0f;
            sum += colour ? toLinear(v) : v;
        }
        const float o = colour ? toSrgb(sum * 0.25f) : sum * 0.25f;
        out.push_back(static_cast<uint8_t>(std::lround(std::clamp(o, 0.0f, 1.0f) * 255.0f)));
    }
    return out;
}

TEST_CASE("the mips of a decoded image equal their definition byte for byte") {
    const RecordingDevice device;
    std::mt19937 random(7);
    struct Case {
        uint32_t w, h;
        int step; // the bytes of a texel differ by at most this from their neighbours: small steps test the rounding
    };
    for (const Case& c : {Case{512, 300, 255}, Case{301, 517, 3}, Case{256, 256, 1}, Case{1, 97, 40}, Case{5, 1, 255}, Case{1, 1, 0}}) {
        asset::Image image;
        image.decoded = true;
        image.width = c.w;
        image.height = c.h;
        for (uint32_t i = 0; i < c.w * c.h * 4; ++i) {
            const int base = static_cast<int>(i / 4 / c.w % 256); // every value
            image.rgba8.push_back(static_cast<uint8_t>(std::min(255, base + static_cast<int>(random() % unsigned(c.step + 1)))));
        }
        for (const bool srgb : {false, true}) {
            CAPTURE(c.w);
            CAPTURE(c.h);
            CAPTURE(srgb);
            const auto data = prepareTexture(image, device.caps(), srgb);
            REQUIRE(data.has_value());
            CHECK((data->desc.format == (srgb ? rhi::Format::RGBA8_SRGB : rhi::Format::RGBA8_UNORM)));
            REQUIRE(data->levels.size() == data->desc.mipLevels);
            std::vector<uint8_t> want = image.rgba8;
            uint32_t w = c.w, h = c.h;
            for (size_t level = 0; level < data->levels.size(); ++level) {
                CAPTURE(level);
                CHECK((data->levels[level] == want));
                want = nextLevel(want, w, h, srgb);
                w = std::max(1u, w / 2);
                h = std::max(1u, h / 2);
            }
            CHECK(data->levels.back().size() == 4);
        }
    }
}

TEST_CASE("units: a LAYER material on a target with packed slots") {
    asset::ModelData m = quadModel(2);
    m.samplers.resize(3);
    m.samplers[1].wrapS = m.samplers[2].wrapS = asset::Wrap::ClampToEdge; // 0: the glTF default
    asset::Material& mat = m.materials[0];
    const auto ref = [](int sampler) {
        asset::TextureRef t;
        t.image = 0;
        t.sampler = sampler;
        return t;
    };
    mat.metallicRoughness = ref(-1);
    mat.occlusion = ref(0);
    mat.clearcoat.emplace();
    mat.clearcoat->texture = ref(1);
    mat.clearcoat->roughnessTexture = ref(2);
    mat.transmission.emplace();
    mat.transmission->texture = ref(1);
    for (const rhi::Backend backend : {rhi::Backend::WebGPU, rhi::Backend::GLES}) {
        const Built b = build(m, -1, backend);
        const GpuMaterial& g = b.gpu->material(0);
        CHECK(g.key.layer);
        CHECK(g.key.transmission);
        CHECK(g.packed.used == 2);
        MaterialSlotsCB cb{};
        const std::vector<std::byte>& bytes = b.dev->buffers.at(g.slotsCbuffer.id);
        REQUIRE(bytes.size() == sizeof(cb));
        std::memcpy(&cb, bytes.data(), sizeof(cb));
        CHECK(cb.slotUnits[0][0] == 254); // base colour
        CHECK(cb.slotUnits[0][1] == 0);
        CHECK(cb.slotUnits[0][2] == 255); // normal
        CHECK(cb.slotUnits[0][3] == 0);   // the same image, the same sampler values
        CHECK(cb.slotUnits[1][1] == 1);   // clearcoat
        CHECK(cb.slotUnits[1][2] == 1);
        CHECK(cb.slotUnits[3][3] == 1);   // transmission
        CHECK((g.packed.units[0].first == g.textures[1]));
        CHECK((b.dev->samplers.at(g.packed.units[0].second.id).addressU == rhi::AddressMode::Repeat));
        CHECK((b.dev->samplers.at(g.packed.units[1].second.id).addressU == rhi::AddressMode::ClampToEdge));
        for (uint32_t u = 2; u < kMaterialUnits; ++u) { // every binding has a resource: the white texel
            CHECK((g.packed.units[u].first == g.textures[0]));
            CHECK(b.dev->samplers.contains(g.packed.units[u].second.id));
        }
        CHECK_FALSE(b.gpu->material(1).slotsCbuffer); // a base material
    }
    const Built b = build(m);
    CHECK(b.gpu->material(0).key.layer);
    CHECK_FALSE(b.gpu->material(0).slotsCbuffer);
}

} // TEST_SUITE
