// Plan F5 Task 6: settings::suggestLevel (engine/settings/AutoDetect.h), the scalability auto-detect mapping. The
// threshold table at PI 100 / 80 / 79.9 / 50 / 25 / 24.9, the tier-0 and software clamps, and every Review Focus 5
// input (0 ms, negative, NaN, Inf, 10^6 ms, a WARP device, a T0 device with a fast timing): a deterministic level in
// 0..3 (never 4, never above the caps limit), a non-empty reason, and no exception.
#include "settings/AutoDetect.h"

#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <string>
#include <vector>

using eng::AutoDetectInput;
using eng::AutoDetectResult;
using eng::settings::kAutoDetectReferenceMs;
using eng::settings::benchmarkMs;
using eng::settings::suggestLevel;

namespace {

// The timing that gives performance index `pi` on a T2 hardware device.
AutoDetectResult atPi(double pi, int tier = 2, bool software = false) {
    AutoDetectInput in;
    in.tier = tier;
    in.software = software;
    in.gpuMsPerFrame = kAutoDetectReferenceMs * 100.0 / pi;
    return suggestLevel(in);
}

AutoDetectResult atMs(double ms, int tier = 2, bool software = false) {
    AutoDetectInput in;
    in.tier = tier;
    in.software = software;
    in.gpuMsPerFrame = ms;
    return suggestLevel(in);
}

bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

} // namespace

TEST_SUITE("settings.autodetect") {
    TEST_CASE("the reference constant is a measured positive time") {
        CHECK(std::isfinite(kAutoDetectReferenceMs));
        CHECK(kAutoDetectReferenceMs > 0.0);
    }

    TEST_CASE("threshold table: PI >= 80 -> 3, >= 50 -> 2, >= 25 -> 1, else 0") {
        CHECK(atPi(100.0).level == 3);
        CHECK(atPi(80.0).level == 3);
        CHECK(atPi(79.9).level == 2);
        CHECK(atPi(50.0).level == 2);
        CHECK(atPi(49.9).level == 1);
        CHECK(atPi(25.0).level == 1);
        CHECK(atPi(24.9).level == 0);
        CHECK(atPi(1000.0).level == 3); // much faster than the reference: still Epic, Cinematic is never suggested
        const AutoDetectResult r = atPi(100.0);
        CHECK(r.gpuMsPerFrame == doctest::Approx(kAutoDetectReferenceMs));
        CHECK(has(r.reason, "PI"));
    }

    TEST_CASE("clamps: tier 0 -> at most 1, software -> 0") {
        CHECK(atPi(100.0, 0).level == 1); // Review Focus 5: a T0 device with a fast timing
        CHECK(has(atPi(100.0, 0).reason, "tier 0"));
        CHECK(atPi(10.0, 0).level == 0);  // below the clamp: unchanged
        CHECK(atPi(100.0, 1).level == 3);
        CHECK(atPi(100.0, 2, true).level == 0); // Review Focus 5: a WARP device
        CHECK(has(atPi(100.0, 2, true).reason, "software"));
        CHECK(atPi(100.0, 0, true).level == 0);
    }

    TEST_CASE("Review Focus 5: odd timings give a deterministic, documented level") {
        const double inf = std::numeric_limits<double>::infinity();
        const double nan = std::numeric_limits<double>::quiet_NaN();
        for (const double ms : {0.0, -1.0, -inf, inf, nan}) {
            CAPTURE(ms);
            const AutoDetectResult r = atMs(ms);
            CHECK(r.level == 1);
            CHECK(has(r.reason, "benchmark invalid"));
            CHECK(atMs(ms).level == r.level); // deterministic
            CHECK(atMs(ms, 0).level == 1);    // tier 0 clamp: still 1
            CHECK(atMs(ms, 2, true).level == 0); // the software clamp applies last
        }
        const AutoDetectResult slow = atMs(1e6);
        CHECK(slow.level == 0);
        CHECK(slow.gpuMsPerFrame == 1e6);
        for (int tier = 0; tier <= 2; ++tier) {
            for (const bool sw : {false, true}) {
                for (const double ms : {1e-9, 0.01, 1.0, 10.0, 1e6, nan, inf, -5.0, 0.0}) {
                    const AutoDetectResult r = atMs(ms, tier, sw);
                    CHECK(r.level >= 0);
                    CHECK(r.level <= 3);
                    CHECK(r.level <= (sw ? 0 : tier == 0 ? 1 : 3));
                    CHECK_FALSE(r.reason.empty());
                }
            }
        }
    }

    // F5 Task 6 review fix: the benchmark statistic is the median of the timed frames, so one hiccup (a 3 ms frame
    // among 0.15 ms frames moved the old mean by 0.1 ms and dropped a level) does not change the level.
    TEST_CASE("benchmarkMs: the median of the timed frames, robust to one hiccup") {
        std::vector<double> frames(30, 0.15);
        frames[7] = 3.0; // one hiccup
        CHECK(benchmarkMs(frames) == doctest::Approx(0.15));
        CHECK(benchmarkMs({0.3, 0.1, 0.2}) == doctest::Approx(0.2));
        CHECK(benchmarkMs({0.4, 0.1, 0.2, 0.3}) == doctest::Approx(0.25)); // even count: mean of the middle two
        CHECK(benchmarkMs({}) == 0.0);                                    // no frames: 0 = "benchmark invalid"
        AutoDetectInput in;
        in.gpuMsPerFrame = benchmarkMs(frames);
        frames[7] = 0.15;
        AutoDetectInput clean;
        clean.gpuMsPerFrame = benchmarkMs(frames);
        CHECK(suggestLevel(in).level == suggestLevel(clean).level);
    }
}
