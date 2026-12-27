// Effects and ducking (plan F17 Task 4). Until that task: the neutral body answers.
#include <doctest/doctest.h>

#include "AudioTestUtil.h"

#include "audio/rt/fx/Biquad.h"
#include "audio/rt/fx/Delay.h"
#include "audio/rt/fx/Dynamics.h"
#include "audio/rt/fx/Reverb.h"

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

TEST_SUITE_BEGIN("audio.fx");

TEST_CASE("neutral body: effects pass the signal, ducking is 1, the limiter has no delay") {
    const std::vector<float> signal{0.25f, -0.5f, 2.0f, 1.0f};
    for (const EffectDesc& desc : {EffectDesc{FilterDesc{}}, EffectDesc{DelayDesc{}}, EffectDesc{ReverbDesc{}},
                                   EffectDesc{CompressorDesc{}}, EffectDesc{LimiterDesc{}}}) {
        auto effect = rt::makeEffect(desc, 48000, 2);
        REQUIRE(effect);
        std::vector<float> x = signal;
        effect->process(x.data(), 2, 2);
        CHECK(x == signal);
    }
    rt::BiquadState state;
    CHECK(state.step(rt::biquadCoefficients({}, 48000), 0.5f) == 0.5f);
    rt::Ducker ducker;
    ducker.set(DuckDesc{});
    CHECK(ducker.gain(1.0f) == 1.0f);
    CHECK(rt::limiterDelayFrames(48000) == 0);
    auto a = Audio::create({.output = Output::Offline});
    CHECK((*a)->addEffect({}, ReverbDesc{}).error().message == "audio: not built yet (F17 Task 4)");
}

TEST_SUITE_END();
