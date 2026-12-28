// Positive controls (plan F17 Task 11): what RealtimeSanitizer and ThreadSanitizer must report. In other builds this file is empty;
// CMakeLists.txt registers the suite only for these two.
#include <doctest/doctest.h>

#include "AudioTestUtil.h"

#include "audio/rt/Renderer.h"

#include <cstdlib>
#include <thread>

using namespace eng::audio;

TEST_SUITE_BEGIN("audio.sanitizer");

#ifdef __has_feature
#if __has_feature(realtime_sanitizer)
namespace {
struct MallocTap final : rt::IOutputTap {
    void* volatile sink = nullptr; // else a compiler may remove the call
    void write(const float*, uint32_t, uint32_t) noexcept override { sink = std::malloc(16); }
};
} // namespace

TEST_CASE("a malloc in the callback is reported") {
    rt::Counters counters;
    const auto renderer = std::make_unique<rt::Renderer>(rt::MixerDesc{.counters = &counters});
    MallocTap tap;
    REQUIRE(renderer->submit(std::vector<rt::Command>{rt::cmd::SetOutputTap{&tap}}));
    std::vector<float> out(2 * size_t{rt::kBlockFrames});
    renderer->render(out.data(), rt::kBlockFrames);
    CHECK(tap.sink != nullptr);
    std::free(tap.sink);
}
#endif
#if __has_feature(thread_sanitizer)
TEST_CASE("two threads that write one variable are reported") {
    int shared = 0;
    std::thread other([&] { ++shared; });
    ++shared;
    other.join();
    CHECK(shared > 0);
}
#endif
#endif

TEST_SUITE_END();
