// pbr binding budget (plan F6 Task 4, Review Focus 4; spec §6.2 "FALLBACK by texture count"). No GPU: reads the
// reflection JSON of every pbr entry in the two packs (<shaderDir>/spirv.shaderpack, dxbc.shaderpack).
//
//   renderer_binding_budget_tests [doctest options]   (ctest unit.renderer.binding_budget)
//
//   limits      every pbr key, per stage: <= 16 samplers, <= 128 shader resource views (textures + read-only storage
//               buffers), <= 14 cbuffers (the D3D11 limits of docs/caps/d3d11-fl1*-*.json, every feature level);
//   declared    every pbr key's samplers per stage <= pbrSamplerBudget(its LAYER / TRANS bits) (8 base, + 5 LAYER,
//               + 3 TRANS, + 5 TRANS without LAYER: the counts the resolver's group drop uses, Permutation.h); DXC / FXC strip unsampled
//               bindings while a group's body is a stub, so the reflection may be lower (plan Tasks 5-8 fill them);
//               plan F6 Task 8: every body is filled, so every LAYER1_TRANS1 pixel stage reflects exactly 16 samplers;
//   base keys   every LAYER0_TRANS0 key has exactly the space 0..3 resource lists of its Task 3 key
//               (tests/unit/renderer/data/pbr_base_bindings_t3.json, copied from the packs at the Task 3 commit, the last
//               change to the base Material cbuffer): the feature-group declarations do not move a base binding. The Frame
//               cbuffer has grown since (plan F8 Task 1 appended 208 bytes); its binding is the Task 3 one.
#define DOCTEST_CONFIG_IMPLEMENT
#include "renderer/Permutation.h"
#include "rhi/ShaderLibrary.h"
#include "rhi/ShaderPack.h"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "../common/CrashReport.h"
#include "../common/HostShaders.h"

namespace fs = std::filesystem;

namespace {

fs::path u8(std::string_view s) {
    return fs::path(std::u8string(s.begin(), s.end()));
}

nlohmann::json readJson(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(in.good(), eng::rhi::pathToUtf8(p));
    return nlohmann::json::parse(in);
}

struct Counts {
    int samplers = 0, views = 0, cbuffers = 0;
};
Counts countOf(const nlohmann::json& resources) {
    Counts c;
    for (const auto& r : resources) {
        const std::string kind = r.at("kind");
        const int n = r.value("arraySize", 1);
        if (kind == "sampler") {
            c.samplers += n;
        } else if (kind == "texture" || kind == "storage_ro") {
            c.views += n;
        } else if (kind == "cbuffer") {
            c.cbuffers += n;
        }
    }
    return c;
}

} // namespace

int main(int argc, char** argv) {
    eng::test::installCrashReport();
    doctest::Context ctx(argc, argv);
    return ctx.run();
}

TEST_SUITE("renderer.binding_budget") {

TEST_CASE("every pbr key: D3D11 per-stage limits, the declared sampler budget, base keys as at Task 3") {
    const fs::path dir = u8(ENG_TEST_SHADER_LIB_DIR);
    const nlohmann::json summary = readJson(dir / "summary.json");
    const nlohmann::json base = readJson(u8(ENG_TEST_DATA_DIR) / "pbr_base_bindings_t3.json");
    std::map<std::string, eng::rhi::ShaderPack> packs;
    for (const char* target : eng::test::kShaderTargets) {
        auto p = eng::rhi::ShaderPack::open(dir / (std::string(target) + ".shaderpack"));
        REQUIRE_MESSAGE(p.has_value(), (p ? std::string() : p.error().message));
        packs.emplace(target, std::move(*p));
    }
    std::map<std::string, int> keys; // target -> pbr keys
    std::map<std::string, int> fullKeys; // target -> LAYER1_TRANS1 pixel stages (plan F6 Task 8)
    int baseKeys = 0;
    for (const auto& it : summary.at("items")) {
        const std::string shader = it.at("shader"), target = it.at("target"), key = it.at("key"), entry = it.at("entry");
        if (shader != "pbr" || !packs.count(target)) {
            continue;
        }
        CAPTURE(target);
        CAPTURE(key);
        CAPTURE(entry);
        const auto k = eng::renderer::parsePermutationKey(key, eng::renderer::kPbrAxes);
        REQUIRE(k.has_value());
        auto bytes = packs.at(target).entryBytes("pbr", entry, key);
        REQUIRE_MESSAGE(bytes.has_value(), (bytes ? std::string() : bytes.error().message));
        const auto* refl = reinterpret_cast<const char*>(bytes->reflection.data());
        const nlohmann::json j = nlohmann::json::parse(refl, refl + bytes->reflection.size());
        const nlohmann::json& resources = j.at("resources");
        const Counts c = countOf(resources);
        CAPTURE(c.samplers);
        CAPTURE(c.views);
        CAPTURE(c.cbuffers);
        CHECK(c.samplers <= 16);
        CHECK(c.views <= 128);
        CHECK(c.cbuffers <= 14);
        eng::renderer::MaterialKeyBits bits;
        bits.unlit = (k->groups & eng::renderer::FG_UNLIT) != 0;
        bits.layer = (k->groups & eng::renderer::FG_CLEARCOAT_SHEEN_SPEC) != 0;
        bits.transmission = (k->groups & eng::renderer::FG_TRANSMISSION_VOLUME) != 0;
        CHECK(c.samplers <= static_cast<int>(eng::renderer::pbrSamplerBudget(bits)));
        // Plan F11 Task 5: the texture budget is exact for the pixel stage of a lit T2 key. Every stage stays within the other
        // limits Vulkan 1.1 guarantees: 12 uniform buffers, 4 storage buffers.
        if (target == "spirv") {
            int textures = 0, storage = 0;
            for (const nlohmann::json& r : resources) {
                textures += r.at("kind") == "texture";
                storage += r.at("kind") == "storage_ro" || r.at("kind") == "storage_rw";
            }
            CHECK(c.cbuffers <= 12);
            CHECK(storage <= 4);
            if (entry == "PSMain" && !bits.unlit) {
                CHECK(textures == static_cast<int>(eng::renderer::pbrTextureBudget(bits)));
            }
        }
        // Plan F6 Task 8: with every group body filled, a LAYER1_TRANS1 pixel stage samples every declared sampler:
        // exactly the D3D11 maximum of 16 (dxbc T0 / T1 and spirv).
        if (entry == "PSMain" && bits.layer && bits.transmission) {
            CHECK(c.samplers == 16);
            ++fullKeys[target];
        }
        if (entry == "PSMain") {
            ++keys[target];
        }
        // dxil has no Task 3 record (plan F7): its base keys equal the spirv ones by construction (one T2 source).
        const bool instanced = (k->groups & eng::renderer::FG_INSTANCED) != 0; // plan F8 Task 7: no Task 3 key
        if (!bits.layer && !bits.transmission && !instanced && target != "dxil") {
            const std::string t3 = key.substr(0, key.size() - std::string("_LAYER0_TRANS0_INST0").size());
            REQUIRE(key.ends_with("_LAYER0_TRANS0_INST0"));
            // msl (plan F13 Task 8) has the spirv resources; only its argument indices are its own (scripts/check_metal.py).
            nlohmann::json want = base.at("targets").at(target == "msl" ? "spirv" : target).at(t3).at(entry);
            for (nlohmann::json& r : want) {
                // dxbc numbers its t registers in the order of space and index: the three light lists (plan F8 Task 8) and the
                // ambient occlusion (Task 10) of space 1 push the textures of space 2 back.
                if (target == "dxbc" && entry == "PSMain" && !bits.unlit && !key.starts_with("T0") && r.at("space") == 2 &&
                    r.at("kind") == "texture") {
                    const std::string reg = r.at("targetBinding").at("register");
                    r["targetBinding"]["register"] = "t" + std::to_string(std::stoi(reg.substr(1)) + 4);
                }
                if (target == "msl") {
                    r.erase("targetBinding");
                }
                if (r.at("name") == "Frame") {
                    CHECK(r.at("sizeBytes") == 176);
                    r["sizeBytes"] = 176 + 144 + 64; // plan F8 Task 1: the appended tail
                }
            }
            // Plan F8 Tasks 8 and 10: the light lists of the clusters and the ambient occlusion, on top of the Task 3 bindings.
            nlohmann::json before = nlohmann::json::array();
            int added = 0;
            for (const nlohmann::json& r : resources) {
                if (r.at("name").get<std::string>().starts_with("cluster") || r.at("name") == "ssaoTexture") {
                    CHECK(r.at("space") == 1);
                    ++added;
                } else {
                    before.push_back(r);
                    if (target == "msl") {
                        before.back().erase("targetBinding");
                    }
                }
            }
            CHECK(added == (entry == "PSMain" && !bits.unlit && !key.starts_with("T0") ? 4 : 0));
            CHECK_MESSAGE(before == want, "base key bindings moved:\n" << resources.dump(1) << "\nTask 3:\n"
                                                                            << want.dump(1));
            ++baseKeys;
        }
    }
    const std::string t2 = eng::test::kShaderTargets[0]; // spirv, on macOS msl
    CHECK(keys[t2] == 30); // plan F6 Task 4: 20 per tier; plan F8 Task 7: + 10 INST1 at T1 / T2
    CHECK(fullKeys[t2] == 6); // the four deform combinations, and the two without SKIN instanced
    if constexpr (eng::test::kD3DShaders) {
        CHECK(keys["dxbc"] == 50);     // T0 + T1 (spec K-A: <= 64)
        CHECK(fullKeys["dxbc"] == 10); // 4 at T0
        CHECK(keys["dxil"] == 30);     // plan F7 Task 5: D3D12, T2 only
        CHECK(fullKeys["dxil"] == 6);
    }
    CHECK(baseKeys == 2 * (8 + (eng::test::kD3DShaders ? 16 : 0))); // VSMain + PSMain of every Task 3 key: spirv, dxbc
    CHECK(eng::renderer::pbrSamplerBudget({}) == 8);
    CHECK(eng::renderer::pbrSamplerBudget({false, true, false}) == 13);
    CHECK(eng::renderer::pbrSamplerBudget({false, false, true}) == 13);
    CHECK(eng::renderer::pbrSamplerBudget({false, true, true}) == 16);
}

} // TEST_SUITE
