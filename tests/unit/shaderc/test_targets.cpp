// shaderc: one trivial shader (shaders/test/triangle.hlsl) through every target of the host (Windows: all 7; plan F1 Task 2); the
// units, blocks and orientation of the GLSL ES targets (plan F10 Task 3); how textures and samplers are bound (Task 4); early
// returns on GLSL ES (Task 6).
#include "Compiler.h"
#include "GlslLoops.h"
#include "Process.h"
#include "Targets.h"
#include "Validate.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ShaderTestTools.h"

namespace fs = std::filesystem;
using namespace eng::sc;

namespace {

const std::vector<std::pair<std::string, Stage>> kEntries = {{"VSMain", Stage::Vertex}, {"PSMain", Stage::Fragment}};

CompileRequest request(const fs::path& src, const std::string& entry, Stage stage, Target target) {
    CompileRequest req;
    req.src = src;
    req.entry = entry;
    req.stage = stage;
    req.target = target;
    return req;
}

void compileAndValidate(const fs::path& src, Target target, DxbcPath dxbcPath = DxbcPath::Cross) {
    for (const auto& [entry, stage] : kEntries) {
        CAPTURE(toString(target));
        CAPTURE(entry);
        CompileRequest req = request(src, entry, stage, target);
        req.dxbcPath = dxbcPath;
        auto r = compile(req, test::tools());
        REQUIRE_MESSAGE(r.has_value(), (r.has_value() ? std::string() : r.error()));
        CHECK((!r->bytecode.empty() || !r->text.empty()));
        if (isTextTarget(target)) {
            CHECK(!r->text.empty());
        } else {
            CHECK(!r->bytecode.empty());
        }
        CHECK(r->reflection.at("target") == toString(target));
        CHECK(r->reflection.at("entry") == entry);
        CHECK(r->reflection.at("stage") == toString(stage));

        auto v = validate(target, *r, test::tools());
        REQUIRE_MESSAGE(v.has_value(), (v.has_value() ? std::string() : v.error()));
        CHECK(*v == (target == Target::MSL ? ValidateStatus::PendingCI : ValidateStatus::Passed));
    }
}

#ifdef _WIN32 // for the web targets
// compile() + validate() of one entry with its reflection as a struct (plan F10). `file` is relative to the repository.
struct GlslUnitRow {
    std::string uniform;
    std::string sampler;
    uint32_t unit = 0;
};

struct ResourceRow {
    std::string name;
    std::string glslName;
    std::vector<GlslUnitRow> glslUnits;
    int glslBlock = -1;
    // The words of the JSON (engine/rhi/ShaderLibrary.cpp reads them); "-" = the field is not there.
    std::string dim;
    std::string sample;
    std::string nonFiltering;
};

struct ReflectionRows {
    std::vector<ResourceRow> resources;
    const ResourceRow& find(const std::string& name) const {
        const auto it = std::find_if(resources.begin(), resources.end(), [&](const auto& r) { return r.name == name; });
        REQUIRE_MESSAGE(it != resources.end(), "no resource " << name);
        return *it;
    }
};

struct Compiled {
    bool ok = false;
    std::string error;
    std::string source;
    ReflectionRows reflection;
};

Compiled compile(const std::string& file, const std::string& entry, const std::string& target,
                 const std::vector<std::pair<std::string, int>>& defines) {
    CompileRequest req = request(test::shaderSrc("..") / test::u8path(file), entry,
                                 entry[0] == 'V' ? Stage::Vertex : entry[0] == 'P' ? Stage::Fragment : Stage::Compute,
                                 parseTarget(target).value());
    for (const auto& [k, v] : defines) {
        req.defines.emplace_back(k, std::to_string(v));
    }
    Compiled out;
    auto r = eng::sc::compile(req, test::tools());
    if (!r) {
        out.error = r.error();
        return out;
    }
    out.source = r->text;
    for (const auto& j : r->reflection.at("resources")) {
        ResourceRow row;
        row.name = j.at("name");
        row.glslName = j.at("targetBinding").value("glslName", std::string());
        row.glslBlock = j.value("glslBlock", -1);
        row.dim = j.value("dim", "-");
        row.sample = j.value("sample", "-");
        row.nonFiltering = j.contains("nonFiltering") ? j.at("nonFiltering").dump() : "-";
        for (const auto& u : j.value("glslUnits", nlohmann::json::array())) {
            row.glslUnits.push_back({u.at("uniform"), u.at("sampler"), u.at("unit")});
        }
        out.reflection.resources.push_back(std::move(row));
    }
    if (auto v = validate(req.target, *r, test::tools()); !v) {
        out.error = v.error();
        return out;
    }
    out.ok = true;
    return out;
}

size_t count(const std::string& text, const std::string& what) {
    size_t n = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size())) {
        ++n;
    }
    return n;
}

const std::string kGlslFixture = "tests/unit/shaderc/data/glsl_bindings.hlsl";
const std::string kSamplingFixture = "tests/unit/shaderc/data/sampling_types.hlsl";
#endif

} // namespace

TEST_SUITE("shaderc") {

TEST_CASE("triangle VS+FS compiles and validates for every target") {
    for (Target t : test::hostTargets()) {
        compileAndValidate(test::triangleSrc(), t);
    }
}

TEST_CASE("a target that this host cannot compile is refused by name, never by a missing tool") {
#ifdef _WIN32
    CHECK(test::hostTargets().size() == kAllTargets.size());
#else
    CHECK(test::hostTargets() == std::vector<Target>{Target::SPIRV, Target::MSL, Target::GLSL_ES300, Target::GLSL_ES320});
#endif
    for (Target t : kAllTargets) {
        CAPTURE(toString(t));
        auto r = compile(request(test::triangleSrc(), "VSMain", Stage::Vertex, t), test::tools());
        if (const auto e = hostTargetError(t)) {
            REQUIRE_FALSE(r.has_value());
            CHECK(r.error() == *e);
            CHECK(*e == "target '" + toString(t) + "' needs the Windows toolchain");
        } else {
            CHECK(r.has_value());
        }
    }
}

#ifdef _WIN32
TEST_CASE("DXBC: both the direct FXC path and the SPIRV-Cross path work") {
    compileAndValidate(test::triangleSrc(), Target::DXBC, DxbcPath::Direct);
    compileAndValidate(test::triangleSrc(), Target::DXBC, DxbcPath::Cross);
}
#endif

TEST_CASE("msl: the platform of the text (plan F13 Task 4b)") {
    CHECK((parseMslPlatform("macos") == MslPlatform::MacOS));
    CHECK((parseMslPlatform("ios") == MslPlatform::Ios));
    CHECK_FALSE(parseMslPlatform("iOS").has_value());

    const auto text = [](const std::string& entry, Stage stage, std::optional<MslPlatform> platform) {
        CompileRequest req = request(test::shaderSrc("../tests/unit/shaderc/data/msl_platform.hlsl"), entry, stage, Target::MSL);
        if (platform) {
            req.mslPlatform = *platform;
        }
        auto r = compile(req, test::tools());
        REQUIRE_MESSAGE(r.has_value(), (r.has_value() ? std::string() : r.error()));
        return r->text;
    };
    // Not every GPU of iOS has the SIMD-group functions.
    const std::string macos = text("CSMain", Stage::Compute, MslPlatform::MacOS);
    CHECK(macos.find("simd_broadcast_first(") != std::string::npos);
    CHECK(text("CSMain", Stage::Compute, std::nullopt) == macos);
    CHECK(text("CSMain", Stage::Compute, MslPlatform::Ios).find("quad_broadcast_first(") != std::string::npos);
    // The family Apple3 and later has a base instance (Metal-Feature-Set-Tables.pdf); assumed for every GPU of iOS 16.
    for (MslPlatform p : {MslPlatform::MacOS, MslPlatform::Ios}) {
        CHECK(text("VSMain", Stage::Vertex, p).find("[[base_instance]]") != std::string::npos);
    }
}

TEST_CASE("msl: pow is defined for a negative base (plan F13 Task 8)") {
    auto r = compile(request(test::shaderSrc("../tests/unit/shaderc/data/msl_pow.hlsl"), "PSMain", Stage::Fragment, Target::MSL),
                     test::tools());
    REQUIRE_MESSAGE(r.has_value(), (r.has_value() ? std::string() : r.error()));
    CHECK(r->text.find("powr(") == std::string::npos);
    CHECK(r->text.find("pow(") != std::string::npos);
}

TEST_CASE("msl: only the whole word powr becomes pow (plan F13 Task 10b)") {
    CHECK(replacePowr("float a = powr(b, 2.0) + powr(powr(c, d), e);") == "float a = pow(b, 2.0) + pow(pow(c, d), e);");
    CHECK(replacePowr("powr(a, b)") == "pow(a, b)");
    CHECK(replacePowr("metal::powr(a, b)-powr(c, d)") == "metal::pow(a, b)-pow(c, d)");
    const std::string others = "mypowr(a) + _powr(b) + x2powr(c) + powr2(d) + powr + pow(e, f)";
    CHECK(replacePowr(others) == others);
}

TEST_CASE("msl: a compute shader records its thread group size; no other target or stage does (plan F13 Task 6)") {
    const fs::path src = test::shaderSrc("test/compute_fill.hlsl");
    for (Target t : test::hostTargets()) {
        if (t == Target::GLSL_ES300) {
            continue; // no compute shaders
        }
        CAPTURE(toString(t));
        auto r = compile(request(src, "CSFill", Stage::Compute, t), test::tools());
        REQUIRE_MESSAGE(r.has_value(), (r.has_value() ? std::string() : r.error()));
        CHECK(r->reflection.contains("numthreads") == (t == Target::MSL));
        if (t == Target::MSL) {
            CHECK(r->reflection.at("numthreads") == nlohmann::json({64, 1, 1}));
        }
    }
    auto vs = compile(request(test::triangleSrc(), "VSMain", Stage::Vertex, Target::MSL), test::tools());
    REQUIRE(vs.has_value());
    CHECK_FALSE(vs->reflection.contains("numthreads"));
}

TEST_CASE("msl: a vertex shader writes point size 1, without which Metal draws no point list (plan F13 Task 6)") {
    auto vs = compile(request(test::triangleSrc(), "VSMain", Stage::Vertex, Target::MSL), test::tools());
    REQUIRE(vs.has_value());
    CHECK_MESSAGE(vs->text.find("[[point_size]]") != std::string::npos, vs->text);
    CHECK_MESSAGE(vs->text.find("gl_PointSize = 1.0") != std::string::npos, vs->text);
    auto fs = compile(request(test::triangleSrc(), "PSMain", Stage::Fragment, Target::MSL), test::tools());
    REQUIRE(fs.has_value());
    CHECK(fs->text.find("point_size") == std::string::npos);
}

TEST_CASE("source and output under a non-ASCII path with spaces") {
    const TempDir tmp; // of this process: another build tree may run the suite at the same time
    const fs::path dir = tmp.path() / u8"ç ğ ü test";
    fs::create_directories(dir);
    const fs::path src = dir / u8"triangle.hlsl";
    fs::copy_file(test::triangleSrc(), src);
#ifdef _WIN32
    compileAndValidate(src, Target::DXBC, DxbcPath::Direct); // FXC sees the DXC-preprocessed copy
#endif
    for (Target t : test::hostTargets()) {
        compileAndValidate(src, t);
        auto r = compile(request(src, "PSMain", Stage::Fragment, t), test::tools());
        REQUIRE(r.has_value());
        auto written = writeOutputs(*r, dir / u8"out ç", src, "PSMain", t);
        REQUIRE_MESSAGE(written.has_value(), (written.has_value() ? std::string() : written.error()));
        const std::string base = "triangle.PSMain." + toString(t);
        const fs::path out = dir / u8"out ç" / test::u8path(base + "." + extension(t));
        CHECK(fs::exists(out));
        CHECK(fs::file_size(out) > 0);
        const fs::path refl = dir / u8"out ç" / test::u8path(base + ".refl.json");
        CHECK(fs::exists(refl));
    }
}

TEST_CASE("a missing tool is reported by name") {
    ToolPaths tools = test::tools();
    tools.dxc = fs::path(u8"C:/no/such/dir/dxc.exe");
    auto r = compile(request(test::triangleSrc(), "VSMain", Stage::Vertex, Target::SPIRV), tools);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error() == "tool not found: dxc (run scripts/fetch_shader_tools.py)");

    tools = test::tools();
    tools.spirvVal.clear();
    auto ok = compile(request(test::triangleSrc(), "VSMain", Stage::Vertex, Target::SPIRV), tools);
    REQUIRE(ok.has_value());
    auto v = validate(Target::SPIRV, *ok, tools);
    REQUIRE_FALSE(v.has_value());
    CHECK(v.error() == "tool not found: spirv-val (run scripts/fetch_shader_tools.py)");
}

TEST_CASE("a compile error is reported, not an empty output") {
    const TempDir dir;
    const fs::path src = dir.path() / "bad.hlsl";
    std::ofstream(src) << "float4 VSMain() : SV_Position { return undefined_symbol; }\n";
    auto r = compile(request(src, "VSMain", Stage::Vertex, Target::SPIRV), test::tools());
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().find("undefined_symbol") != std::string::npos);
}

TEST_CASE("each validator rejects a broken output") {
    const fs::path src = test::triangleSrc();
    auto check = [](Target t, const CompileResult& broken) {
        CAPTURE(toString(t));
        auto v = validate(t, broken, test::tools());
        CHECK_FALSE(v.has_value());
    };
    auto spirv = compile(request(src, "VSMain", Stage::Vertex, Target::SPIRV), test::tools());
    REQUIRE(spirv.has_value());
    CompileResult truncated = *spirv;
    truncated.bytecode.resize(truncated.bytecode.size() / 2);
    check(Target::SPIRV, truncated);

#ifdef _WIN32
    for (Target t : {Target::GLSL_ES300, Target::GLSL_ES320}) {
        auto glsl = compile(request(src, "PSMain", Stage::Fragment, t), test::tools());
        REQUIRE(glsl.has_value());
        CompileResult broken = *glsl;
        broken.text += "\nthis is not glsl;\n";
        check(t, broken);
    }

    auto wgsl = compile(request(src, "PSMain", Stage::Fragment, Target::WGSL), test::tools());
    REQUIRE(wgsl.has_value());
    CompileResult brokenWgsl = *wgsl;
    brokenWgsl.text += "\nfn broken( {\n";
    check(Target::WGSL, brokenWgsl);

    auto dxbc = compile(request(src, "PSMain", Stage::Fragment, Target::DXBC), test::tools());
    REQUIRE(dxbc.has_value());
    CompileResult zeroDigest = *dxbc;
    REQUIRE(zeroDigest.bytecode.size() > 20);
    std::fill(zeroDigest.bytecode.begin() + 4, zeroDigest.bytecode.begin() + 20, uint8_t(0));
    check(Target::DXBC, zeroDigest);
#endif
}

#ifdef _WIN32
TEST_CASE("DXIL validation needs dxil.dll next to dxc.exe") {
    // dxc.exe + dxcompiler.dll without dxil.dll, as `shaderc --tool dxc=<copy>` would see it.
    const TempDir tmp;
    const fs::path dir = tmp.path() / u8"ç dxc";
    fs::create_directories(dir);
    const fs::path real = test::tools().dxc;
    fs::copy_file(real, dir / "dxc.exe");
    fs::copy_file(real.parent_path() / "dxcompiler.dll", dir / "dxcompiler.dll");
    ToolPaths tools = test::tools();
    tools.dxc = dir / "dxc.exe";
    auto ok = compile(request(test::triangleSrc(), "PSMain", Stage::Fragment, Target::DXIL), test::tools());
    REQUIRE(ok.has_value());
    auto v = validate(Target::DXIL, *ok, tools);
    REQUIRE_FALSE(v.has_value());
    CHECK(v.error().rfind("tool not found: dxil.dll (", 0) == 0);
}

// --- GLSL ES (plan F10 Task 3) ------------------------------------------------------------------------

TEST_CASE("glsl: units are dense per stage and below 16") {
    for (const char* target : {"glsl-es300", "glsl-es320"}) {
        CAPTURE(target);
        auto r = compile("shaders/pbr/pbr.hlsl", "PSMain", target, {{"TIER", target == std::string("glsl-es320") ? 1 : 0}});
        REQUIRE_MESSAGE(r.ok, r.error);
        std::set<uint32_t> units;
        for (const auto& res : r.reflection.resources) {
            for (const auto& u : res.glslUnits) {
                CHECK(units.insert(u.unit).second);
                CHECK(r.source.find(" " + u.uniform + ";") != std::string::npos); // the uniform that the backend looks up
            }
        }
        REQUIRE_FALSE(units.empty());
        CHECK(*units.rbegin() == units.size() - 1);
        CHECK(units.size() <= 16);
        CHECK(r.reflection.find("specularEnvTexture").glslUnits.at(0).unit == 0); // space0 first
        CHECK(r.reflection.find("baseColorTexture").glslUnits.at(0).sampler == "baseColorSampler");
    }
}

TEST_CASE("glsl: a texture read with Load only gets a unit") {
    auto r = compile("shaders/post/taa.hlsl", "PSMain", "glsl-es320", {});
    REQUIRE_MESSAGE(r.ok, r.error);
    CHECK(r.source.find("texelFetch") != std::string::npos);
    REQUIRE(r.reflection.find("sceneDepth").glslUnits.size() == 1);
    CHECK(r.reflection.find("sceneDepth").glslUnits[0].sampler.empty());
    CHECK(r.reflection.find("historyColor").glslUnits.at(0).sampler == "linearClamp");
    auto t0 = compile("shaders/test/depth_sample.hlsl", "PSMain", "glsl-es300", {});
    CHECK_MESSAGE(t0.ok, t0.error);
}

TEST_CASE("glsl: a unit per (texture, sampler) pair and per array element, in (space, index) order") {
    for (const char* target : {"glsl-es300", "glsl-es320"}) {
        CAPTURE(target);
        auto r = compile(kGlslFixture, "PSUnits", target, {});
        REQUIRE_MESSAGE(r.ok, r.error);
        const auto check = [&](const std::string& name, const std::vector<GlslUnitRow>& want) {
            CAPTURE(name);
            const auto& got = r.reflection.find(name).glslUnits;
            REQUIRE(got.size() == want.size());
            for (size_t i = 0; i < want.size(); ++i) {
                CHECK(got[i].uniform == want[i].uniform);
                CHECK(got[i].sampler == want[i].sampler);
                CHECK(got[i].unit == want[i].unit);
            }
        };
        check("loaded", {{"loaded_load", "", 0}});
        check("pairs", {{"pairs_samplerA", "samplerA", 1}, {"pairs_samplerB", "samplerB", 2}, {"pairs_load", "", 3}});
        check("list", {{"list_samplerA[0]", "samplerA", 4}, {"list_samplerA[1]", "samplerA", 5}});
        check("samplerA", {});
    }
}

TEST_CASE("glsl: more than 16 units is an error with the count") {
    auto r = compile("shaders/pbr/pbr.hlsl", "PSMain", "glsl-es320",
                     {{"TIER", 1}, {"FG_CLEARCOAT_SHEEN_SPEC", 1}, {"FG_TRANSMISSION_VOLUME", 1}});
    CHECK_FALSE(r.ok);
    CHECK(r.error.find("texture units > 16") != std::string::npos);
    CHECK(r.error == "target glsl-es320: PSMain needs 120 texture units > 16");
}

// Plan F10 Task 6: in a loop that a break can leave, ANGLE on D3D11 (WebGL2 on Windows) reads every texture at level 0.
TEST_CASE("glsl: the early returns of a pixel shader are no loop") {
    for (const char* target : {"glsl-es300", "glsl-es320"}) {
        CAPTURE(target);
        const int tier = std::string(target) == "glsl-es300" ? 0 : 1;
        auto pbr = compile("shaders/pbr/pbr.hlsl", "PSMain", target, {{"TIER", tier}});
        REQUIRE_MESSAGE(pbr.ok, pbr.error); // glslangValidator ran
        CHECK(pbr.source.find("\n    do\n") == std::string::npos); // main's own level; inner loops stay
        CHECK(count(pbr.source, "return;\n") == 1); // LINEAR_OUTPUT

        auto r = compile("tests/unit/shaderc/data/early_return.hlsl", "PSReturns", target, {});
        REQUIRE_MESSAGE(r.ok, r.error);
        CHECK(r.source.find("\n    do\n") == std::string::npos);
        const size_t returns = count(r.source, "return;\n");
        CHECK(returns >= 1);
        // Every way out writes both outputs, the end of main too.
        CHECK(count(r.source, "out_var_SV_Target0 = ") == returns + 1);
        CHECK(count(r.source, "out_var_SV_Target1 = ") == returns + 1);

        // The loop of an inlined helper stays, main's own does not.
        auto both = compile("tests/unit/shaderc/data/early_return.hlsl", "PSHelperThenReturn", target, {});
        REQUIRE_MESSAGE(both.ok, both.error);
        CHECK(count(both.source, "while(false);") == 1);
        CHECK(count(both.source, "return;\n") == 1);
    }
}

TEST_CASE("glsl: the loop of main's early return is found behind the loop of an inlined helper") {
    const std::string helper = "    do\n    {\n        if (a)\n        {\n            h = textureLod(t, uv, 0.0);\n            break;\n"
                               "        }\n        h = vec4(1.0);\n        break;\n    } while(false);\n";
    const std::string own = "    do\n    {\n        if (b)\n        {\n            o = h;\n            break;\n        }\n"
                            "        o = h * texture(t, uv);\n        break;\n    } while(false);\n";
    const std::string end = "    color = o;\n}\n";
    const std::string text = "void main()\n{\n" + helper + own + end;
    CHECK(implicitLevelInBrokenLoop(text) == "t");
    const std::string want = "void main()\n{\n" + helper +
                             "    if (b)\n    {\n        o = h;\n        color = o;\n        return;\n    }\n"
                             "    o = h * texture(t, uv);\n" + end;
    CHECK(returnInsteadOfMainLoop(text, {"color"}) == want);
    CHECK(implicitLevelInBrokenLoop(want) == "");
    // Statements that are no output follow both loops: nothing to rewrite.
    const std::string more = "void main()\n{\n" + helper + own + "    o *= 2.0;\n" + end;
    CHECK(returnInsteadOfMainLoop(more, {"color"}) == more);
}
TEST_CASE("glsl es300: an implicit level in a loop that a break can leave is an error") {
    const char* file = "tests/unit/shaderc/data/early_return.hlsl";
    auto r = compile(file, "PSLoop", "glsl-es300", {});
    CHECK_FALSE(r.ok);
    CHECK(r.error == "target glsl-es300: PSLoop samples color_linearClamp with an implicit level in a loop with a break, "
                     "continue, return or discard: ANGLE on D3D11 reads level 0 there");
    CHECK(compile(file, "PSLoop", "glsl-es320", {}).ok);
    auto level = compile(file, "PSLoopLevel", "glsl-es300", {});
    CHECK_MESSAGE(level.ok, level.error);

    CHECK(level.source.find("continue;") == std::string::npos); // SPIRV-Cross ends the body of the second loop with one

    // What ANGLE does, seen in its HLSL: a `continue` counts too. A `break` of a switch does not count.
    const auto loop = [](const std::string& statement) {
        return implicitLevelInBrokenLoop("void main()\n{\n    for (int i = 0; i < n; i++)\n    {\n        " + statement +
                                         "\n        c += texture(t, uv);\n    }\n}\n");
    };
    for (const char* way : {"break;", "continue;", "return;", "discard;"}) {
        CAPTURE(way);
        CHECK(loop("if (i == 3)\n        {\n            " + std::string(way) + "\n        }") == "t");
    }
    CHECK(loop("switch (i)\n        {\n            default:\n            {\n                break;\n            }\n        }") == "");
    CHECK(loop("switch (i)\n        {\n            default:\n            {\n                continue;\n            }\n        }") == "t");
    // At the end of the loop body a `continue` does nothing. It is no exception to the rule: it is taken out of the text.
    const std::string last = "void main()\n{\n    for (int i = 0; i < n; i++)\n    {\n        c += texture(t, uv);\n";
    CHECK(implicitLevelInBrokenLoop(last + "        continue;\n    }\n}\n") == "t");
    CHECK(withoutFinalContinues(last + "        continue;\n    }\n}\n") == last + "    }\n}\n");
    const std::string inside = last + "        if (i == 3)\n        {\n            continue;\n        }\n    }\n}\n";
    CHECK(withoutFinalContinues(inside) == inside);
}

TEST_CASE("glsl: vertex output is flipped") {
    for (const char* target : {"glsl-es300", "glsl-es320"}) {
        CAPTURE(target);
        auto r = compile("shaders/pbr/pbr.hlsl", "VSMain", target, {{"TIER", 0}});
        CHECK_MESSAGE(r.ok, r.error); // glslangValidator ran
        CHECK(r.source.find("gl_Position.y = -gl_Position.y") != std::string::npos);
        CHECK(r.source.find("gl_Position.z = 2.0 * gl_Position.z - gl_Position.w") != std::string::npos);
    }
}

TEST_CASE("glsl es320: storage blocks of the two stages do not collide") {
    auto fs = compile("shaders/pbr/pbr.hlsl", "PSMain", "glsl-es320", {{"TIER", 1}}).reflection;
    auto vs = compile("shaders/pbr/pbr.hlsl", "VSMain", "glsl-es320", {{"TIER", 1}, {"FG_SKIN", 1}}).reflection;
    CHECK(fs.find("clusterLights").glslBlock == 0);
    CHECK(fs.find("clusterIndices").glslBlock == 2);
    CHECK(vs.find("jointMatrices").glslBlock == 3);
}

TEST_CASE("glsl es320: only storage blocks have a binding in the text, in the range of their stage") {
    auto fs = compile(kGlslFixture, "PSBlocks", "glsl-es320", {});
    REQUIRE_MESSAGE(fs.ok, fs.error);
    CHECK(fs.reflection.find("First").glslBlock == 0); // uniform blocks count on their own, (space, index) order
    CHECK(fs.reflection.find("Second").glslBlock == 1);
    CHECK(fs.reflection.find("First").glslName == "type_First");
    CHECK(fs.source.find("layout(std140) uniform type_First") != std::string::npos);
    CHECK(fs.source.find("layout(std140) uniform type_Second") != std::string::npos);
    std::set<std::string> names;
    for (const auto& [name, block] : {std::pair{"buffer0", 0}, std::pair{"buffer1", 1}, std::pair{"buffer2", 2}}) {
        CAPTURE(name);
        const auto& b = fs.reflection.find(name);
        CHECK(b.glslBlock == block);
        CHECK(names.insert(b.glslName).second); // also for two buffers of one element type
        CHECK(fs.source.find("layout(binding = " + std::to_string(block) + ", std430) readonly buffer " + b.glslName) !=
              std::string::npos);
    }
    auto units = compile(kGlslFixture, "PSUnits", "glsl-es320", {});
    REQUIRE_MESSAGE(units.ok, units.error);
    CHECK(units.source.find("binding") == std::string::npos);

    auto vs = compile(kGlslFixture, "VSBlocks", "glsl-es320", {});
    REQUIRE_MESSAGE(vs.ok, vs.error);
    CHECK(vs.reflection.find("buffer0").glslBlock == 3);
    CHECK(vs.reflection.find("buffer4").glslBlock == 7);

    auto cs = compile(kGlslFixture, "CSBlocks", "glsl-es320", {});
    REQUIRE_MESSAGE(cs.ok, cs.error);
    CHECK(cs.reflection.find("buffer0").glslBlock == 0);
    CHECK(cs.reflection.find("result").glslBlock == 7);
    CHECK(cs.reflection.find("image").glslBlock == 0); // image units count on their own
}

TEST_CASE("glsl es320: a graphics shader with more storage blocks than its stage has is an error") {
    auto fs = compile(kGlslFixture, "PSTooMany", "glsl-es320", {});
    CHECK_FALSE(fs.ok);
    CHECK(fs.error == "target glsl-es320: PSTooMany needs 4 storage blocks > 3 of the fragment stage");
    auto vs = compile(kGlslFixture, "VSTooMany", "glsl-es320", {});
    CHECK_FALSE(vs.ok);
    CHECK(vs.error == "target glsl-es320: VSTooMany needs 6 storage blocks > 5 of the vertex stage");
}

TEST_CASE("glsl: a storage image in a graphics stage is an error") {
    // The image units of the two stages are both counted from 0, so a program could bind two images to one unit.
    for (const auto& [entry, stage] : {std::pair{"PSImage", "fragment"}, std::pair{"VSImage", "vertex"}}) {
        CAPTURE(entry);
        auto r = compile(kGlslFixture, entry, "glsl-es320", {{"TIER", 1}});
        CHECK_FALSE(r.ok);
        CHECK(r.error == std::string("target glsl-es320 does not support storage images in the ") + stage + " stage (TIER=1)");
    }
}

// --- how textures and samplers are bound (plan F10 Task 4) --------------------------------------------

TEST_CASE("wgsl reflection: dimension, sample type, sampler type") {
    auto r = compile("shaders/pbr/pbr.hlsl", "PSMain", "wgsl", {{"TIER", 1}});
    REQUIRE_MESSAGE(r.ok, r.error);
    const auto& refl = r.reflection;
    CHECK(refl.find("specularEnvTexture").dim == "cube");
    CHECK(refl.find("specularEnvTexture").sample == "float");
    CHECK(refl.find("baseColorTexture").dim == "2d");
    CHECK(refl.find("baseColorTexture").sample == "float");
    CHECK(refl.find("shadowAtlas").sample == "unfilterable-float");
    CHECK(refl.find("ssaoTexture").sample == "unfilterable-float");
    CHECK(refl.find("shadowSampler").nonFiltering == "true");
    CHECK(refl.find("envSampler").nonFiltering == "false");
}

TEST_CASE("wgsl: an unfilterable texture with a filtering sampler is an error that names both") {
    auto r = compile("tests/unit/shaderc/data/linear_depth.hlsl", "PSMain", "wgsl", {});
    CHECK_FALSE(r.ok);
    CHECK(r.error == "target wgsl: PSMain reads the one-channel texture depth (unfilterable) with the sampler linearClamp, "
                     "which filters color");
}

TEST_CASE("web targets: the binding types of every spelling, in every stage") {
    for (const char* target : {"wgsl", "glsl-es300", "glsl-es320"}) {
        CAPTURE(target);
        auto r = compile(kSamplingFixture, "PSTypes", target, {});
        REQUIRE_MESSAGE(r.ok, r.error);
        const auto check = [&](const std::string& name, const std::string& dim, const std::string& sample,
                               const std::string& nonFiltering) {
            CAPTURE(name);
            const auto& x = r.reflection.find(name);
            CHECK(x.dim == dim);
            CHECK(x.sample == sample);
            CHECK(x.nonFiltering == nonFiltering);
        };
        for (const char* name : {"one", "oneHalf", "oneUnorm", "oneVector"}) {
            check(name, "2d", "unfilterable-float", "-");
        }
        check("oneCube", "cube", "unfilterable-float", "-");
        for (const char* name : {"two", "four", "noTemplate"}) {
            check(name, "2d", "float", "-");
        }
        check("ids", "2d", "uint", "-");
        check("ids4", "2d", "uint", "-");
        check("nearestOne", "-", "-", "true");
        check("filtering", "-", "-", "false");

        auto vs = compile(kSamplingFixture, "VSTypes", target, {});
        REQUIRE_MESSAGE(vs.ok, vs.error);
        CHECK(vs.reflection.find("one").sample == "unfilterable-float");
        CHECK(vs.reflection.find("four").sample == "float");
        CHECK(vs.reflection.find("nearestOne").nonFiltering == "true");
        if (target != std::string("glsl-es300")) { // no compute shaders
            auto cs = compile(kSamplingFixture, "CSTypes", target, {});
            REQUIRE_MESSAGE(cs.ok, cs.error);
            CHECK(cs.reflection.find("one").sample == "unfilterable-float");
            CHECK(cs.reflection.find("two").sample == "float");
            CHECK(cs.reflection.find("result").dim == "-");
        }
    }
    // The other targets do not get the fields.
    auto spirv = compile(kSamplingFixture, "PSTypes", "spirv", {});
    REQUIRE_MESSAGE(spirv.ok, spirv.error);
    CHECK(spirv.reflection.find("one").dim == "-");
    CHECK(spirv.reflection.find("one").sample == "-");
    CHECK(spirv.reflection.find("nearestOne").nonFiltering == "-");
}

TEST_CASE("wgsl: a texture type without a word in the reflection is an error, not a guess") {
    for (const auto& [entry, what] : {std::pair{"PSInt", "signedIds (texture2d:<int>)"},
                                      std::pair{"PSMultisample", "samples (texture2dms:<float4>)"},
                                      std::pair{"PSAlias", "alias (depthtexture)"}}) {
        CAPTURE(entry);
        auto r = compile(kSamplingFixture, entry, "wgsl", {});
        CHECK_FALSE(r.ok);
        CHECK(r.error == std::string("target wgsl: ") + entry + " reads a texture whose type has no bind group layout: " + what);
    }
}

// What the reflection cannot say would become a wrong bind group layout (review of Task 4).
TEST_CASE("wgsl: a comparison sampler is an error that names it") {
    for (const char* entry : {"PSCompare", "CSGather"}) {
        CAPTURE(entry);
        auto r = compile(kSamplingFixture, entry, "wgsl", {});
        CHECK_FALSE(r.ok);
        CHECK(r.error == std::string("target wgsl: ") + entry +
                             " reads the comparison sampler compare, which the reflection has no field for");
    }
    auto glsl = compile(kSamplingFixture, "PSCompare", "glsl-es320", {});
    CHECK_MESSAGE(glsl.ok, glsl.error); // a sampler2DShadow, which needs no layout
}

TEST_CASE("wgsl: a storage image in a graphics stage is an error, in a compute shader it is not") {
    for (const auto& [entry, stage] : {std::pair{"PSImage", "fragment"}, std::pair{"VSImage", "vertex"}}) {
        CAPTURE(entry);
        auto r = compile(kGlslFixture, entry, "wgsl", {{"TIER", 1}});
        CHECK_FALSE(r.ok);
        CHECK(r.error == std::string("target wgsl does not support storage images in the ") + stage + " stage (TIER=1)");
    }
    auto cs = compile(kGlslFixture, "CSBlocks", "wgsl", {{"TIER", 1}});
    REQUIRE_MESSAGE(cs.ok, cs.error);
    CHECK(cs.source.find("texture_storage_2d") != std::string::npos);
}
#endif

} // TEST_SUITE
