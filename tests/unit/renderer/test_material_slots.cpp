// The packed material slots (plan F10 Task 14, engine/renderer/MaterialSlots.h) without a GPU.
//
//   renderer_material_slots_tests [doctest options]   (ctest unit.renderer.material_slots)
//
//   units      equal (texture, sampler) pairs share one of the 8 units; a missing texture takes none.
//   fit        which of the LAYER and TRANS groups stays when a material has more textures than units, and the text.
//   samples    every material of the glTF-Sample-Assets, loaded: the largest has 6 distinct textures.
//   tables     iblLutTexture has the values of the three separate lookup tables.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "asset/GltfLoader.h"
#include "renderer/GpuModel.h"
#include "renderer/Ibl.h"
#include "renderer/MaterialSlots.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <initializer_list>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace eng;
using namespace eng::renderer;
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kNormal = 2;            // TEX_NORMAL
constexpr uint32_t kClearcoatNormal = 5 + 2; // 5 + TEX_EXT_CLEARCOAT_NORMAL
constexpr uint32_t kRetroreflection = 5 + 14;

const rhi::TextureHandle A{101};
const rhi::SamplerHandle s0{201}, s1{202};

// The first slots have these textures.
MaterialSlots slots(std::initializer_list<std::pair<rhi::TextureHandle, rhi::SamplerHandle>> list) {
    MaterialSlots out = emptySlots();
    uint32_t i = 0;
    for (const auto& [t, s] : list) {
        out[i].texture = t;
        out[i].sampler = s;
        out[i++].present = true;
    }
    return out;
}
// A different texture in each of these slots.
MaterialSlots different(std::initializer_list<uint32_t> list) {
    MaterialSlots out = emptySlots();
    for (const uint32_t i : list) {
        out[i].texture.id = 300 + i;
        out[i].sampler = s0;
        out[i].present = true;
    }
    return out;
}

} // namespace

TEST_SUITE("renderer.material_slots") {

TEST_CASE("equal texture and sampler share a unit; another sampler does not") {
    CHECK(packMaterial(slots({{A, s0}, {A, s0}}), 0b11).used == 1);
    CHECK(packMaterial(slots({{A, s0}, {A, s1}}), 0b11).used == 2);
    const PackedMaterial p = packMaterial(slots({{A, s1}, {A, s0}, {A, s1}}), 0b111);
    CHECK(p.unitOfSlot[0] == 0);
    CHECK(p.unitOfSlot[1] == 1);
    CHECK(p.unitOfSlot[2] == 0);
    CHECK((p.units[1] == std::pair{A, s0}));
}

TEST_CASE("missing textures take no unit") {
    const PackedMaterial p = packMaterial(emptySlots(), ~0u);
    CHECK(p.used == 0);
    CHECK(p.unitOfSlot[0] == 254);
    CHECK(p.unitOfSlot[kNormal] == 255);
    CHECK(p.unitOfSlot[kClearcoatNormal] == 255);
    CHECK(p.unitOfSlot[kRetroreflection] == 254);
}

TEST_CASE("a slot whose bit is not set takes no unit") {
    const PackedMaterial p = packMaterial(slots({{A, s0}, {A, s1}, {A, s0}}), 0b010);
    CHECK(p.used == 1);
    CHECK(p.unitOfSlot[0] == 254);
    CHECK(p.unitOfSlot[1] == 0);
    CHECK(p.unitOfSlot[kNormal] == 255);
}

TEST_CASE("more than 8 textures: 8 have a unit, the count says how many there are") {
    const PackedMaterial p = packMaterial(different({0, 1, 2, 3, 4, 5, 6, 8, 9, 10}), ~0u);
    CHECK(p.distinct == 10);
    CHECK(p.used == 8);
    CHECK(p.unitOfSlot[8] == 7);
    CHECK(p.unitOfSlot[9] == 254);
}

TEST_CASE("the cbuffer has the unit of slot i at [i / 4][i % 4]") {
    const MaterialSlotsCB cb = materialSlotsData(packMaterial(different({0, 6, 19}), ~0u));
    CHECK(cb.slotUnits[0][0] == 0);
    CHECK(cb.slotUnits[1][2] == 1);
    CHECK(cb.slotUnits[4][3] == 2);
    CHECK(cb.slotUnits[0][2] == 255);
}

TEST_CASE("nine distinct textures drop TRANS with the count") { // the five base slots and the four of TRANS
    const auto f = fitGroups(different({0, 1, 2, 3, 4, 15, 16, 17, 18}), true, true);
    CHECK(f.layer);
    CHECK_FALSE(f.trans);
    CHECK(f.reason == "base PBR: TRANS dropped (9 distinct textures > 8 units)");
}

TEST_CASE("LAYER goes first where that is enough; both go where one is not") {
    const auto f = fitGroups(different({0, 1, 2, 3, 4, 5, 6, 15, 16}), true, true);
    CHECK_FALSE(f.layer);
    CHECK(f.trans);
    CHECK(f.reason == "base PBR: LAYER dropped (9 distinct textures > 8 units)");
    const auto g = fitGroups(different({0, 1, 2, 3, 4, 5, 6, 8, 9, 15, 16, 17, 18}), true, true);
    CHECK_FALSE(g.layer);
    CHECK_FALSE(g.trans);
    CHECK(g.reason == "base PBR: LAYER and TRANS dropped (13 distinct textures > 8 units)");
    const auto h = fitGroups(different({0, 1, 2, 3, 4, 5, 6, 8}), true, true);
    CHECK(h.layer);
    CHECK(h.trans);
    CHECK(h.reason.empty());
    // The textures of a group that is not asked for do not count.
    CHECK(fitGroups(different({0, 1, 2, 3, 4, 5, 6, 8, 15, 16, 17, 18}), true, false).layer);
}

TEST_CASE("fitMaterial: units on WebGPU and OpenGL ES, samplers elsewhere; a switched off extension takes no unit") {
    const MaterialKeyBits both{false, true, true};
    const MaterialSlots nine = different({0, 1, 2, 3, 4, 15, 16, 17, 18});
    const uint32_t on = kExtClearcoat | kExtTransmission | kExtVolume | kExtDiffuseTransmission;
    rhi::DeviceCaps c;
    c.maxBindingsPerStage.sampler = 16;
    c.maxBindingsPerStage.texture = 128;
    for (const rhi::Backend b : {rhi::Backend::WebGPU, rhi::Backend::GLES}) {
        c.backend = b;
        CHECK(hasPackedSlots(c));
        const MaterialFit f = fitMaterial(both, nine, on, c);
        CHECK(f.key.layer);
        CHECK_FALSE(f.key.transmission);
        CHECK(f.distinct == 9);
        CHECK(f.reason == "base PBR: TRANS dropped (9 distinct textures > 8 units)");
        CHECK(fitMaterial(both, nine, on & ~kExtVolume, c).key.transmission);
        CHECK(fitMaterial(MaterialKeyBits{true, false, false}, nine, on, c).key.unlit);
    }
    for (const rhi::Backend b : {rhi::Backend::Vulkan, rhi::Backend::D3D11, rhi::Backend::D3D12}) {
        c.backend = b;
        CHECK_FALSE(hasPackedSlots(c));
        CHECK(fitMaterial(both, nine, on, c).key.transmission);
    }
    c.maxBindingsPerStage.sampler = 13;
    CHECK(fitMaterial(both, nine, on, c).reason == "base PBR: LAYER group dropped (16 samplers > 13)");
}

TEST_CASE("materialSlots: one texture per image and colour space, one sampler per set of values") {
    asset::ModelData m;
    m.images.resize(2);
    m.samplers.resize(4);
    m.samplers[1].wrapS = m.samplers[3].wrapS = asset::Wrap::ClampToEdge; // 0 and 2: the glTF default
    asset::Material mat;
    const auto ref = [](int image, int sampler) {
        asset::TextureRef t;
        t.image = image;
        t.sampler = sampler;
        return t;
    };
    mat.baseColor = ref(0, -1);
    mat.metallicRoughness = ref(0, 0); // the same image as linear data
    mat.occlusion = ref(0, 2);
    mat.normal = ref(1, 1);
    mat.emissive = ref(7, 0); // no such image
    mat.clearcoat.emplace();
    mat.clearcoat->normalTexture = ref(1, 3);
    mat.sheen.emplace();
    mat.sheen->colorTexture = ref(0, 0); // sRGB, as the base colour
    const PackedMaterial p = packMaterial(materialSlots(m, mat), ~0u);
    CHECK(p.distinct == 3);
    CHECK(p.unitOfSlot[0] != p.unitOfSlot[1]);
    CHECK(p.unitOfSlot[1] == p.unitOfSlot[3]);
    CHECK(p.unitOfSlot[kNormal] == p.unitOfSlot[kClearcoatNormal]);
    CHECK(p.unitOfSlot[0] == p.unitOfSlot[5 + 3]);
    CHECK(p.unitOfSlot[4] == 254);
}

TEST_CASE("every material of the sample assets fits") {
    std::vector<fs::path> files;
    const std::string_view models = ENG_TEST_SAMPLE_MODELS;
    for (const auto& e : fs::recursive_directory_iterator(fs::path(std::u8string(models.begin(), models.end())))) {
        if (e.path().extension() == ".gltf" || e.path().extension() == ".glb") {
            files.push_back(e.path());
        }
    }
    REQUIRE(files.size() > 250);
    std::atomic<size_t> next = 0, materials = 0, loaded = 0;
    std::mutex mutex;
    uint32_t most = 0;
    std::string where;
    std::vector<std::thread> threads;
    for (int t = 0; t < 6; ++t) { // each file is decoded: about 6 minutes on one thread in Debug
        threads.emplace_back([&] {
            for (size_t i = next++; i < files.size(); i = next++) {
                const auto model = asset::loadGltf(files[i], asset::LoadOptions{}, nullptr);
                if (!model) {
                    continue; // an extension that the loader refuses: unit.asset.conformance
                }
                ++loaded;
                for (const asset::Material& m : model->materials) {
                    ++materials;
                    const uint32_t n = packMaterial(materialSlots(*model, m), ~0u).distinct;
                    const std::lock_guard lock(mutex);
                    if (n > most) {
                        most = n;
                        where = files[i].filename().string() + ", " + m.name;
                    }
                }
            }
        });
    }
    for (std::thread& t : threads) {
        t.join();
    }
    MESSAGE(loaded.load() << " of " << files.size() << " files, " << materials.load() << " materials; most: " << most << " (" << where << ")");
    CHECK(loaded > 250);
    CHECK(most == 6);
}

TEST_CASE("iblLutTexture: the tables keep their values") {
    const auto e = ibl::sheenELut(ibl::embeddedSheenELutPng());
    REQUIRE(e.has_value());
    REQUIRE(e->width == 1024);
    // Smooth tables of the size of an .hdr environment: the texels themselves.
    const auto tables = [](uint32_t n) {
        ibl::LutTexels t;
        for (uint32_t i = 0; i < n * n; ++i) {
            const float x = (float(i % n) + 0.5f) / float(n), y = (float(i / n) + 0.5f) / float(n);
            t.ggx.insert(t.ggx.end(), {x * y, 1.0f - x, 0.0f, 1.0f});
            t.charlie.insert(t.charlie.end(), {0.0f, 0.0f, std::exp(-3.0f * x) * y, 1.0f});
        }
        return t;
    };
    const ibl::LutTexels large = tables(1024);
    const ibl::IblLut same = ibl::packLuts(large, 1024, *e);
    REQUIRE(same.size == 1024);
    REQUIRE(same.rgba.size() == size_t(1024) * 1024 * 4);
    size_t wrong = 0;
    for (size_t i = 0; i < size_t(1024) * 1024; ++i) {
        const float* o = &same.rgba[i * 4];
        wrong += o[0] != large.ggx[i * 4] || o[1] != large.ggx[i * 4 + 1] || o[2] != large.charlie[i * 4 + 2] ||
                 o[3] != float(e->rgba8[i * 4]) / 255.0f;
    }
    CHECK(wrong == 0);

    // The tables of the built-in environment, 128 x 128 there: read as a sampler reads the separate ones.
    ibl::Params p;
    p.lutResolution = 128;
    p.lutSampleCount = 64;
    const ibl::LutTexels small{ibl::sampleGGXLut(p), ibl::sampleCharlieLut(p)};
    const ibl::IblLut packed = ibl::packLuts(small, 128, *e);
    REQUIRE(packed.size == 1024);
    const auto sample = [](const std::vector<float>& t, uint32_t n, int channel, float u, float v) {
        const float x = std::clamp(u * float(n) - 0.5f, 0.0f, float(n - 1)), y = std::clamp(v * float(n) - 0.5f, 0.0f, float(n - 1));
        const auto x0 = uint32_t(x), y0 = uint32_t(y);
        const uint32_t x1 = std::min(x0 + 1, n - 1), y1 = std::min(y0 + 1, n - 1);
        const auto at = [&](uint32_t i, uint32_t j) { return t[(size_t(j) * n + i) * 4 + size_t(channel)]; };
        const float a = std::lerp(at(x0, y0), at(x1, y0), x - float(x0)), b = std::lerp(at(x0, y1), at(x1, y1), x - float(x0));
        return std::lerp(a, b, y - float(y0));
    };
    float worst = 0.0f;
    for (uint32_t j = 0; j < 500; ++j) {
        for (uint32_t i = 0; i < 500; ++i) {
            const float u = (float(i) + 0.37f) / 500.0f, v = (float(j) + 0.61f) / 500.0f;
            for (const int c : {0, 1}) {
                worst = std::max(worst, std::abs(sample(packed.rgba, 1024, c, u, v) - sample(small.ggx, 128, c, u, v)));
            }
            worst = std::max(worst, std::abs(sample(packed.rgba, 1024, 2, u, v) - sample(small.charlie, 128, 2, u, v)));
        }
    }
    MESSAGE("largest difference of a 128 x 128 table: " << worst);
    CHECK(worst <= 1.0f / 255.0f); // at the steep corner of the tables, where a sample falls on the bend at one of their texels

    // r.IBL.SheenAlbedoLut = 0: one black texel; the size is that of the other two tables.
    const ibl::IblLut none = ibl::packLuts(small, 128, ibl::SheenELut{1, 1, {0, 0, 0, 255}});
    REQUIRE(none.size == 128);
    CHECK(none.rgba[3] == 0.0f);
    CHECK(none.rgba[0] == small.ggx[0]);
}

} // TEST_SUITE
