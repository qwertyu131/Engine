#include "audio/Worker.h"

#include "core/Log.h"

#include <chrono>
#include <exception>
#include <utility>

namespace eng::audio {
namespace {

void run(const std::function<void()>& job) {
    try {
        job();
    } catch (const std::exception& e) {
        ENG_LOG_ERROR("audio: job: exception: {}", e.what());
    } catch (...) {
        ENG_LOG_ERROR("audio: job: unknown exception");
    }
}

} // namespace

Worker::~Worker() {
    {
        const std::lock_guard lock(mutex_);
        closing_ = true;
    }
    thread_.reset(); // joins; the running job may still call post
}

void Worker::post(std::function<void()> job) {
    if (!threaded_) {
        pending_.push_back(std::move(job));
        return;
    }
    const std::lock_guard lock(mutex_); // also against a job that posts
    if (closing_) {
        return;
    }
    if (!thread_) {
        thread_ = std::make_unique<jobs::JobSystem>(1);
    }
    ++unfinished_;
    thread_->submit([this, job = std::move(job)](const jobs::CancelToken&) mutable {
        run(std::exchange(job, {})); // what the job owns is gone before drain returns
        finished();
    });
}

void Worker::finished() {
    {
        const std::lock_guard lock(mutex_);
        --unfinished_;
    }
    idle_.notify_all();
}

void Worker::runPending(double budgetMs) {
    const auto start = std::chrono::steady_clock::now();
    while (!pending_.empty()) {
        const std::function<void()> job = std::move(pending_.front());
        pending_.pop_front();
        run(job);
        if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() >= budgetMs) {
            return;
        }
    }
}

void Worker::drain() {
    while (!pending_.empty()) {
        runPending(1e9);
    }
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [this] { return unfinished_ == 0; });
}

} // namespace eng::audio
