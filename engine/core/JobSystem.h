#pragma once
// A small job system (plan F7 Task 7): worker threads that run queued jobs in FIFO order. Used by the asynchronous asset
// loader (engine/asset/AsyncLoader.h). The threads have the normal priority of the process.
//
// Inline mode (plan F10 Task 11): no worker threads, the owner runs the queued jobs with pump(). It is the default of a
// build without threads (Emscripten without -pthread).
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

// false: this build cannot start a std::thread (the constructor throws).
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
inline constexpr bool kThreads = false;
#else
inline constexpr bool kThreads = true;
#endif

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
    static constexpr uint32_t kInline = UINT32_MAX; // no workers: submit() queues, pump() runs

    explicit JobSystem(uint32_t workers = 0); // 0 = clamp(hardware_concurrency - 1, 1, 4); without threads kInline
    ~JobSystem();                             // cancels every token, drops queued jobs, joins
    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    // Queues `job`; it gets the returned token. Any thread may call it, a job included. An exception that escapes a job is
    // logged and does not end the worker.
    CancelToken submit(std::function<void(const CancelToken&)> job);
    // Inline mode: runs queued jobs in FIFO order on the calling thread until `budgetMs` is used up, at least one; a job is
    // never cut. Returns how many ran (cancelled jobs do not count). With worker threads it does nothing and returns 0.
    size_t pump(double budgetMs);
    uint32_t workerCount() const { return static_cast<uint32_t>(threads_.size()); } // 0 in inline mode

private:
    struct Item {
        std::function<void(const CancelToken&)> job;
        CancelToken token;
    };
    static void run(const Item& item); // logs an exception that escapes the job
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
