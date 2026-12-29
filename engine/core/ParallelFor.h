#pragma once
// A loop over the hardware threads that returns when every iteration has run (first in renderer/IblCpu.cpp).
#include "core/JobSystem.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace eng {

// Runs fn(i) for i in [0, n), in any order, on this thread and at most n - 1 others that end before the call returns. fn must
// not throw. maxThreads: this one included, 0 = one per hardware thread. With fewer threads than asked for (the system gives no
// more, or the platform has none: jobs::kThreads) the rest do the work.
template <class Fn>
void parallelFor(uint32_t n, uint32_t maxThreads, Fn&& fn) {
    if (maxThreads == 0) {
        maxThreads = std::thread::hardware_concurrency();
    }
    const uint32_t workers = jobs::kThreads ? std::max(1u, std::min(n, maxThreads)) : 1u;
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
