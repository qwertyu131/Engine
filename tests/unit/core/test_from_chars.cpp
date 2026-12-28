#include <doctest/doctest.h>

#include "compat/FromChars.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

using eng::compat::fromChars;
using eng::compat::fromCharsFallback;

namespace {

struct Row {
    const char* text;
    size_t used; // 0: no number
    double value;
};

const Row kRows[] = {
    {"0", 1, 0.0}, {"-0", 2, -0.0}, {"1.5", 3, 1.5}, {"-2.25x", 5, -2.25}, {".5", 2, 0.5}, {"5.", 2, 5.0},
    {"1e3", 3, 1000.0}, {"1E-2", 4, 0.01}, {"2.5e+1", 6, 25.0}, {"7e", 1, 7.0}, {"7e+", 1, 7.0}, {"1,5", 1, 1.0},
    {"0x10", 1, 0.0}, {"0.1", 3, 0.1}, {"16777217", 8, 16777217.0}, {"3.4028234e38", 12, 3.4028234e38},
    {"1e-310", 6, 1e-310}, {"", 0, 0}, {"-", 0, 0}, {".", 0, 0}, {"+1", 0, 0}, {" 1", 0, 0}, {"e5", 0, 0}, {"abc", 0, 0},
    {"--1", 0, 0},
};

} // namespace

TEST_SUITE("from_chars") {

TEST_CASE_TEMPLATE("fromChars and its fallback follow the grammar of std::chars_format::general", T, float, double) {
    using Parse = std::from_chars_result (*)(const char*, const char*, T&);
    for (const Parse parse : {Parse(&fromChars<T>), Parse(&fromCharsFallback<T>)}) {
        for (const Row& r : kRows) {
            if (std::is_same_v<T, float> && std::string_view(r.text) == "1e-310") {
                continue; // below the range of float, see the next test case
            }
            CAPTURE(r.text);
            T v = T(-77);
            const auto [p, ec] = parse(r.text, r.text + std::strlen(r.text), v);
            CHECK(static_cast<size_t>(p - r.text) == r.used);
            CHECK((ec == std::errc{}) == (r.used > 0));
            CHECK(v == (r.used > 0 ? static_cast<T>(r.value) : T(-77))); // unchanged without a number
            if (r.used > 0) {
                CHECK(std::signbit(v) == std::signbit(r.value));
            }
        }
    }
}

TEST_CASE_TEMPLATE("fromChars and its fallback: infinity, NaN and values out of range", T, float, double) {
    using Parse = std::from_chars_result (*)(const char*, const char*, T&);
    for (const Parse parse : {Parse(&fromChars<T>), Parse(&fromCharsFallback<T>)}) {
        const auto run = [&](std::string_view s, T& v) { return parse(s.data(), s.data() + s.size(), v); };
        T v{};
        CHECK(run("inf", v).ec == std::errc{});
        CHECK(v == std::numeric_limits<T>::infinity());
        CHECK(run("-INFINITY", v).ec == std::errc{});
        CHECK(v == -std::numeric_limits<T>::infinity());
        CHECK(run("nan", v).ec == std::errc{});
        CHECK(std::isnan(v));
        // nan(n-char-sequence): the brackets belong to the text only when the sequence is closed and has no other character.
        const std::pair<std::string_view, size_t> nans[] = {{"nan(ab_1)x", 9}, {"-NaN()", 6}, {"nan(", 3},
                                                            {"nan(ab", 3},     {"nan(a-b)", 3}, {"nanx", 3}};
        for (const auto& n : nans) {
            const std::string text(n.first);
            CAPTURE(text);
            v = T{};
            const auto [p, ec] = run(text, v);
            CHECK(ec == std::errc{});
            CHECK(static_cast<size_t>(p - text.data()) == n.second);
            CHECK(std::isnan(v));
        }
        const std::string_view big = "1e400", small = "-1e-400";
        CHECK(run(big, v).ec == std::errc::result_out_of_range);
        CHECK(run(big, v).ptr == big.data() + big.size());
        CHECK(run(small, v).ec == std::errc::result_out_of_range);
    }
}

TEST_CASE("the fallback reads only up to the end that it gets") {
    const std::string_view text = "12345";
    double v = 0.0;
    const auto [p, ec] = fromCharsFallback(text.data(), text.data() + 2, v);
    CHECK(ec == std::errc{});
    CHECK(p == text.data() + 2);
    CHECK(v == 12.0);
}

} // TEST_SUITE
