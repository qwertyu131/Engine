#pragma once
// A loop over the hardware threads that returns when every iteration has run (first in renderer/IblCpu.cpp).
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <system_error>
#include <thread>
#include <vector>

namespace eng {

// Runs fn(i) for i in [0, n), in any order, on this thread and at most n - 1 others that end before the call returns. fn must
// not throw. With fewer threads than asked for (the system gives no more) the rest do the work.
template <class Fn>
void parallelFor(uint32_t n, Fn&& fn) {
    const uint32_t workers = std::max(1u, std::min(n, std::thread::hardware_concurrency()));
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

} // namespace eng
