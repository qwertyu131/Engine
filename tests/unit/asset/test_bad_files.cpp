// Malformed / hostile files (plan F3 Task 2, Review Focus 1): every fixture of tests/assets/f03/bad/expected.json
// (written by scripts/make_f03_assets.py) gives exit 2 with its message substring, never a crash, hang or
// out-of-bounds read. The same binary runs in the ASan build (ENG_ASAN=ON, MSVC /fsanitize=address; ctest
// unit.asset.bad in build/asan): an out-of-bounds access there aborts the run instead of passing.
#include "AssetTestEnv.h"

#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
// windows.h first: psapi.h needs its types.
#include <psapi.h>
#else
#include <ctime>
#include <unistd.h>
#endif

using namespace eng::asset;
using namespace eng::asset::test;
using eng::Result;

namespace {

// CPU seconds used by this process so far (user + kernel, every thread). Unlike the wall clock it does not grow while
// the process waits for a core, so the ratio below holds under `ctest -j 8` next to CPU-heavy tests (review of
// f04.t02: a wall-clock ratio of 9.05 / 7.0 s failed there once).
double processCpuSeconds() {
#if defined(_WIN32)
    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    const auto ticks = [](FILETIME f) { return (ULONGLONG(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
    return double(ticks(kernel) + ticks(user)) * 1e-7;
#else
    timespec ts{};
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return double(ts.tv_sec) + double(ts.tv_nsec) * 1e-9;
#endif
}

} // namespace

TEST_SUITE("asset.bad") {

// First case of the file (doctest runs a file's cases in line order): PeakPagefileUsage only grows, so a case that
// loaded the same fixtures earlier in the process (the expected.json case below) would hide a regression here.
TEST_CASE("KTX2 files with a lying level index are refused before libktx allocates what they declare") {
    // The ktx2_* fixtures of bad/ declare up to 2^62 bytes in a file of under 1.5 KB, and limits/ktx2_over_budget.gltf
    // a 46336 x 46336 image whose 2 GiB inflated level 0 is consistent with its header. Loading all of them must not
    // raise the process's peak committed memory (Windows: PROCESS_MEMORY_COUNTERS::PeakPagefileUsage) by more than
    // 256 MiB: a loader that hands the file to libktx first commits the declared 2 / 8 / 64 GiB (Release), touches it
    // (Debug) or aborts with allocation-size-too-big (ASan). The bad/ files give exit 2, the over-budget file loads
    // with the decode-budget warning and its image undecoded. Other platforms: the outcomes only, the peak is not
    // measured.
    const std::filesystem::path dir = f03Dir() / "bad";
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string name = toUtf8(e.path().filename());
        if (name.starts_with("ktx2_") && name != "ktx2_truncated.gltf") {
            files.push_back(e.path());
        }
    }
    REQUIRE(files.size() >= 10);
#if defined(_WIN32)
    const auto peak = [] {
        PROCESS_MEMORY_COUNTERS pmc{};
        pmc.cb = sizeof(pmc);
        REQUIRE(GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)));
        return uint64_t(pmc.PeakPagefileUsage);
    };
    const uint64_t before = peak();
#endif
    for (const auto& p : files) {
        CAPTURE(toUtf8(p.filename()));
        const Result<ModelData> r = loadGltf(p, LoadOptions{}, nullptr);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
    }
    {
        std::vector<Diagnostic> diags;
        const Result<ModelData> r = loadGltf(f03Dir() / "limits" / "ktx2_over_budget.gltf", LoadOptions{}, &diags);
        CHECK_MESSAGE(r.has_value(), (r ? std::string() : r.error().message)); // CHECK: the peak below still runs
        if (r) {
            REQUIRE(r->images.size() == 1);
            CHECK_FALSE(r->images[0].decoded);
            CHECK_FALSE(r->images[0].ktx2);
        }
        bool warned = false;
        for (const Diagnostic& d : diags) {
            warned = warned || (d.level == Diagnostic::Warning &&
                                d.message.find("46336x46336 exceeds the decode budget") != std::string::npos);
        }
        CHECK(warned);
    }
#if defined(_WIN32)
    const uint64_t grown = peak() - before;
    MESSAGE("peak committed memory grew by " << (grown >> 20) << " MiB over " << files.size() + 1 << " KTX2 fixtures");
    CHECK(grown < (uint64_t{256} << 20));
#endif
}

TEST_CASE("every bad/ fixture: exit 2 with its message, no diagnostics claim success") {
    const std::filesystem::path dir = f03Dir() / "bad";
    std::ifstream in(dir / "expected.json", std::ios::binary);
    REQUIRE_MESSAGE(in.good(), "missing " << toUtf8(dir / "expected.json") << " (run python scripts/make_f03_assets.py)");
    const nlohmann::json manifest = nlohmann::json::parse(in);
    const auto& fixtures = manifest.at("fixtures");
    REQUIRE(fixtures.size() >= 6);
    std::set<std::string> listed;
    for (const auto& f : fixtures) {
        const std::string file = f.at("file").get<std::string>();
        const std::string message = f.at("message").get<std::string>();
        CAPTURE(file);
        listed.insert(file);
        std::vector<Diagnostic> diags;
        const Result<ModelData> r = loadGltf(dir / u8path(file), LoadOptions{}, &diags);
        REQUIRE_FALSE_MESSAGE(r.has_value(), "loaded although it is malformed");
        CAPTURE(r.error().message);
        CHECK(r.error().exitCode == 2);
        CHECK(r.error().message.find(message) != std::string::npos);
    }
    // Every file in bad/ is listed (a new fixture without an expectation would never be checked).
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string name = toUtf8(e.path().filename());
        if (name != "expected.json") {
            CHECK_MESSAGE(listed.count(name) == 1, name << " is not in expected.json");
        }
    }
    // Review Focus 1 list (plan F3): each kind has a fixture.
    for (const char* kind : {"truncated.glb", "accessor_out_of_range.gltf", "index_out_of_range.gltf", "bad_base64.gltf",
                             "bad_image.gltf", "accessor_count_2pow31.gltf"}) {
        CHECK_MESSAGE(listed.count(kind) == 1, kind);
    }
}

TEST_CASE("a long parent chain loads in linear time (no quadratic cycle check)") {
    // Chains of 50000 and 100000 nodes generated here (not committed): node i has child i + 1, the triangle hangs off
    // the last node. Doubling the chain must not quadruple the load time (a per-node walk up the chain would); the
    // ratio is checked instead of an absolute time so Debug, Release and ASan builds use the same bound. The time is
    // process CPU time, the best of 3 loads per size (cache and frequency noise), and ctest runs unit.asset.bad
    // RUN_SERIAL (tests/unit/CMakeLists.txt), so other tests cannot share its cores.
    std::ifstream in(f03Dir() / "missing" / "no_material.gltf", std::ios::binary);
    const nlohmann::json base = nlohmann::json::parse(in);
    const auto loadChain = [&](size_t count) {
        std::string nodes;
        nodes.reserve(count * 20);
        for (size_t i = 0; i < count; ++i) {
            nodes += i + 1 < count ? "{\"children\":[" + std::to_string(i + 1) + "]}," : std::string("{\"mesh\":0}");
        }
        nlohmann::json doc = base;
        doc["nodes"] = nlohmann::json::parse("[" + nodes + "]");
        const std::filesystem::path tmp = std::filesystem::temp_directory_path() / u8path("eng_f03_chain ğ.gltf");
        std::ofstream(tmp, std::ios::binary) << doc.dump();
        double best = 0.0;
        for (int run = 0; run < 3; ++run) {
            const double t0 = processCpuSeconds();
            const Result<ModelData> r = loadGltf(tmp, LoadOptions{}, nullptr);
            const double s = processCpuSeconds() - t0;
            REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
            CHECK(r->nodes.size() == count);
            CHECK(r->nodes.back().parent == static_cast<int>(count - 2));
            best = run == 0 ? s : std::min(best, s);
        }
        std::filesystem::remove(tmp);
        MESSAGE(count << "-node chain: best of 3 " << best << " CPU s");
        return best;
    };
    const double t1 = loadChain(50000);
    const double t2 = loadChain(100000);
    CHECK(t2 < 3.0 * t1 + 0.05);
}

TEST_CASE("a nonexistent path and a directory: exit 2") {
    const Result<ModelData> none = loadGltf(f03Dir() / "bad" / "no such file.gltf", LoadOptions{}, nullptr);
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error().exitCode == 2);
    const Result<ModelData> dir = loadGltf(f03Dir() / "bad", LoadOptions{}, nullptr);
    REQUIRE_FALSE(dir.has_value());
    CHECK(dir.error().exitCode == 2);
}

TEST_CASE("every truncation of a valid .glb: exit 2 or a complete model, never a crash") {
    // Box.glb cut at every 7th byte: the loader must reject each prefix cleanly (the ASan build checks the reads).
    const std::filesystem::path src = sampleFile("Box", "glTF-Binary");
    std::ifstream in(src, std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    REQUIRE(bytes.size() > 100);
    const std::filesystem::path tmp = std::filesystem::temp_directory_path() / u8path("eng_f03_trunc ç.glb");
    size_t rejected = 0;
    for (size_t n = 0; n < bytes.size(); n += 7) {
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out.write(bytes.data(), static_cast<std::streamsize>(n));
        }
        const Result<ModelData> r = loadGltf(tmp, LoadOptions{}, nullptr);
        if (!r) {
            CHECK(r.error().exitCode == 2);
            ++rejected;
        }
    }
    std::filesystem::remove(tmp);
    CHECK(rejected == (bytes.size() + 6) / 7); // every proper prefix is malformed
}

// --- plan F4 Task 2: hostile animation / skin data (Review Focus 1), tests/assets/f04 (scripts/make_f04_assets.py) ---

TEST_CASE("every f04 bad/ fixture: exit 2 with its message; each is a glTF-Validator error") {
    const std::filesystem::path dir = f04Dir() / "bad";
    std::ifstream in(dir / "expected.json", std::ios::binary);
    REQUIRE_MESSAGE(in.good(), "missing " << toUtf8(dir / "expected.json") << " (run python scripts/make_f04_assets.py)");
    const nlohmann::json manifest = nlohmann::json::parse(in);
    const auto& fixtures = manifest.at("fixtures");
    std::set<std::string> listed;
    for (const auto& f : fixtures) {
        const std::string file = f.at("file").get<std::string>();
        const std::string message = f.at("message").get<std::string>();
        CAPTURE(file);
        CHECK_FALSE(f.at("validator").get<std::string>().empty()); // the validator's error code, recorded
        listed.insert(file);
        std::vector<Diagnostic> diags;
        const Result<ModelData> r = loadGltf(dir / u8path(file), LoadOptions{}, &diags);
        REQUIRE_FALSE_MESSAGE(r.has_value(), "loaded although it is malformed");
        CAPTURE(r.error().message);
        CHECK(r.error().exitCode == 2);
        CHECK(r.error().message.find(message) != std::string::npos);
    }
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string name = toUtf8(e.path().filename());
        if (name != "expected.json") {
            CHECK_MESSAGE(listed.count(name) == 1, name << " is not in expected.json");
        }
    }
    // the Review Focus 1 list of plan F4 has a fixture each
    for (const char* kind : {"anim_output_count.gltf", "anim_output_count_cubic.gltf", "anim_output_count_weights.gltf",
                             "anim_input_not_increasing.gltf", "anim_input_negative.gltf", "anim_input_nan.gltf",
                             "anim_output_inf.gltf", "anim_rotation_vec3.gltf", "anim_count_2e31.gltf",
                             "skin_joints_oob.gltf", "anim_input_not_scalar.gltf", "anim_input_not_float.gltf",
                             "anim_scale_byte.gltf", "anim_rotation_short_not_normalized.gltf"}) {
        CHECK_MESSAGE(listed.count(kind) == 1, kind);
    }
}

// --- plan F6 Task 2: hostile material-extension data (Review Focus 1), tests/assets/f06 (scripts/make_f06_assets.py) --

TEST_CASE("every f06 bad/ fixture: exit 2 with its message (a validator error) or a warning (no validator error)") {
    const std::filesystem::path dir = f06Dir() / "bad";
    std::ifstream in(dir / "expected.json", std::ios::binary);
    REQUIRE_MESSAGE(in.good(), "missing " << toUtf8(dir / "expected.json") << " (run python scripts/make_f06_assets.py)");
    const nlohmann::json manifest = nlohmann::json::parse(in);
    std::set<std::string> listed;
    for (const auto& f : manifest.at("fixtures")) {
        const std::string file = f.at("file").get<std::string>();
        CAPTURE(file);
        CHECK_FALSE(f.at("validator").get<std::string>().empty()); // the validator's verdict, recorded
        listed.insert(file);
        std::vector<Diagnostic> diags;
        const Result<ModelData> r = loadGltf(dir / u8path(file), LoadOptions{}, &diags);
        if (f.contains("exit")) {
            REQUIRE_FALSE_MESSAGE(r.has_value(), "loaded although the validator rejects it");
            CAPTURE(r.error().message);
            CHECK(r.error().exitCode == 2);
            CHECK(r.error().message.find(f.at("message").get<std::string>()) != std::string::npos);
        } else {
            REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
            const std::string text = f.at("warning").get<std::string>();
            const bool warned = std::any_of(diags.begin(), diags.end(), [&](const Diagnostic& d) {
                return d.level == Diagnostic::Warning && d.message.find(text) != std::string::npos;
            });
            std::string all;
            for (const Diagnostic& d : diags) {
                all += d.message + "\n";
            }
            CHECK_MESSAGE(warned, all);
            // the safe values: every factor finite and in range, every transform finite
            for (const Material& m : r->materials) {
                if (m.retroreflection) {
                    CHECK(m.retroreflection->retroreflectionFactor >= 0.0f);
                    CHECK(m.retroreflection->retroreflectionFactor <= 1.0f);
                }
                for (const TextureRef* t : {&m.baseColor, &m.metallicRoughness, &m.normal, &m.occlusion, &m.emissive}) {
                    CHECK(std::isfinite(t->transform.rotation));
                    CHECK(std::abs(t->transform.rotation) <= 4.0f);
                }
            }
            for (const Node& n : r->nodes) {
                CHECK(n.instances.size() <= 2); // instancing_count_mismatch: min(3, 2)
                CHECK(n.visible);               // visible_not_bool: the schema default true
            }
        }
    }
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string name = toUtf8(e.path().filename());
        if (name != "expected.json") {
            CHECK_MESSAGE(listed.count(name) == 1, name << " is not in expected.json");
        }
    }
    // the Review Focus 1 list of plan F6 has a fixture each
    for (const char* kind : {"clearcoat_factor_negative.gltf", "clearcoat_factor_overflow.gltf", "ior_between_0_and_1.gltf",
                             "iridescence_thickness_min_gt_max.gltf", "attenuation_distance_zero.gltf",
                             "texture_index_out_of_range.gltf", "texcoord_7.gltf", "transform_scale_zero.gltf",
                             "transform_scale_overflow.gltf", "transform_rotation_huge.gltf",
                             "variants_missing_material.gltf", "variants_index_out_of_range.gltf", "variants_twice.gltf",
                             "visible_not_bool.gltf", "instancing_count_mismatch.gltf"}) {
        CHECK_MESSAGE(listed.count(kind) == 1, kind);
    }
}

TEST_CASE("a skin without inverseBindMatrices loads with identity matrices") {
    std::vector<Diagnostic> diags;
    const Result<ModelData> r = loadGltf(f04Dir() / "skin_no_ibm.gltf", LoadOptions{}, &diags);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    REQUIRE(r->skins.size() == 1);
    REQUIRE(r->skins[0].inverseBindMatrices.size() == 2);
    const Mat4 identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    CHECK(r->skins[0].inverseBindMatrices[0] == identity);
    CHECK(r->skins[0].inverseBindMatrices[1] == identity);
    CHECK(r->nodes[0].skin == 0);
}

// Review Focus 1 (no hang on hostile data), f04.t02 review round 3: the per-node JOINTS check must not rescan the
// mesh. The case compares process CPU time (best of 3, unit.asset.bad runs RUN_SERIAL) of two generated files that
// differ only in the number of nodes sharing the mesh, so Debug, Release and ASan use the same bound.
namespace {

// Writes <stem>.gltf + <stem>.bin into the temp directory and returns the .gltf path.
std::filesystem::path writeGenerated(const std::string& stem, nlohmann::json doc, const std::string& bin) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path();
    doc["buffers"] = nlohmann::json::array({{{"byteLength", bin.size()}, {"uri", stem + ".bin"}}});
    std::ofstream(dir / u8path(stem + ".bin"), std::ios::binary) << bin;
    std::ofstream(dir / u8path(stem + ".gltf"), std::ios::binary) << doc.dump();
    return dir / u8path(stem + ".gltf");
}

// Removes <stem>.gltf + <stem>.bin when it goes out of scope, also when a REQUIRE throws first.
struct GeneratedFile {
    std::filesystem::path gltf;
    explicit GeneratedFile(std::filesystem::path p) : gltf(std::move(p)) {}
    GeneratedFile(const GeneratedFile&) = delete;
    GeneratedFile& operator=(const GeneratedFile&) = delete;
    ~GeneratedFile() {
        std::filesystem::path bin = gltf;
        bin.replace_extension(".bin");
        std::error_code ec;
        std::filesystem::remove(gltf, ec);
        std::filesystem::remove(bin, ec);
    }
};

// The process id in the name: the win-msvc and ASan unit.asset.bad runs may overlap.
std::string generatedStem(const char* name) {
#if defined(_WIN32)
    const unsigned long pid = GetCurrentProcessId();
#else
    const unsigned long pid = static_cast<unsigned long>(getpid());
#endif
    return std::string(name) + "_" + std::to_string(pid);
}

} // namespace

// Plan F6 Task 2 review (Review Focus 1, F3 parity rule): the pinned validator reports no error for a non-boolean
// KHR_node_visibility `visible`, so the file loads with a warning and the schema default true for that node; a valid
// boolean on another node of the same file is kept.
TEST_CASE("KHR_node_visibility: a non-boolean visible warns and stays visible; a boolean on another node is kept") {
    const nlohmann::json doc = {
        {"asset", {{"version", "2.0"}}},
        {"extensionsUsed", {"KHR_node_visibility"}},
        {"nodes", nlohmann::json::array({{{"extensions", {{"KHR_node_visibility", {{"visible", "no"}}}}}},
                                         {{"extensions", {{"KHR_node_visibility", {{"visible", false}}}}}},
                                         {{"extensions", {{"KHR_node_visibility", {{"visible", nullptr}}}}}},
                                         nlohmann::json::object()})},
        {"scenes", {{{"nodes", {0, 1, 2, 3}}}}},
        {"scene", 0}};
    const GeneratedFile file(writeGenerated(generatedStem("f06_visible_mixed"), doc, std::string(4, '\0')));
    std::vector<Diagnostic> diags;
    const Result<ModelData> r = loadGltf(file.gltf, LoadOptions{}, &diags);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    REQUIRE(r->nodes.size() == 4);
    CHECK(r->nodes[0].visible);
    CHECK_FALSE(r->nodes[1].visible);
    CHECK(r->nodes[2].visible);
    CHECK(r->nodes[3].visible);
    int warnings = 0;
    for (const Diagnostic& d : diags) {
        warnings += d.level == Diagnostic::Warning && d.message.find("KHR_node_visibility visible is not a boolean") !=
                                                          std::string::npos;
    }
    CHECK(warnings == 2); // nodes 0 and 2
}

// Plan F6 Task 3: a .glb whose KHR_node_visibility is required and one `visible` is not a boolean. fastgltf parses a
// copy with that value replaced by true (a rebuilt JSON chunk in front of the original BIN chunk): it loads with the
// warning, its BIN data intact.
TEST_CASE("KHR_node_visibility: a required extension with a non-boolean visible in a .glb loads with the warning") {
    const std::filesystem::path src = sampleFile("CubeVisibility", "glTF");
    nlohmann::json doc = nlohmann::json::parse(std::ifstream(src, std::ios::binary));
    std::ifstream binIn(src.parent_path() / "CubeVisibility0.bin", std::ios::binary);
    std::string bin((std::istreambuf_iterator<char>(binIn)), std::istreambuf_iterator<char>());
    REQUIRE(!bin.empty());
    doc["buffers"][0].erase("uri");
    doc["nodes"][5]["extensions"]["KHR_node_visibility"]["visible"] = 7;
    std::string json = doc.dump();
    while (json.size() % 4) {
        json.push_back(' ');
    }
    while (bin.size() % 4) {
        bin.push_back('\0');
    }
    std::string glb;
    const auto put = [&](uint32_t v) { glb.append(reinterpret_cast<const char*>(&v), 4); };
    glb += "glTF";
    put(2);
    put(static_cast<uint32_t>(12 + 8 + json.size() + 8 + bin.size()));
    put(static_cast<uint32_t>(json.size()));
    put(0x4E4F534Au);
    glb += json;
    put(static_cast<uint32_t>(bin.size()));
    put(0x004E4942u);
    glb += bin;
    const std::filesystem::path file = std::filesystem::temp_directory_path() / u8path("eng_f06t3_visible ç.glb");
    {
        std::ofstream out(file, std::ios::binary);
        out.write(glb.data(), static_cast<std::streamsize>(glb.size()));
    }
    std::vector<Diagnostic> diags;
    const Result<ModelData> r = loadGltf(file, LoadOptions{}, &diags);
    std::error_code ec;
    std::filesystem::remove(file, ec);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    REQUIRE(r->nodes.size() == 6);
    CHECK_FALSE(r->nodes[1].visible);
    CHECK(r->nodes[5].visible);
    REQUIRE(r->meshes.size() == 3);
    CHECK(r->meshes[0].primitives.at(0).vertexCount > 0);
    CHECK(std::any_of(diags.begin(), diags.end(), [](const Diagnostic& d) {
        return d.level == Diagnostic::Warning && d.message.find("node 5: KHR_node_visibility visible is not a boolean") !=
                                                     std::string::npos;
    }));
}

namespace {

double bestCpuLoad(const std::filesystem::path& file, const std::function<void(const ModelData&)>& check) {
    double best = 0.0;
    for (int run = 0; run < 3; ++run) {
        const double t0 = processCpuSeconds();
        const Result<ModelData> r = loadGltf(file, LoadOptions{}, nullptr);
        const double s = processCpuSeconds() - t0;
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        check(*r);
        best = run == 0 ? s : std::min(best, s);
    }
    return best;
}

template <class T> void appendPod(std::string& bin, const T& v) {
    bin.append(reinterpret_cast<const char*>(&v), sizeof(T));
}

} // namespace

TEST_CASE("many nodes sharing one large skinned mesh: the JOINTS check is linear (one scan per mesh)") {
    // One mesh of 199998 non-indexed vertices (POSITION, JOINTS_0 = 0 as UNSIGNED_BYTE, WEIGHTS_0 = (1, 0, 0, 0)), a
    // one-joint skin (node 0). File A: 1 skinned node uses the mesh; file B: 2000 skinned nodes use it. A per-node scan
    // of the mesh's JOINTS (2000 x 199998 values) takes seconds in Debug; one scan per mesh leaves B ~ A.
    constexpr uint32_t verts = 199998;
    std::string bin;
    bin.reserve(size_t(verts) * (12 + 4 + 16));
    for (uint32_t v = 0; v < verts; ++v) {
        const float p[3] = {float(v % 3 == 1), float(v % 3 == 2), 0.0f};
        for (const float f : p) {
            appendPod(bin, f);
        }
    }
    const size_t jointsOff = bin.size();
    bin.append(size_t(verts) * 4, '\0');
    const size_t weightsOff = bin.size();
    for (uint32_t v = 0; v < verts; ++v) {
        for (const float f : {1.0f, 0.0f, 0.0f, 0.0f}) {
            appendPod(bin, f);
        }
    }
    const auto makeDoc = [&](size_t skinnedNodes) {
        nlohmann::json doc;
        doc["asset"] = {{"version", "2.0"}};
        doc["bufferViews"] = nlohmann::json::array({
            {{"buffer", 0}, {"byteOffset", 0}, {"byteLength", jointsOff}, {"target", 34962}},
            {{"buffer", 0}, {"byteOffset", jointsOff}, {"byteLength", weightsOff - jointsOff}, {"target", 34962}},
            {{"buffer", 0}, {"byteOffset", weightsOff}, {"byteLength", bin.size() - weightsOff}, {"target", 34962}}});
        doc["accessors"] = nlohmann::json::array({
            {{"bufferView", 0}, {"componentType", 5126}, {"count", verts}, {"type", "VEC3"},
             {"min", {0.0, 0.0, 0.0}}, {"max", {1.0, 1.0, 0.0}}},
            {{"bufferView", 1}, {"componentType", 5121}, {"count", verts}, {"type", "VEC4"}},
            {{"bufferView", 2}, {"componentType", 5126}, {"count", verts}, {"type", "VEC4"}}});
        doc["meshes"] = nlohmann::json::array(
            {{{"primitives", nlohmann::json::array({{{"attributes", {{"POSITION", 0}, {"JOINTS_0", 1}, {"WEIGHTS_0", 2}}}}})}}});
        doc["skins"] = nlohmann::json::array({{{"joints", {0}}}});
        nlohmann::json nodes = nlohmann::json::array({{{"name", "joint"}}});
        nlohmann::json roots = nlohmann::json::array({0});
        for (size_t n = 0; n < skinnedNodes; ++n) {
            nodes.push_back({{"mesh", 0}, {"skin", 0}});
            roots.push_back(n + 1);
        }
        doc["nodes"] = nodes;
        doc["scenes"] = nlohmann::json::array({{{"nodes", roots}}});
        doc["scene"] = 0;
        return doc;
    };
    const GeneratedFile a{writeGenerated(generatedStem("eng_f04_joints_1"), makeDoc(1), bin)};
    const GeneratedFile b{writeGenerated(generatedStem("eng_f04_joints_2000"), makeDoc(2000), bin)};
    const double t1 = bestCpuLoad(a.gltf, [](const ModelData& m) { CHECK(m.nodes.size() == 2); });
    const double t2 = bestCpuLoad(b.gltf, [](const ModelData& m) {
        CHECK(m.nodes.size() == 2001);
        CHECK(m.nodes.back().skin == 0);
    });
    MESSAGE("1 skinned node: best of 3 " << t1 << " CPU s; 2000 skinned nodes: " << t2 << " CPU s");
    CHECK(t2 < 3.0 * t1 + 0.05);
}

TEST_CASE("a rotation output stored as normalized SHORT VEC4 loads, decoded to float (glTF 2.0 section 3.11)") {
    // scripts/make_f04_assets.py ROTATION_SHORT: (0, 0, 0, 32767), (0, 0, -32768, 0), (23170, 0, 0, 23170); the
    // normalized SHORT decode is max(v / 32767, -1). bad/anim_rotation_short_not_normalized.gltf (the same data, not
    // normalized) gives exit 2 (the expected.json case above).
    const Result<ModelData> r = loadGltf(f04Dir() / "anim_rotation_short.gltf", LoadOptions{}, nullptr);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    REQUIRE(r->animations.size() == 1);
    REQUIRE(r->animations[0].channels.size() == 1);
    CHECK(r->animations[0].channels[0].path == AnimationChannel::Path::Rotation);
    const AnimationSampler& s = r->animations[0].samplers.at(0);
    CHECK(s.outputComponents == 4);
    REQUIRE(s.output.size() == 12);
    const float h = 23170.0f / 32767.0f;
    const float want[12] = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, -1.0f, 0.0f, h, 0.0f, 0.0f, h};
    for (size_t i = 0; i < 12; ++i) {
        CHECK_MESSAGE(s.output[i] == doctest::Approx(want[i]).epsilon(1e-6), i);
    }
}

TEST_CASE("r.Asset caps: a sampler over maxAnimationKeys is dropped with its channel, with a warning") {
    LoadOptions o;
    o.maxAnimationKeys = 4;
    std::vector<Diagnostic> diags;
    const Result<ModelData> r = loadGltf(f04Dir() / "anim_keys_over_cap.gltf", o, &diags);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    REQUIRE(r->animations.size() == 1);
    // sampler 0 (5 keys) is dropped with its translation channel; the 2-key scale channel stays
    REQUIRE(r->animations[0].channels.size() == 1);
    CHECK(r->animations[0].channels[0].path == AnimationChannel::Path::Scale);
    CHECK(r->animations[0].samplers[0].input.empty());
    CHECK(r->animations[0].samplers[1].input.size() == 2);
    bool warned = false;
    for (const Diagnostic& d : diags) {
        warned = warned || (d.level == Diagnostic::Warning && d.message.find("r.Asset.MaxAnimationKeys") != std::string::npos);
    }
    CHECK(warned);
    // under the default cap both channels load
    const Result<ModelData> all = loadGltf(f04Dir() / "anim_keys_over_cap.gltf", LoadOptions{}, nullptr);
    REQUIRE(all.has_value());
    CHECK(all->animations[0].channels.size() == 2);
}

TEST_CASE("r.Asset caps: a skin over maxJoints is ignored (unskinned), morph targets over maxMorphTargets truncated") {
    LoadOptions o;
    o.maxJoints = 1;
    std::vector<Diagnostic> diags;
    const Result<ModelData> r = loadGltf(f04Dir() / "skin_no_ibm.gltf", o, &diags);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    CHECK(r->nodes[0].skin == -1);
    bool warned = false;
    for (const Diagnostic& d : diags) {
        warned = warned || (d.level == Diagnostic::Warning && d.message.find("r.Asset.MaxJoints") != std::string::npos);
    }
    CHECK(warned);
    LoadOptions m;
    m.maxMorphTargets = 1;
    std::vector<Diagnostic> mdiags;
    const Result<ModelData> morph = loadGltf(sampleFile("SimpleMorph", "glTF"), m, &mdiags);
    REQUIRE_MESSAGE(morph.has_value(), (morph ? std::string() : morph.error().message));
    CHECK(morph->meshes[0].primitives[0].targets.size() == 1);
    CHECK(morph->meshes[0].weights.size() == 2); // the weights keep the file's layout (animation outputs use it)
    warned = false;
    for (const Diagnostic& d : mdiags) {
        warned = warned || (d.level == Diagnostic::Warning && d.message.find("r.Asset.MaxMorphTargets") != std::string::npos);
    }
    CHECK(warned);
}

TEST_CASE("channel targets come from the JSON: pointer channels carry their pointer, targetless ones are ignored") {
    // AnimatedColorsCube: translation, rotation, then a KHR_animation_pointer channel (fastgltf v1.0.1 leaves its
    // path enum uninitialised for "pointer"; the loader reads target.path from the JSON).
    const Result<ModelData> cube = loadGltf(sampleFile("AnimatedColorsCube", "glTF"), LoadOptions{}, nullptr);
    REQUIRE_MESSAGE(cube.has_value(), (cube ? std::string() : cube.error().message));
    const auto& ch = cube->animations.at(0).channels;
    REQUIRE(ch.size() == 3);
    CHECK(ch[0].path == AnimationChannel::Path::Translation);
    CHECK(ch[1].path == AnimationChannel::Path::Rotation);
    CHECK(ch[2].path == AnimationChannel::Path::Pointer);
    CHECK(ch[2].node == -1);
    CHECK(ch[2].pointer == "/materials/0/pbrMetallicRoughness/baseColorFactor");
    std::vector<Diagnostic> diags;
    const Result<ModelData> none = loadGltf(f04Dir() / "anim_no_target.gltf", LoadOptions{}, &diags);
    REQUIRE_MESSAGE(none.has_value(), (none ? std::string() : none.error().message));
    REQUIRE(none->animations[0].channels.size() == 1); // the channel without node / pointer is dropped
    CHECK(none->animations[0].channels[0].node == 0);
    bool info = false;
    for (const Diagnostic& d : diags) {
        info = info || (d.level == Diagnostic::Info && d.message.find("neither a node nor a pointer") != std::string::npos);
    }
    CHECK(info);
}

} // TEST_SUITE
