// 3D sound (plan F17 Task 5). Until that task: the neutral body answers.
#include <doctest/doctest.h>

#include "AudioTestUtil.h"

#include "audio/rt/Spatial.h"

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

TEST_SUITE_BEGIN("audio.spatial");

TEST_CASE("neutral body: every gain is 1") {
    const rt::SpatialResult r = rt::evaluateSpatial({}, {}, {}, 6);
    CHECK(r.gain == 1.0f);
    CHECK(r.pitch == 1.0f);
    CHECK(r.pan[5] == 1.0f);
    CHECK(r.pan[6] == 0.0f);
    CHECK(rt::attenuationGain({}, 50) == 1.0f);
    CHECK(rt::coneGain({}, {0, 0, 1}) == 1.0f);
    CHECK(rt::dopplerPitch({}, {}, 343, 1) == 1.0f);
}

TEST_SUITE_END();
