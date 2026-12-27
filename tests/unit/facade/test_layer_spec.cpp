#include <doctest/doctest.h>

#include <engine/LayerSpec.h>

#include <string>

// The numbers of --layer, on every standard library (plan F13 Task 3: std::from_chars without float and double).
TEST_SUITE("layer_spec") {

TEST_CASE("parseLayerSpec: time and weight") {
    const auto spec = eng::parseLayerSpec("anim=walk,time=-1.25e1,weight=.5,loop=0");
    REQUIRE(spec.has_value());
    CHECK(spec->anim == "walk");
    CHECK(spec->time == -12.5);
    CHECK(spec->weight == 0.5f);
    CHECK_FALSE(spec->loop);
    CHECK(eng::parseLayerSpec("anim=0,time=0.1")->time == 0.1);
    CHECK(eng::parseLayerSpec("anim=0,weight=0.1")->weight == 0.1f);
}

TEST_CASE("parseLayerSpec: what is not a whole number is refused") {
    for (const std::string value : {"", "x", "+1", " 1", "1 ", "0x1", "1e", "1,", "1s", "--1", "inf", "nan", "1e999", "."}) {
        CAPTURE(value);
        CHECK_FALSE(eng::parseLayerSpec("anim=0,time=" + value).has_value());
        CHECK_FALSE(eng::parseLayerSpec("anim=0,weight=" + value).has_value());
    }
    CHECK(eng::parseLayerSpec("anim=0,time=x").error() == "bad value 'x' for time (a finite number of seconds)");
    CHECK(eng::parseLayerSpec("anim=0,weight=2").error() == "bad value '2' for weight (a number in [0, 1])");
}

} // TEST_SUITE
