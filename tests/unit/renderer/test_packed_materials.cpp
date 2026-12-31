// LAYER and TRANS materials on the targets with packed texture slots (plan F10 Task 14, step 3): the picture of WebGPU and
// OpenGL ES against that of D3D11, which has one register per slot. Tier 1 is compared with feature level 11, OpenGL ES 3.0 with
// 10_0. The .hdr environment and the sheen albedo table are on, so iblLutTexture is compared too.
//
//   renderer_packed_materials_tests --backend=webgpu|gles-es320|gles-es300 [doctest options]
//                                                                    (ctest unit.renderer.packed_materials.<backend>)
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "Compare.h"
#include "RendererTestMain.h"

using namespace facade_test;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_packed_materials_tests", {"webgpu", "gles-es320", "gles-es300"}, g_desc);
}

namespace {

struct Asset {
    const char* name;
    const char* row;
};
constexpr Asset kAssets[] = {{"ClearCoatTest", "KHR_materials_clearcoat"},
                             {"SheenCloth", "KHR_materials_sheen"},
                             {"SheenChair", "KHR_materials_sheen"},
                             {"IridescenceMetallicSpheres", "KHR_materials_iridescence"},
                             {"AnisotropyStrengthTest", "KHR_materials_anisotropy"},
                             {"TransmissionTest", "KHR_materials_transmission"},
                             {"DispersionTest", "KHR_materials_dispersion"},
                             {"DiffuseTransmissionTeacup", "KHR_materials_diffuse_transmission"},
                             {"ToyCar", "KHR_materials_clearcoat"}};

eng::golden::Image draw(const eng::RendererDesc& desc, const Asset& a, std::string& row) {
    const eng::RendererDesc before = g_desc;
    g_desc = desc;
    Fixture f = open(sample(a.name));
    g_desc = before;
    REQUIRE(f.r->settings().set("r.Background", "Environment"));
    const eng::Image image = render(f);
    for (const eng::FeatureStatus& s : f.r->sceneInfo(f.scene).features) {
        if (s.feature == a.row) {
            row = std::string(s.state == eng::FeatureState::On ? "ON" : s.state == eng::FeatureState::Fallback ? "FALLBACK" : "OFF") +
                  " " + s.detail;
        }
    }
    done(f);
    return {int(image.width), int(image.height), 4, image.rgba8};
}

} // namespace

TEST_CASE("the packed slots give the picture of one register per slot") {
    eng::RendererDesc d3d11 = g_desc;
    d3d11.backend = eng::rhi::Backend::D3D11;
    d3d11.d3d11FeatureLevelCap = g_desc.glesVersionCap == 300 ? 0xa000 : 0;
    d3d11.glesVersionCap = 0;
    for (const Asset& a : kAssets) {
        CAPTURE(a.name);
        std::string row, want;
        const eng::golden::Image image = draw(g_desc, a, row), reference = draw(d3d11, a, want);
        CHECK(row == want);
        const bool copy = g_desc.glesVersionCap == 300 && (std::string_view(a.name) == "TransmissionTest" || std::string_view(a.name) == "DispersionTest");
        CHECK(row.starts_with(copy ? "FALLBACK " : "ON ")); // T0: the screen copy without mips
        CHECK(row.find("dropped") == std::string::npos);
        const auto r = eng::golden::compare(image, reference);
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error()));
        MESSAGE(std::string(a.name) << ": mean FLIP " << r->flipMean << ", " << row);
        CHECK(r->flipMean <= 0.01);
    }
}
