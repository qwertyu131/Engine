#include "core/JobSystem.h"

#include "core/Log.h"

#include <algorithm>
#include <exception>
#include <utility>

namespace eng::jobs {

JobSystem::JobSystem(uint32_t workers) {
    if (workers == 0) {
        const uint32_t hardware = std::thread::hardware_concurrency(); // 0 = unknown
        workers = std::clamp(hardware > 0 ? hardware - 1 : 1u, 1u, 4u);
    }
    running_.resize(workers);
    threads_.reserve(workers);
    try {
        for (uint32_t i = 0; i < workers; ++i) {
            threads_.emplace_back([this, i] { work(i); });
        }
    } catch (...) { // no more threads: the ones that started must be joined before the members go
        stop();
        throw;
    }
}

JobSystem::~JobSystem() {
    stop();
}

void JobSystem::stop() {
    std::deque<Item> dropped; // destroyed after the lock is released: a job may own large data
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
        dropped.swap(queue_);
        for (Item& i : dropped) {
            i.token.cancel();
        }
        for (CancelToken& t : running_) {
            t.cancel();
        }
    }
    wake_.notify_all();
    for (std::thread& t : threads_) {
        t.join();
    }
}

CancelToken JobSystem::submit(std::function<void(const CancelToken&)> job) {
    Item item{std::move(job), {}};
    CancelToken token = item.token;
    {
        std::lock_guard lock(mutex_);
        if (stopping_) { // from a job that runs while the destructor waits for it
            token.cancel();
            return token;
        }
        queue_.push_back(std::move(item));
    }
    wake_.notify_one();
    return token;
}

void JobSystem::work(size_t worker) {
    for (;;) {
        Item item;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            if (stopping_) {
                return;
            }
            item = std::move(queue_.front());
            queue_.pop_front();
            running_[worker] = item.token;
        }
        if (item.token.cancelled()) {
            continue;
        }
        try {
            item.job(item.token);
        } catch (const std::exception& e) {
            ENG_LOG_ERROR("job: exception: {}", e.what());
        } catch (...) {
            ENG_LOG_ERROR("job: unknown exception");
        }
    }
}

} // namespace eng::jobs
