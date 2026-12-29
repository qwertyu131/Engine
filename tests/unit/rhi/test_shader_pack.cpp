// .shaderpack reader (plan F5 Task 4, Review Focus 1; spec 5.4). No GPU.
//
//   rhi_shader_pack_tests [doctest options]      (ctest unit.rhi.shader_pack; also in build/asan)
//
//   library      the packs the `shaders` build step wrote (scripts/pack_shaders.py): every loose (shader, entry, key) of
//                summary.json is found, blob and reflection byte-equal to the loose files, the parsed reflection equal
//                (only when the build has the shader library: ENG_TEST_SHADER_LIB_DIR; the ASan tree builds no shaders);
//   fixtures     tests/assets/f05/pack/tiny.shaderpack opens; every tests/assets/f05/bad/*.shaderpack gives Error{2}
//                with its reason (scripts/make_f05_assets.py documents each);
//   sweeps       every byte of the header + entry table flipped three ways, and every truncation length: Error{2} or a
//                valid pack, never a crash (ASan: no out-of-bounds read);
//   library use  ShaderLibrary::load prefers <dir>/<target>.shaderpack, reports a missing entry with the F2 prefix,
//                and never falls back to loose files when the pack is invalid.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "rhi/ShaderLibrary.h"
#include "rhi/ShaderPack.h"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "../common/HostShaders.h"

using namespace eng::rhi;
namespace fs = std::filesystem;

namespace {

fs::path u8(std::string_view s) {
    return fs::path(std::u8string(s.begin(), s.end()));
}

std::vector<std::byte> readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(in.good(), pathToUtf8(p));
    const std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<std::byte> out(s.size());
    std::memcpy(out.data(), s.data(), s.size());
    return out;
}

fs::path f05() {
    return u8(ENG_TEST_F05_ASSETS);
}

// A fresh temp directory per call (ShaderLibrary caches a pack per file).
fs::path tempDir(const char* tag) {
    static int n = 0;
    const fs::path d = fs::temp_directory_path() / u8("eng shader pack ç") / (std::string(tag) + std::to_string(++n));
    fs::remove_all(d);
    fs::create_directories(d);
    return d;
}

#if defined(ENG_TEST_SHADER_LIB_DIR)
bool sameBytes(std::span<const std::byte> a, const std::vector<std::byte>& b) {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
}
#endif

// Opens a pack and exercises it (find of every name the test knows); the sweeps only need "no crash, Error{2} or ok".
void exercise(const std::vector<std::byte>& bytes) {
    auto p = ShaderPack::fromBytes(bytes, "sweep");
    if (!p) {
        CHECK(p.error().exitCode == 2);
        CHECK(p.error().message.rfind("sweep: ", 0) == 0);
        return;
    }
    for (const char* entry : {"VSMain", "PSMain"}) {
        auto b = p->find("tiny", entry, "default");
        if (!b) {
            CHECK(b.error().exitCode == 2);
        }
    }
}

} // namespace

TEST_SUITE("rhi.shaderpack") {

#if defined(ENG_TEST_SHADER_LIB_DIR)
TEST_CASE("library: every loose (shader, entry, key) is in the build's packs, byte-equal") {
    const fs::path lib = u8(ENG_TEST_SHADER_LIB_DIR);
    std::ifstream in(lib / "summary.json", std::ios::binary);
    REQUIRE(in.good());
    const nlohmann::json summary = nlohmann::json::parse(in);
    std::map<std::string, size_t> perTarget;
    for (const char* target : eng::test::kShaderTargets) {
        auto pack = ShaderPack::open(lib / (std::string(target) + ".shaderpack"));
        REQUIRE_MESSAGE(pack.has_value(), (pack ? std::string() : pack.error().message));
        CHECK(pack->target() == target);
        size_t found = 0;
        const bool msl = target == std::string_view("msl"); // the list says pendingCi, and the blob is what Apple's compiler made
        for (const auto& it : summary.at("items")) {
            if (it.at("target") != target || it.at("status") != (msl ? "pendingCi" : "ok")) {
                continue;
            }
            const std::string shader = it.at("shader"), entry = it.at("entry"), key = it.at("key");
            CAPTURE(shader);
            CAPTURE(entry);
            CAPTURE(key);
            fs::path blobPath = lib / u8(it.at("output").get<std::string>());
            fs::path reflPath = blobPath;
            reflPath.replace_extension(".refl.json");
            if (msl) {
                blobPath.replace_extension(".metallib");
            }
            auto e = pack->entryBytes(shader, entry, key);
            REQUIRE_MESSAGE(e.has_value(), (e ? std::string() : e.error().message));
            CHECK(sameBytes(e->blob, readFile(blobPath)));
            CHECK(sameBytes(e->reflection, readFile(reflPath)));
            auto b = pack->find(shader, entry, key);
            REQUIRE_MESSAGE(b.has_value(), (b ? std::string() : b.error().message));
            const std::vector<std::byte> refl = readFile(reflPath);
            auto loose = parseShaderReflection(
                std::span(reinterpret_cast<const uint8_t*>(refl.data()), refl.size()), entry, "loose");
            REQUIRE(loose.has_value());
            CHECK(b->entry == entry);
            const bool backendOk = b->backend == (msl                             ? Backend::Metal
                                                  : std::string(target) == "spirv" ? Backend::Vulkan
                                                  : std::string(target) == "dxbc"  ? Backend::D3D11
                                                                                   : Backend::D3D12);
            CHECK(backendOk);
            const bool stageOk = b->stage == loose->stage;
            CHECK(stageOk);
            CHECK(b->reflection.target == loose->target);
            CHECK(b->reflection.shaderModel == loose->shaderModel);
            REQUIRE(b->reflection.resources.size() == loose->resources.size());
            for (size_t r = 0; r < loose->resources.size(); ++r) {
                CHECK(b->reflection.resources[r].name == loose->resources[r].name);
                CHECK(b->reflection.resources[r].sizeBytes == loose->resources[r].sizeBytes);
                CHECK(b->reflection.resources[r].binding == loose->resources[r].binding);
                CHECK(b->reflection.resources[r].registerSlot == loose->resources[r].registerSlot);
            }
            CHECK(b->reflection.vertexInputs.size() == loose->vertexInputs.size());
            ++found;
        }
        CHECK(found == pack->size());
        perTarget[target] = found;
    }
    CHECK(perTarget[eng::test::kShaderTargets[0]] > 0);
    if constexpr (eng::test::kD3DShaders) {
        CHECK(perTarget["dxbc"] > 0);
        CHECK(perTarget["dxil"] > 0);          // plan F7 Task 1
        CHECK(perTarget["dxil"] == perTarget["spirv"]); // the T2 keys of every shader, as spirv
    }
}
#endif

TEST_CASE("fixtures: tiny.shaderpack opens; a missing entry is \"not in pack\"") {
    auto p = ShaderPack::open(f05() / "pack" / "tiny.shaderpack");
    REQUIRE_MESSAGE(p.has_value(), (p ? std::string() : p.error().message));
    CHECK(p->target() == "spirv");
    CHECK(p->size() == 2);
    auto vs = p->find("tiny", "VSMain", "default");
    REQUIRE_MESSAGE(vs.has_value(), (vs ? std::string() : vs.error().message));
    const bool vertex = vs->stage == ShaderStage::Vertex;
    CHECK(vertex);
    const bool vulkan = vs->backend == Backend::Vulkan;
    CHECK(vulkan);
    CHECK(std::string(vs->code.begin(), vs->code.end()) == "VSBLOB01VSBLOB01");
    auto ps = p->find("tiny", "PSMain", "default");
    REQUIRE(ps.has_value());
    const bool fragment = ps->stage == ShaderStage::Fragment;
    CHECK(fragment);
    auto missing = p->find("tiny", "VSMain", "nokey");
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().exitCode == 2);
    CHECK(missing.error().message == "not in pack: tiny.VSMain nokey");
    auto none = ShaderPack::open(f05() / "pack" / "no_such.shaderpack");
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error().exitCode == 2);
}

TEST_CASE("Review Focus 1: every hostile pack fixture is Error{2} with its reason") {
    const std::map<std::string, std::string> want = {
        {"truncated_header.shaderpack", "truncated header"},
        {"truncated.shaderpack", "file size"},
        {"bad_magic.shaderpack", "bad magic"},
        {"bad_version.shaderpack", "unsupported version 2"},
        {"bad_target.shaderpack", "unknown target 7"},
        {"offset_past_end.shaderpack", "past the end"},
        {"size_past_end.shaderpack", "past the end"},
        {"overlap.shaderpack", "overlap"},
        {"count_2_31.shaderpack", "entry count 2147483648 > 4096"},
        {"name_unterminated.shaderpack", "not NUL-terminated"},
        {"name_too_long.shaderpack", "longer than 255 bytes"},
        {"duplicate.shaderpack", "duplicate entry"},
        {"checksum.shaderpack", "checksum mismatch"},
        {"reserved.shaderpack", "reserved"},
    };
    size_t seen = 0;
    for (const auto& de : fs::directory_iterator(f05() / "bad")) {
        if (de.path().extension() != ".shaderpack") {
            continue;
        }
        const std::string name = pathToUtf8(de.path().filename());
        CAPTURE(name);
        REQUIRE(want.count(name) == 1);
        auto p = ShaderPack::open(de.path());
        REQUIRE_FALSE(p.has_value());
        CHECK(p.error().exitCode == 2);
        CHECK(p.error().message.rfind(pathToUtf8(de.path()) + ": ", 0) == 0);
        CHECK(p.error().message.find(want.at(name)) != std::string::npos);
        ++seen;
    }
    CHECK(seen == want.size());
}

TEST_CASE("the pack ids of the web targets and of msl open (plans F10 Task 2, F13 Task 4)") {
    const std::vector<std::byte> base = readFile(f05() / "pack" / "tiny.shaderpack");
    struct Want {
        uint8_t id;
        const char* target;
        Backend backend;
    };
    for (const Want& w : {Want{3, "wgsl", Backend::WebGPU}, Want{4, "glsl-es300", Backend::GLES},
                          Want{5, "glsl-es320", Backend::GLES}, Want{6, "msl", Backend::Metal}}) {
        CAPTURE(w.target);
        std::vector<std::byte> b = base;
        b[16] = std::byte(w.id); // the header's target field
        auto p = ShaderPack::fromBytes(b, "web");
        REQUIRE_MESSAGE(p.has_value(), (p ? std::string() : p.error().message));
        CHECK(p->target() == w.target);
        auto blob = p->find("tiny", "VSMain", "default");
        REQUIRE(blob.has_value());
        const bool backendOk = blob->backend == w.backend;
        CHECK(backendOk);
    }
    std::vector<std::byte> next = base;
    next[16] = std::byte(7);
    auto p = ShaderPack::fromBytes(next, "next");
    REQUIRE_FALSE(p.has_value());
    CHECK(p.error().message ==
          "next: unknown target 7 (0 spirv, 1 dxbc, 2 dxil, 3 wgsl, 4 glsl-es300, 5 glsl-es320, 6 msl)");
}

TEST_CASE("sweep: byte flips over the header + entry table, and every truncation, never crash") {
    const std::vector<std::byte> base = readFile(f05() / "pack" / "tiny.shaderpack");
    REQUIRE(base.size() > 128);
    const size_t table = 32 + 48 * 2;
    size_t cases = 0;
    for (size_t i = 0; i < table; ++i) {
        for (const unsigned x : {0x01u, 0x80u, 0xFFu}) {
            std::vector<std::byte> b = base;
            b[i] ^= std::byte(x);
            exercise(b);
            ++cases;
        }
    }
    for (size_t n = 0; n < base.size(); ++n) {
        exercise(std::vector<std::byte>(base.begin(), base.begin() + std::ptrdiff_t(n)));
        ++cases;
    }
    CHECK(cases == table * 3 + base.size());
    exercise(base);
    CHECK(ShaderPack::fromBytes(base, "ok").has_value());
}

TEST_CASE("ShaderLibrary::load: prefers <dir>/<target>.shaderpack; missing entry and invalid pack are Error{2}") {
    {
        const fs::path d = tempDir("ok");
        fs::copy_file(f05() / "pack" / "tiny.shaderpack", d / "spirv.shaderpack");
        auto b = ShaderLibrary::load(d, "tiny", "VSMain", Backend::Vulkan, "default");
        REQUIRE_MESSAGE(b.has_value(), (b ? std::string() : b.error().message));
        CHECK(std::string(b->code.begin(), b->code.end()) == "VSBLOB01VSBLOB01");
        auto missing = ShaderLibrary::load(d, "tiny", "VSMain", Backend::Vulkan, "T9");
        REQUIRE_FALSE(missing.has_value());
        CHECK(missing.error().exitCode == 2);
        CHECK(missing.error().message == "shader not found: " + pathToUtf8(d / "spirv.shaderpack") + ": tiny.VSMain T9");
        // D3D11 reads dxbc.shaderpack: absent here, so the loose path (and its F2 message).
        auto loose = ShaderLibrary::load(d, "tiny", "VSMain", Backend::D3D11, "default");
        REQUIRE_FALSE(loose.has_value());
        CHECK(loose.error().message.rfind("shader not found: ", 0) == 0);
        CHECK(loose.error().message.find(".shaderpack") == std::string::npos);
    }
    {
        // An invalid pack next to valid loose files: the pack's error, no fallback.
        const fs::path d = tempDir("bad");
        fs::copy_file(f05() / "bad" / "checksum.shaderpack", d / "spirv.shaderpack");
        const fs::path blob = ShaderLibrary::blobPath(d, "tiny", "VSMain", Backend::Vulkan, "default");
        fs::create_directories(blob.parent_path());
        std::ofstream(blob, std::ios::binary) << "LOOSEBLOB";
        fs::path refl = blob;
        refl.replace_extension(".refl.json");
        std::ofstream(refl, std::ios::binary)
            << R"({"stage": "vs", "entry": "VSMain", "target": "spirv", "resources": [], "vertexInputs": []})";
        auto b = ShaderLibrary::load(d, "tiny", "VSMain", Backend::Vulkan, "default");
        REQUIRE_FALSE(b.has_value());
        CHECK(b.error().exitCode == 2);
        CHECK(b.error().message.find("checksum mismatch") != std::string::npos);
        fs::remove(d / "spirv.shaderpack");
        auto l = ShaderLibrary::load(d, "tiny", "VSMain", Backend::Vulkan, "default"); // no pack: loose files
        REQUIRE_MESSAGE(l.has_value(), (l ? std::string() : l.error().message));
        CHECK(std::string(l->code.begin(), l->code.end()) == "LOOSEBLOB");
    }
}

TEST_CASE("ShaderLibrary::load: an msl pack is for Metal; under the name of another target it is Error{2} (plan F13 Task 4)") {
    std::vector<std::byte> bytes = readFile(f05() / "pack" / "tiny.shaderpack");
    bytes[16] = std::byte(6);
    const fs::path d = tempDir("msl");
    for (const char* file : {"msl.shaderpack", "spirv.shaderpack"}) {
        std::ofstream(d / file, std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    }
    auto metal = ShaderLibrary::load(d, "tiny", "VSMain", Backend::Metal, "default");
    REQUIRE_MESSAGE(metal.has_value(), (metal ? std::string() : metal.error().message));
    const bool isMetal = metal->backend == Backend::Metal;
    CHECK(isMetal);
    CHECK(std::string(metal->code.begin(), metal->code.end()) == "VSBLOB01VSBLOB01");
    auto vulkan = ShaderLibrary::load(d, "tiny", "VSMain", Backend::Vulkan, "default");
    REQUIRE_FALSE(vulkan.has_value());
    CHECK(vulkan.error().exitCode == 2);
    CHECK(vulkan.error().message == pathToUtf8(d / "spirv.shaderpack") + ": holds the target msl, the vulkan backend needs spirv");
}

} // TEST_SUITE
