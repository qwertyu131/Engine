// Renderer::setImageSize (plan F11 Task 8): the image in the top left part of the target, black beside and under it.
#include "FacadeTestUtil.h"

using namespace facade_test;

namespace {

eng::Image frame(Fixture& f) {
    REQUIRE(f.r->renderFrame().has_value());
    auto image = f.r->readback();
    REQUIRE(image.has_value());
    return std::move(*image);
}

// Pixels of the first width x height pixels of `whole` that differ from `part` by more than one step (the image goes through a
// texture first), and pixels outside of them that are not black.
void compare(const eng::Image& whole, const eng::Image& part) {
    size_t other = 0, lit = 0;
    for (uint32_t y = 0; y < whole.height; ++y) {
        for (uint32_t x = 0; x < whole.width; ++x) {
            const uint8_t* p = &whole.rgba8[(size_t(y) * whole.width + x) * 4];
            if (x < part.width && y < part.height) {
                const uint8_t* q = &part.rgba8[(size_t(y) * part.width + x) * 4];
                other += std::abs(p[0] - q[0]) > 1 || std::abs(p[1] - q[1]) > 1 || std::abs(p[2] - q[2]) > 1;
            } else {
                lit += p[0] != 0 || p[1] != 0 || p[2] != 0;
            }
        }
    }
    CHECK(other == 0);
    CHECK(lit == 0);
}

} // namespace

TEST_SUITE("renderer.image_size") {

TEST_CASE("a part of the target has the image that a target of that size has") {
    Fixture f = open(sample("Box"));
    // The direct path, then the HDR path with a render size of its own.
    for (const char* percentage : {"100", "50"}) {
        CAPTURE(percentage);
        REQUIRE(f.r->settings().set("r.ScreenPercentage", percentage));
        f.r->setImageSize(0, 0);
        f.r->resize(200, 150);
        const eng::Image alone = frame(f);
        REQUIRE(alone.width == 200);
        const eng::PickRay ray = f.r->pixelRay(20.5f, 30.5f);

        f.r->resize(300, 280);
        f.r->setImageSize(200, 150);
        const eng::Image part = frame(f);
        REQUIRE(part.width == 300);
        REQUIRE(part.height == 280);
        compare(part, alone);
        CHECK(f.r->pixelRay(20.5f, 30.5f).direction == ray.direction);
        CHECK(f.r->frameStats().renderWidth == (std::string(percentage) == "50" ? 100u : 200u));

        // It stays through a new size of the target, and never goes over its edge.
        f.r->resize(200, 100);
        const eng::Image low = frame(f);
        f.r->setImageSize(0, 0);
        const eng::Image whole = frame(f);
        CHECK(low.rgba8 == whole.rgba8);
    }
    REQUIRE(f.r->settings().set("r.ScreenPercentage", "100"));
    done(f);
}

TEST_CASE("a built-in scene and no scene at all") {
    for (const bool builtin : {true, false}) {
        CAPTURE(builtin);
        eng::RendererDesc d = g_desc;
        d.width = 200;
        d.height = 150;
        auto r = eng::Renderer::create(d);
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        Fixture f{std::move(*r), {}, {}, {}};
        if (builtin) { // the cube has no pipeline for tier 0
            auto a = f.r->loadAsset(f.r->caps().tier == 0 ? "builtin:pbr-spheres" : "builtin:textured-cube");
            REQUIRE(a.has_value());
            REQUIRE(f.r->instantiate(*a).has_value());
        }
        const eng::Image alone = frame(f);
        f.r->resize(300, 200);
        f.r->setImageSize(200, 150);
        compare(frame(f), alone);
        done(f);
    }
}

} // TEST_SUITE
