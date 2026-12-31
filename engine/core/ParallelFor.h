#pragma once
// A loop over the hardware threads that returns when every iteration has run (first in renderer/IblCpu.cpp).
#include "JobSystem.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace eng {

// Runs fn(i) for i in [0, n), in any order, on this thread and at most n - 1 others that end before the call returns.
// maxThreads: at most so many, this one included; 0 = one per hardware thread. fn must not throw. With fewer threads than
// asked for (the system gives no more, or the build has none: jobs::kThreads) the rest do the work.
template <class Fn>
void parallelFor(uint32_t n, uint32_t maxThreads, Fn&& fn) {
    const uint32_t limit = maxThreads == 0 ? std::thread::hardware_concurrency() : maxThreads;
    const uint32_t workers = jobs::kThreads ? std::max(1u, std::min(n, limit)) : 1u;
    std::atomic<uint32_t> next{0};
    const auto run = [&] {
        for (uint32_t i = next++; i < n; i = next++) {
            fn(i);
        }
    };
    std::vector<std::thread> threads;
    threads.reserve(workers - 1);
    try {
        for (uint32_t t = 1; t < workers; ++t) {
            threads.emplace_back(run);
        }
    } catch (const std::system_error&) {
    }
    run();
    for (std::thread& t : threads) {
        t.join();
    }
}

template <class Fn>
void parallelFor(uint32_t n, Fn&& fn) {
    parallelFor(n, 0, std::forward<Fn>(fn));
}

} // namespace eng
