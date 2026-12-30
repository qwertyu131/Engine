// The main of audio_unit_tests, and what it counts below a CallbackScope: allocations (operator new / delete and miniaudio's
// allocator) and log lines.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "AudioTestUtil.h"

#include "audio/rt/Guard.h"
#include "audio/third_party/Miniaudio.h"
#include "core/CVar.h"
#include "core/Log.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <new>

#ifdef __has_feature
#if __has_feature(thread_sanitizer)
#define ENG_TEST_TSAN 1
#include <sanitizer/allocator_interface.h>
#endif
#endif

namespace {

std::atomic<uint64_t> allocations{0};
std::atomic<uint64_t> logLines{0};
std::mutex logMutex;
std::vector<std::string> logText;

void count(std::atomic<uint64_t>& counter) noexcept {
    if (eng::audio::rt::CallbackScope::active()) {
        counter.fetch_add(1, std::memory_order_relaxed);
    }
}

void* allocate(size_t size) noexcept {
    count(allocations);
    return std::malloc(size ? size : 1);
}
void release(void* p) noexcept {
    if (p) {
        count(allocations);
        std::free(p);
    }
}

#ifndef ENG_TEST_TSAN
void* allocateAligned(size_t size, std::align_val_t alignment) noexcept {
    count(allocations);
    const auto a = static_cast<size_t>(alignment);
#ifdef _MSC_VER
    return _aligned_malloc(size ? size : 1, a);
#else
    return std::aligned_alloc(a, (size + a - 1) / a * a + (size ? 0 : a));
#endif
}
void releaseAligned(void* p) noexcept {
    if (p) {
        count(allocations);
#ifdef _MSC_VER
        _aligned_free(p);
#else
        std::free(p);
#endif
    }
}

void* orThrow(void* p) {
    if (!p) {
        throw std::bad_alloc();
    }
    return p;
}
#endif

} // namespace

#ifdef ENG_TEST_TSAN
// The runtime of ThreadSanitizer has these operators itself, and a second set does not link. It calls these for every allocation.
[[maybe_unused]] const int hooked = __sanitizer_install_malloc_and_free_hooks(
    [](const volatile void*, size_t) { count(allocations); }, [](const volatile void*) { count(allocations); });
// miniaudio's own race (CI run 52496465340): when the signal of an earlier stop is still set, ma_device_stop does not wait
// (~Device in MaBackend.cpp), and it clears the counters of the device's buffer while the thread of the device writes them.
// audio.device makes that signal on purpose; the library starts no device twice, so it does not meet an earlier stop. race_top:
// only accesses in that function itself, not in what it calls.
extern "C" const char* __tsan_default_suppressions() {
    return "race_top:ma_device_stop\n";
}
#else
// The array and nothrow forms of the standard library call these.
void* operator new(size_t size) { return orThrow(allocate(size)); }
void* operator new(size_t size, std::align_val_t a) { return orThrow(allocateAligned(size, a)); }
void operator delete(void* p) noexcept { release(p); }
void operator delete(void* p, size_t) noexcept { release(p); }
void operator delete(void* p, std::align_val_t) noexcept { releaseAligned(p); }
void operator delete(void* p, size_t, std::align_val_t) noexcept { releaseAligned(p); }
#endif

namespace eng::audio::test {

uint64_t testAllocationsInCallback() {
    return allocations.load();
}
uint64_t testLogLinesInCallback() {
    return logLines.load();
}
std::vector<std::string> testLog() {
    const std::lock_guard lock(logMutex);
    return logText;
}
size_t testLogCount(std::string_view part) {
    size_t n = 0;
    for (const std::string& line : testLog()) {
        n += line.contains(part);
    }
    return n;
}
void makeExact() {
    registerCVars();
    CVarRegistry::get().set("au.Limiter", "0", CVarSource::Code);
}

namespace {

void resetTestState() {
    registerCVars();
    std::vector<std::string> names;
    CVarRegistry::get().forEach([&](const CVar& c) {
        if (c.name().starts_with("au.")) {
            names.emplace_back(c.name());
        }
    });
    for (const std::string& name : names) {
        CVarRegistry::get().reset(name);
    }
    log::setLevel(log::Level::Info);
    log::setSink([](log::Level level, std::string_view text) {
        count(logLines);
        std::string line = std::string(log::levelName(level)) + ": " + std::string(text);
        std::fprintf(stderr, "%s\n", line.c_str());
        const std::lock_guard lock(logMutex);
        logText.push_back(std::move(line));
    });
    miniaudioAllocations() = {
        .pUserData = nullptr,
        .onMalloc = [](size_t size, void*) { return allocate(size); },
        .onRealloc =
            [](void* p, size_t size, void*) {
                count(allocations);
                return std::realloc(p, size);
            },
        .onFree = [](void* p, void*) { release(p); },
    };
    {
        const std::lock_guard lock(logMutex);
        logText.clear();
    }
    allocations = 0;
    logLines = 0;
}

struct CaseReset final : doctest::IReporter {
    explicit CaseReset(const doctest::ContextOptions&) {}
    void report_query(const doctest::QueryData&) override {}
    void test_run_start() override {}
    void test_run_end(const doctest::TestRunStats&) override {}
    void test_case_start(const doctest::TestCaseData&) override { resetTestState(); }
    void test_case_reenter(const doctest::TestCaseData&) override { resetTestState(); } // the next SUBCASE
    void test_case_end(const doctest::CurrentTestCaseStats&) override {}
    void test_case_exception(const doctest::TestCaseException&) override {}
    void subcase_start(const doctest::SubcaseSignature&) override {}
    void subcase_end() override {}
    void log_assert(const doctest::AssertData&) override {}
    void log_message(const doctest::MessageData&) override {}
    void test_case_skipped(const doctest::TestCaseData&) override {}
};
REGISTER_LISTENER("audio.reset", 1, CaseReset);

} // namespace
} // namespace eng::audio::test
