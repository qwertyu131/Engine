// Plan F5 Task 2: the seven scalability groups. Level 3 = today's defaults (byte identity), every row names a
// registered cvar with a value its type accepts, sg.ShadowQuality=0 turns r.Shadow.Enable off unless a higher source
// set it.
#include "SettingsTestEnv.h"

#include "compat/FromChars.h"
#include "settings/Config.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <ostream>
#include <string>
#include <vector>

using namespace eng::settings;
using namespace eng::settings::test;
using eng::CVarSource;
using eng::ScalabilityGroup;

namespace {

constexpr ScalabilityGroup kGroups[] = {ScalabilityGroup::Shadow,  ScalabilityGroup::Lighting,
                                        ScalabilityGroup::PostProcess, ScalabilityGroup::Texture,
                                        ScalabilityGroup::Effects, ScalabilityGroup::AntiAliasing,
                                        ScalabilityGroup::Resolution};

// Numbers compared as numbers (an ini may write "100" or "100.0" for a float), strings exactly.
bool sameValue(const eng::CVarValue& v, const std::string& text) {
    if (const std::string* s = std::get_if<std::string>(&v)) {
        return *s == text;
    }
    double want = 0.0;
    const auto [p, ec] = eng::compat::fromChars(text.data(), text.data() + text.size(), want);
    if (ec != std::errc() || p != text.data() + text.size()) {
        return false;
    }
    if (const bool* b = std::get_if<bool>(&v)) {
        return (*b ? 1.0 : 0.0) == want;
    }
    if (const int32_t* i = std::get_if<int32_t>(&v)) {
        return double(*i) == want;
    }
    return std::abs(double(std::get<float>(v)) - want) <= 1e-6 * std::max(1.0, std::abs(want));
}

} // namespace

TEST_SUITE("settings.scalability") {
    TEST_CASE("seven groups, names, sg.* cvars 0..4 default 3") {
        TestRegistry t;
        const char* names[] = {"ShadowQuality", "LightingQuality", "PostProcessQuality", "TextureQuality",
                               "EffectsQuality", "AntiAliasingQuality", "ResolutionQuality"};
        CHECK(std::size(kGroups) == size_t(eng::kScalabilityGroupCount));
        for (int i = 0; i < eng::kScalabilityGroupCount; ++i) {
            CHECK(eng::scalabilityGroupName(kGroups[i]) == names[i]);
            CHECK(scalabilityGroupFromName(names[i]) == kGroups[i]);
            eng::CVar* c = t.reg.find(std::string("sg.") + names[i]);
            REQUIRE(c != nullptr);
            CHECK(c->getInt() == 3);
            CHECK(t.scal->level(kGroups[i]) == 3);
            CHECK_FALSE((t.reg.set(c->name(), "5", CVarSource::Console) && c->getInt() == 5)); // clamped to 4
        }
        CHECK_FALSE(scalabilityGroupFromName("NoSuchQuality").has_value());
        CHECK(scalabilityGroupFromName("shadowquality") == ScalabilityGroup::Shadow);
        CHECK_FALSE(t.scal->setLevel(ScalabilityGroup::Shadow, 5, CVarSource::Console));
        CHECK_FALSE(t.scal->setLevel(ScalabilityGroup::Shadow, -1, CVarSource::Console));
    }

    TEST_CASE("Global Constraints: every level 3 row equals the registered defaults (byte identity)") {
        TestRegistry t;
        for (ScalabilityGroup g : kGroups) {
            const ScalabilityRow row = t.scal->row(g, 3);
            CHECK_FALSE(row.empty());
            for (const auto& [name, value] : row) {
                eng::CVar* c = t.reg.find(name);
                REQUIRE_MESSAGE(c != nullptr, name);
                CHECK_MESSAGE(sameValue(c->defaultValue(), value), name, " level 3 = ", value, ", default ",
                              valueText(c->defaultValue()));
                CHECK_MESSAGE(sameValue(c->value(), value), name); // nothing moved at start
            }
        }
    }

    TEST_CASE("the rows of the F8 effects (plan F8 Global Constraints)") {
        struct Want {
            ScalabilityGroup group;
            const char* name;
            const char* values[kScalabilityLevels]; // level 0..4
        };
        const Want want[] = {
            {ScalabilityGroup::AntiAliasing, "r.TAA.Enable", {"0", "1", "1", "1", "1"}},
            {ScalabilityGroup::PostProcess, "r.Bloom.Quality", {"0", "1", "2", "3", "3"}},
            {ScalabilityGroup::Resolution, "r.ScreenPercentage", {"50", "71", "87", "100", "100"}},
            {ScalabilityGroup::Lighting, "r.Lighting.Clustered", {"0", "0", "1", "1", "1"}},
            {ScalabilityGroup::Lighting, "r.AO.Mode", {"Material", "Material", "Material", "SSAO", "SSAO"}},
            {ScalabilityGroup::Lighting, "r.IBL.DiffuseMode", {"SH", "SH", "IrradianceMap", "IrradianceMap", "IrradianceMap"}},
        };
        for (const Want& w : want) {
            for (int level = 0; level < kScalabilityLevels; ++level) {
                CAPTURE(w.name);
                CAPTURE(level);
                TestRegistry t;
                CHECK(t.scal->setLevel(w.group, level, CVarSource::Console));
                CHECK(sameValue(t.reg.find(w.name)->value(), w.values[level]));
            }
        }
    }

    TEST_CASE("no row names a cvar that rebuilds a scene, and no help text says that an effect comes with F8") {
        TestRegistry t;
        for (ScalabilityGroup g : kGroups) {
            for (int level = 0; level < kScalabilityLevels; ++level) {
                for (const auto& [name, value] : t.scal->row(g, level)) {
                    const eng::CVar* c = t.reg.find(name);
                    REQUIRE_MESSAGE(c != nullptr, name);
                    CHECK_MESSAGE(!eng::hasFlag(c->flags(), eng::CVarFlags::RequiresPipelineRebuild), name);
                    CHECK_MESSAGE(!eng::hasFlag(c->flags(), eng::CVarFlags::RequiresRestart), name);
                    CHECK_MESSAGE(c->help().find("from F8") == std::string_view::npos, name);
                }
            }
        }
    }

    TEST_CASE("every row of every group names a registered cvar and a value its type accepts") {
        for (ScalabilityGroup g : kGroups) {
            for (int level = 0; level < kScalabilityLevels; ++level) {
                TestRegistry t;
                const ScalabilityRow row = t.scal->row(g, level);
                CHECK_MESSAGE(!row.empty(), eng::scalabilityGroupName(g), "@", level);
                for (const auto& [name, value] : row) {
                    eng::CVar* c = t.reg.find(name);
                    REQUIRE_MESSAGE(c != nullptr, name);
                    // accepted unchanged (no parse failure, no clamp), and inside a fixed value set
                    CHECK_MESSAGE(t.reg.set(name, value, CVarSource::Console), name, "=", value);
                    CHECK_MESSAGE(sameValue(c->value(), value), name, "=", value, " clamped?");
                    const auto set = cvarValueSet(name);
                    if (!set.empty()) {
                        CHECK_MESSAGE(std::find(set.begin(), set.end(), value) != set.end(), name, "=", value);
                    }
                }
            }
        }
        TestRegistry t;
        CHECK(t.scal->row(ScalabilityGroup::Shadow, 5).empty());
        CHECK(t.scal->row(ScalabilityGroup::Shadow, -1).empty());
    }

    TEST_CASE("the K-F cvars are registered with their final names, value sets and the F5 status in their help") {
        TestRegistry t;
        struct Want {
            const char* name;
            const char* help; // a substring of the help text
        };
        const Want want[] = {
            {"r.Shadow.MaxPointLights", "Task 5"}, {"r.Shadow.Cache", "Task 5"},
            {"r.Lighting.Clustered", "F8 Task 8"}, {"r.IBL.DiffuseMode", "spherical harmonics"},
            {"r.AO.Mode", "from the depth"}, {"r.Transmission.Quality", "effect from F6"},
            {"r.Bloom.Quality", "T0: at most 1"}, {"r.TAA.Enable", "FXAA on T0"},
            {"r.ScreenPercentage", "read every frame"}, {"r.Texture.MaxAnisotropy", "F6 Task 2"},
            {"r.Upscaler.Mode", "read every frame"}, {"r.Upscaler.Quality", "per axis"},
            {"r.Upscaler.Sharpness", "FSR1"}, {"r.Upscaler.MipBias", "material textures"},
            {"r.Upscaler.FrameTimeMs", "0 = measured"}, {"r.Upscaler.DLSS.Preset", "K | J | L | M | Default"},
            {"r.Upscaler.FSR.Version", "Analytic"},
            {"r.RHI.PreferredBackend", "restart"}, {"r.Scalability.AutoDetected", "auto-detect"},
        };
        for (const Want& w : want) {
            eng::CVar* c = t.reg.find(w.name);
            REQUIRE_MESSAGE(c != nullptr, w.name);
            CHECK_MESSAGE(c->help().find(w.help) != std::string_view::npos, w.name, ": ", c->help());
        }
        CHECK(t.reg.find("r.ScreenPercentage")->getInt() == 100);
        CHECK_FALSE((t.reg.set("r.ScreenPercentage", "300", CVarSource::Console) &&
                     t.reg.find("r.ScreenPercentage")->getInt() == 300));
        CHECK(cvarValueSet("r.IBL.DiffuseMode").size() == 2);
        CHECK(cvarValueSet("r.AO.Mode").size() == 2);
        CHECK(cvarValueSet("r.Shadow.Filter").size() == 3);
        CHECK(cvarValueSet("r.Upscaler.Mode").size() == 7);
        CHECK(cvarValueSet("r.Upscaler.DLSS.Preset").size() == 5);
        CHECK(cvarValueSet("r.Upscaler.FSR.Version").size() == 3);
        CHECK(t.reg.find("r.Upscaler.Mode")->getString() == "None");
        CHECK(t.reg.find("r.Upscaler.Sharpness")->getFloat() == 0.2f);
        CHECK(t.reg.find("r.Upscaler.MipBias")->getFloat() == 1.0f);
        CHECK(t.reg.find("r.Upscaler.FrameTimeMs")->getFloat() == 0.0f);
        CHECK(t.reg.find("r.Upscaler.DLSS.Preset")->getString() == "K");
        CHECK(t.reg.find("r.Upscaler.FSR.Version")->getString() == "Analytic");
        CHECK(cvarValueSet("r.Test.Int").empty());
        CHECK(eng::hasFlag(t.reg.find("r.RHI.PreferredBackend")->flags(), eng::CVarFlags::RequiresRestart));
        CHECK(t.reg.find("r.RHI.PreferredBackend")->getString().empty());
        CHECK_FALSE(t.reg.find("r.Scalability.AutoDetected")->getBool());
        // the upscaler and backend cvars are in no group
        for (ScalabilityGroup g : kGroups) {
            for (int level = 0; level < kScalabilityLevels; ++level) {
                for (const auto& [name, value] : t.scal->row(g, level)) {
                    CHECK(name.rfind("r.Upscaler.", 0) != 0);
                    CHECK(name != "r.RHI.PreferredBackend");
                    CHECK(name != "r.Scalability.AutoDetected");
                }
            }
        }
    }

    TEST_CASE("sg.ShadowQuality=0 turns r.Shadow.Enable off unless a higher source set it") {
        {
            TestRegistry t;
            CHECK(t.reg.set("sg.ShadowQuality", "0", CVarSource::Console));
            CHECK_FALSE(t.reg.find("r.Shadow.Enable")->getBool());
            CHECK(t.reg.find("r.Shadow.Enable")->source() == CVarSource::Scalability);
            CHECK(t.reg.set("sg.ShadowQuality", "3", CVarSource::Console));
            CHECK(t.reg.find("r.Shadow.Enable")->getBool());
        }
        for (CVarSource higher : {CVarSource::ProjectIni, CVarSource::PlatformIni, CVarSource::UserIni,
                                  CVarSource::CommandLine, CVarSource::Code, CVarSource::Console}) {
            TestRegistry t;
            CHECK(t.reg.set("r.Shadow.Enable", "1", higher));
            CHECK(t.scal->setLevel(ScalabilityGroup::Shadow, 0, CVarSource::Console));
            CHECK(t.reg.find("r.Shadow.Enable")->getBool());
            CHECK(t.reg.find("r.Shadow.Enable")->source() == higher);
            CHECK_FALSE(t.reg.find("r.Shadow.PointLights")->getBool()); // the rest of the row applies
        }
    }

    TEST_CASE("setAll sets every group; the facade-style level reads back") {
        TestRegistry t;
        t.scal->setAll(1, CVarSource::Console);
        for (ScalabilityGroup g : kGroups) {
            CHECK(t.scal->level(g) == 1);
        }
        CHECK(t.reg.find("r.Lighting.MaxLights")->getInt() == 8);
        CHECK(t.reg.find("r.ScreenPercentage")->getInt() < 100);
        t.scal->setAll(3, CVarSource::Console);
        for (ScalabilityGroup g : kGroups) {
            for (const auto& [name, value] : t.scal->row(g, 3)) {
                CHECK_MESSAGE(sameValue(t.reg.find(name)->value(), value), name);
            }
        }
    }

    TEST_CASE("two registries keep separate tables and listeners") {
        TestRegistry a, b;
        CHECK(a.reg.set("sg.ShadowQuality", "0", CVarSource::Console));
        CHECK_FALSE(a.reg.find("r.Shadow.Enable")->getBool());
        CHECK(b.reg.find("r.Shadow.Enable")->getBool());
        a.scal->setRowEntry(ScalabilityGroup::Shadow, 1, "r.Shadow.MapResolution", "640");
        bool found = false;
        for (const auto& [k, v] : b.scal->row(ScalabilityGroup::Shadow, 1)) {
            found = found || (k == "r.Shadow.MapResolution" && v == "640");
        }
        CHECK_FALSE(found);
    }
}
