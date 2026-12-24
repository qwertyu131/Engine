#pragma once
// A small job system (plan F7 Task 7): worker threads that run queued jobs in FIFO order. Used by the asynchronous asset
// loader (engine/asset/AsyncLoader.h). The threads have the normal priority of the process.
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace eng::jobs {

// Copies share one flag. cancel() is a request: a job that has not started is skipped, a running one checks cancelled().
class CancelToken {
public:
    CancelToken() : flag_(std::make_shared<std::atomic<bool>>(false)) {}
    void cancel() { flag_->store(true, std::memory_order_release); }
    bool cancelled() const { return flag_->load(std::memory_order_acquire); }

private:
    std::shared_ptr<std::atomic<bool>> flag_;
};

class JobSystem {
public:
    explicit JobSystem(uint32_t workers = 0); // 0 = clamp(hardware_concurrency - 1, 1, 4)
    ~JobSystem();                             // cancels every token, drops queued jobs, joins
    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    // Queues `job`; it gets the returned token. Any thread may call it, a job included. An exception that escapes a job is
    // logged and does not end the worker.
    CancelToken submit(std::function<void(const CancelToken&)> job);
    uint32_t workerCount() const { return static_cast<uint32_t>(threads_.size()); }

private:
    struct Item {
        std::function<void(const CancelToken&)> job;
        CancelToken token;
    };
    void work(size_t worker);
    void stop(); // the destructor's work (also when a thread cannot be created)

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Item> queue_;
    std::vector<CancelToken> running_; // per worker: the token of its current job
    bool stopping_ = false;
    std::vector<std::thread> threads_;
};

} // namespace eng::jobs
