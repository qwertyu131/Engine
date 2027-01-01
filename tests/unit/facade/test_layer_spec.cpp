#include <doctest/doctest.h>

#include <engine/LayerSpec.h>

#include <clocale>
#include <string>
#include <string_view>
#include <utility>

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

// The replacement for std::from_chars runs only on a standard library without it, so it is called here directly (plan F13 Task 12).
TEST_CASE("the fallback for std::from_chars reads what std::from_chars reads") {
    const auto number = [](std::string_view s, auto v) -> std::pair<bool, decltype(v)> {
        const bool ok = eng::layer_spec_detail::parseNumberFallback(s, v);
        return {ok, v};
    };
    const auto check = [&] {
        CHECK(number("0.5", 0.0) == std::pair(true, 0.5));
        CHECK(number("-1.25e1", 0.0f) == std::pair(true, -12.5f));
        CHECK(number(".5", 0.0) == std::pair(true, 0.5));
        CHECK(number("0.1", 0.0) == std::pair(true, 0.1));
        CHECK(number("0.1", 0.0f) == std::pair(true, 0.1f));
        CHECK(number("1e-310", 0.0) == std::pair(true, 1e-310)); // denormal, a good number
        CHECK(number("1e-40", 0.0f) == std::pair(true, 1e-40f));
        for (const std::string value : {"", "x", "+1", " 1", "1 ", "0x1", "1e", "1,", "0,5", "1s", "--1", "1e999", "1e-999", ".", "-"}) {
            CAPTURE(value);
            CHECK(number(value, 7.0) == std::pair(false, 7.0)); // the value stays
            CHECK(number(value, 7.0f) == std::pair(false, 7.0f));
        }
    };
    check();

    // A host may set a locale with a decimal comma.
    const std::string before = std::setlocale(LC_ALL, nullptr);
    bool comma = false;
    for (const char* name : {"de_DE.UTF-8", "de-DE", "fr_FR.UTF-8"}) {
        comma = comma || (std::setlocale(LC_ALL, name) != nullptr && *std::localeconv()->decimal_point == ',');
    }
    if (comma) {
        check();
        CHECK(eng::parseLayerSpec("anim=0,time=0.5")->time == 0.5);
    } else {
        MESSAGE("NOT RUN: this system has no locale with a decimal comma");
    }
    std::setlocale(LC_ALL, before.c_str());
}

} // TEST_SUITE
