// Queue, callback guard, block loop, meter (plan F17 Task 1).
#include <doctest/doctest.h>

#include "AudioTestUtil.h"

#include "audio/rt/FrameRing.h"
#include "audio/rt/Guard.h"
#include "audio/rt/Meter.h"
#include "core/Log.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <thread>

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

TEST_SUITE_BEGIN("audio.rt");

namespace {
// Waiting for the other thread: spin for a moment before a yield. On a machine at 100 % CPU each change from one thread to the other
// still costs up to 0.2 s, and a queue of n items needs one per n items. So the long runs below use large queues, and the small
// queues get short runs: about 200 changes in all.
class Wait {
public:
    void once() {
        if (++spins_ % 4096 == 0) {
            std::this_thread::yield();
        }
    }

private:
    uint32_t spins_ = 0;
};
} // namespace

TEST_CASE("queue: 10 million items, two threads, order kept, full means false" * doctest::skip(!kThreads)) {
    constexpr uint64_t kItems = 10'000'000;
    auto big = std::make_unique<rt::Spsc<uint64_t, 262144>>();
    auto queue = std::make_unique<rt::Spsc<uint64_t, 4096>>();
    std::thread producer([&] {
        Wait wait;
        for (uint64_t i = 0; i < kItems;) {
            if (big->push(i)) {
                ++i;
            } else {
                wait.once();
            }
        }
    });
    uint64_t next = 0, wrong = 0;
    Wait wait;
    while (next < kItems) {
        uint64_t v = 0;
        if (big->pop(v)) {
            wrong += v != next;
            ++next;
        } else {
            wait.once();
        }
    }
    producer.join();
    CHECK(wrong == 0);
    uint64_t v = 0;
    CHECK_FALSE(big->pop(v));

    size_t pushed = 0;
    while (pushed < 5000 && queue->push(pushed)) {
        ++pushed;
    }
    CHECK(pushed == 4096);
    CHECK(queue->size() == 4096);
    REQUIRE(queue->pop(v));
    CHECK(queue->push(1));
    CHECK_FALSE(queue->push(1));
}

TEST_CASE("queue: a group arrives whole or not at all") {
    rt::Spsc<int, 8> queue;
    const std::vector<int> five{1, 2, 3, 4, 5};
    CHECK(queue.pushAll(five));
    CHECK_FALSE(queue.pushAll(five));
    CHECK(queue.size() == 5);
    int v = 0;
    for (int i = 1; i <= 2; ++i) {
        REQUIRE(queue.pop(v));
        CHECK(v == i);
    }
    CHECK(queue.pushAll(five)); // over the end of the array
    for (int want : {3, 4, 5, 1, 2, 3, 4, 5}) {
        REQUIRE(queue.pop(v));
        CHECK(v == want);
    }
    CHECK(queue.size() == 0);
}

namespace {
template <size_t Capacity>
uint32_t wrongGroups(uint32_t kGroups) {
    auto queue = std::make_unique<rt::Spsc<uint32_t, Capacity>>();
    std::thread producer([&] {
        Wait wait;
        for (uint32_t g = 0; g < kGroups;) {
            const std::vector<uint32_t> group(1 + g % 7, g);
            if (queue->pushAll(group)) {
                ++g;
            } else {
                wait.once();
            }
        }
    });
    uint32_t expected = 0, wrong = 0;
    Wait wait;
    while (expected < kGroups) {
        const size_t n = queue->size(); // the snapshot of Renderer::applyCommands
        size_t seen = 0;
        while (seen < n) {
            uint32_t v = 0;
            for (uint32_t k = 0; k < 1 + expected % 7; ++k, ++seen) {
                wrong += seen >= n || !queue->pop(v) || v != expected;
            }
            ++expected;
        }
        if (n == 0) {
            wait.once();
        }
    }
    producer.join();
    return wrong;
}
} // namespace

TEST_CASE("queue: two threads never see a part of a group" * doctest::skip(!kThreads)) {
    CHECK(wrongGroups<4096>(50'000) == 0);
    CHECK(wrongGroups<64>(500) == 0);
}

namespace {
uint32_t wrongFrames(uint32_t capacity, uint32_t kFrames) { // kFrames: exact as float
    rt::FrameRing shared(capacity, 1);
    std::thread producer([&] {
        Wait wait;
        std::vector<float> piece(41);
        for (uint32_t sent = 0; sent < kFrames;) {
            const uint32_t count = std::min(kFrames - sent, 1 + sent % 41);
            for (uint32_t i = 0; i < count; ++i) {
                piece[i] = static_cast<float>(sent + i);
            }
            const auto taken = static_cast<uint32_t>(shared.write(piece.data(), count));
            sent += taken;
            if (taken == 0) {
                wait.once();
            }
        }
    });
    uint32_t next = 0, wrong = 0;
    Wait wait;
    while (next < kFrames) {
        float piece[64];
        const size_t count = shared.read(piece, 64);
        for (size_t i = 0; i < count; ++i) {
            wrong += piece[i] != static_cast<float>(next++);
        }
        if (count == 0) {
            wait.once();
        }
    }
    producer.join();
    return wrong;
}
} // namespace

TEST_CASE("frame ring: exact capacity, any piece size, order kept") {
    rt::FrameRing ring(480, 2);
    std::vector<float> in(2 * 600), out(2 * 600, -1.0f);
    for (size_t i = 0; i < in.size(); ++i) {
        in[i] = static_cast<float>(i);
    }
    CHECK(ring.write(in.data(), 600) == 480);
    CHECK(ring.write(in.data(), 1) == 0);
    CHECK(ring.available() == 480);
    CHECK(ring.read(out.data(), 100) == 100);
    CHECK(ring.write(in.data() + 2 * 480, 120) == 100); // over the end of the memory
    CHECK(ring.read(out.data() + 2 * 100, 600) == 480);
    CHECK(ring.read(out.data(), 1) == 0);
    CHECK(std::equal(out.begin(), out.begin() + 2 * 580, in.begin()));
    CHECK(out[2 * 580] == -1.0f);
    if (eng::jobs::kThreads) { // a second thread writes
        CHECK(wrongFrames(4099, 200'000) == 0);
        CHECK(wrongFrames(97, 3'000) == 0);
    }
}

TEST_CASE("the guard sees an allocation, a mutex wait is caught by the text check") {
    // The text check: test_rt_sources_use_no_banned_word in tests/unit/scripts/test_audio_isolation.py.
    CHECK_FALSE(rt::CallbackScope::active());
    uint64_t allocations = 0, afterFree = 0, logLines = 0;
    {
        rt::CallbackScope s;
        CHECK(rt::CallbackScope::active());
        const uint64_t before = testAllocationsInCallback(); // doctest itself may allocate
        auto p = std::make_unique<int>(1);
        [[maybe_unused]] static int* volatile sink; // else a compiler may remove the pair
        sink = p.get();
        allocations = testAllocationsInCallback() - before;
        p.reset();
        afterFree = testAllocationsInCallback() - before;
        const uint64_t linesBefore = testLogLinesInCallback();
        ENG_LOG_WARN("in the callback");
        logLines = testLogLinesInCallback() - linesBefore;
    }
    CHECK(allocations == 1);
    CHECK(afterFree == 2);
    CHECK(logLines == 1);
    const uint64_t outside = testAllocationsInCallback();
    CHECK_FALSE(rt::CallbackScope::active());
    auto q = std::make_unique<int>(2);
    CHECK(testAllocationsInCallback() == outside);
}

TEST_CASE("the counters start at 0 in each case") {
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
    CHECK(testLog().empty());
}

namespace {
struct CountingTap final : rt::IOutputTap {
    uint32_t blocks = 0, wrong = 0;
    void write(const float*, uint32_t frames, uint32_t channels) noexcept override {
        ++blocks;
        wrong += frames != rt::kBlockFrames || channels != 2 || !rt::CallbackScope::active();
    }
};
} // namespace

TEST_CASE("block loop: any request size, commands at block starts, pointers come back") {
    rt::Counters counters;
    const auto owner = std::make_unique<rt::Renderer>(rt::MixerDesc{.counters = &counters});
    rt::Renderer& renderer = *owner;
    CountingTap first, second;
    std::vector<float> out(2 * 1000, 7.0f);

    REQUIRE(renderer.submit(std::vector<rt::Command>{rt::cmd::SetOutputTap{&first}}));
    renderer.render(out.data(), 1);
    CHECK(first.blocks == 1);
    renderer.render(out.data() + 2, 127); // the rest of the block
    CHECK(first.blocks == 1);
    CHECK(renderer.clock() == 128);
    renderer.render(out.data() + 2 * 128, 872); // 6 blocks and 104 frames
    CHECK(first.blocks == 8);
    CHECK(renderer.clock() == 1000);
    CHECK(std::ranges::all_of(out, [](float v) { return v == 0.0f; }));

    rt::EngineEvent event;
    CHECK_FALSE(renderer.popEvent(event));
    REQUIRE(renderer.submit(std::vector<rt::Command>{rt::cmd::SetOutputTap{&second}}));
    renderer.render(out.data(), 24); // still the old block
    CHECK_FALSE(renderer.popEvent(event));
    renderer.render(out.data(), 1);
    REQUIRE(renderer.popEvent(event));
    CHECK(std::get<rt::evt::TapReleased>(event).tap == &first);
    CHECK(first.blocks == 8);
    CHECK(second.blocks == 1);

    REQUIRE(renderer.submit(std::vector<rt::Command>{rt::cmd::SetOutputTap{nullptr}}));
    renderer.applyCommands(); // without rendering
    REQUIRE(renderer.popEvent(event));
    CHECK(std::get<rt::evt::TapReleased>(event).tap == &second);
    CHECK(renderer.clock() == 1025);
    CHECK(first.wrong + second.wrong == 0);
    CHECK(testAllocationsInCallback() == 0);
    CHECK(counters.renderNsPeak.load() > 0);
}

TEST_CASE("meter: peak and rms of the last 50 ms") {
    rt::Meter meter;
    meter.prepare(48000, 2);
    CHECK(meter.level().peak == 0.0f);
    std::vector<float> sine(2 * 4800);
    for (size_t i = 0; i < 4800; ++i) {
        sine[2 * i] = sine[2 * i + 1] = 0.5f * static_cast<float>(std::sin(2 * std::numbers::pi * 440 * double(i) / 48000));
    }
    for (size_t at = 0; at < 4800;) { // odd pieces
        const size_t part = std::min<size_t>(4800 - at, 113);
        meter.process(sine.data() + 2 * at, static_cast<uint32_t>(part));
        at += part;
    }
    CHECK(meter.level().peak == doctest::Approx(0.5).epsilon(0.002));
    CHECK(meter.level().rms == doctest::Approx(0.353553).epsilon(0.005));

    const std::vector<float> silence(2 * 2400, 0.0f);
    meter.process(silence.data(), 1200);
    CHECK(meter.level().rms == doctest::Approx(0.25).epsilon(0.01)); // half of the window
    meter.process(silence.data(), 2400);
    CHECK(meter.level().peak == 0.0f);
    CHECK(meter.level().rms == 0.0f);

    meter.prepare(48000, 1);
    const std::vector<float> one(480, -1.0f); // a window that is not full yet
    meter.process(one.data(), 480);
    CHECK(meter.level().peak == 1.0f);
    CHECK(meter.level().rms == doctest::Approx(1.0));
}

TEST_SUITE_END();
