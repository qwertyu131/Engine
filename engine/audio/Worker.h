#pragma once
// One background thread of the audio library (plan F17 Task 1), so asset loading cannot starve sound: stream decoding (Task 3),
// recording (Task 6), device lists (Task 7). Without threads the jobs run in Audio::update.
#include "core/JobSystem.h"

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>

namespace eng::audio {

#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
inline constexpr bool kThreads = false;
#else
inline constexpr bool kThreads = true;
#endif

// Control side only; a job may call post, but not the others. Jobs run in the order of post, one at a time. The thread starts with
// the first job. An exception that escapes a job is logged.
class Worker {
public:
    explicit Worker(bool threaded = kThreads) : threaded_(threaded && kThreads) {}
    ~Worker(); // waits for the running job; those that have not started are dropped
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    void post(std::function<void()>);
    void runPending(double budgetMs); // without a thread: at least one job, then more until the time is used up; else nothing
    void drain();                     // until no job waits or runs, those posted by jobs included
    bool threaded() const { return threaded_; }

private:
    void finished();

    const bool threaded_;
    std::deque<std::function<void()>> pending_; // without a thread
    std::mutex mutex_;                          // the rest, with one
    std::condition_variable idle_;
    size_t unfinished_ = 0;
    bool closing_ = false;
    std::unique_ptr<jobs::JobSystem> thread_;
};

} // namespace eng::audio
