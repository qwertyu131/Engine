// The job system (plan F7 Task 7): every job runs once, FIFO, cancellation, the destructor, escaped exceptions.
#include "core/JobSystem.h"
#include "core/Log.h"

#include <doctest/doctest.h>

#include <atomic>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using eng::jobs::CancelToken;
using eng::jobs::JobSystem;

namespace {

// Opens once; wait() has no time limit (ctest's TIMEOUT ends a hang).
class Gate {
public:
    void open() {
        open_.store(true);
        open_.notify_all();
    }
    void wait() const { open_.wait(false); }

private:
    std::atomic<bool> open_{false};
};

void waitFor(const std::atomic<int>& value, int target) {
    for (int v = value.load(); v < target; v = value.load()) {
        value.wait(v);
    }
}

} // namespace

TEST_SUITE("jobs") {

TEST_CASE("the default worker count is in [1, 4], an explicit one is used as given; without threads it is 0") {
    if (!eng::jobs::kThreads) {
        CHECK(JobSystem().workerCount() == 0);
        return;
    }
    CHECK(JobSystem().workerCount() >= 1);
    CHECK(JobSystem().workerCount() <= 4);
    CHECK(JobSystem(7).workerCount() == 7);
}

TEST_CASE("10000 jobs from 4 submitters all run exactly once" * doctest::skip(!eng::jobs::kThreads)) {
    constexpr int kSubmitters = 4, kPerSubmitter = 2500, kJobs = kSubmitters * kPerSubmitter;
    std::vector<std::atomic<int>> runs(kJobs);
    std::atomic<int> done{0};
    JobSystem jobs(4);
    std::vector<std::thread> submitters;
    for (int s = 0; s < kSubmitters; ++s) {
        submitters.emplace_back([&, s] {
            for (int i = 0; i < kPerSubmitter; ++i) {
                jobs.submit([&, index = s * kPerSubmitter + i](const CancelToken&) {
                    ++runs[index];
                    ++done;
                    done.notify_all();
                });
            }
        });
    }
    for (std::thread& t : submitters) {
        t.join();
    }
    waitFor(done, kJobs);
    int wrong = 0;
    for (const std::atomic<int>& r : runs) {
        wrong += r != 1 ? 1 : 0;
    }
    CHECK(wrong == 0);
}

TEST_CASE("one worker runs the jobs in submission order" * doctest::skip(!eng::jobs::kThreads)) {
    std::vector<int> order; // written by the one worker only, read after its last job
    std::atomic<int> done{0};
    JobSystem jobs(1);
    for (int i = 0; i < 50; ++i) {
        jobs.submit([&, i](const CancelToken&) {
            order.push_back(i);
            ++done;
            done.notify_all();
        });
    }
    waitFor(done, 50);
    REQUIRE(order.size() == 50);
    for (int i = 0; i < 50; ++i) {
        CHECK(order[i] == i);
    }
}

TEST_CASE("the destructor drops queued jobs, cancels every token and joins the running one"
          * doctest::skip(!eng::jobs::kThreads)) {
    Gate started, release;
    std::atomic<int> ran{0};
    std::atomic<bool> sawCancel{false}, finished{false};
    std::vector<CancelToken> tokens;
    std::thread releaser;
    {
        JobSystem jobs(1);
        const CancelToken running = jobs.submit([&](const CancelToken& t) {
            started.open();
            release.wait();
            sawCancel = t.cancelled();
            finished = true;
        });
        started.wait();
        for (int i = 0; i < 100; ++i) {
            tokens.push_back(jobs.submit([&](const CancelToken&) { ++ran; }));
        }
        releaser = std::thread([&, running] { // lets the job go once the destructor has cancelled it
            while (!running.cancelled()) {
                std::this_thread::yield();
            }
            release.open();
        });
    }
    CHECK(finished.load()); // joined
    CHECK(sawCancel.load());
    CHECK(ran.load() == 0);
    for (const CancelToken& t : tokens) {
        CHECK(t.cancelled());
    }
    releaser.join();
}

TEST_CASE("a job cancelled before it starts does not run" * doctest::skip(!eng::jobs::kThreads)) {
    Gate started, release;
    std::atomic<bool> cancelledRan{false};
    std::atomic<int> done{0};
    JobSystem jobs(1);
    jobs.submit([&](const CancelToken&) {
        started.open();
        release.wait();
    });
    started.wait();
    CancelToken t = jobs.submit([&](const CancelToken&) { cancelledRan = true; });
    jobs.submit([&](const CancelToken&) {
        done = 1;
        done.notify_all();
    });
    t.cancel();
    release.open();
    waitFor(done, 1);
    CHECK_FALSE(cancelledRan.load());
}

TEST_CASE("an exception that escapes a job is logged and the worker goes on" * doctest::skip(!eng::jobs::kThreads)) {
    std::mutex m;
    std::string text;
    eng::log::setSink([&](eng::log::Level, std::string_view line) {
        std::lock_guard lock(m);
        text += std::string(line) + "\n";
    });
    {
        std::atomic<int> done{0};
        JobSystem jobs(1);
        jobs.submit([](const CancelToken&) { throw std::runtime_error("boom"); });
        jobs.submit([](const CancelToken&) { throw 1; });
        jobs.submit([&](const CancelToken&) {
            done = 1;
            done.notify_all();
        });
        waitFor(done, 1);
    }
    eng::log::setSink({});
    CHECK(text.find("job: exception: boom") != std::string::npos);
    CHECK(text.find("job: unknown exception") != std::string::npos);
}

// Plan F10 Task 11: no worker threads (the web build).
TEST_CASE("inline job system runs jobs in pump, in order, on the caller") {
    JobSystem jobs(JobSystem::kInline);
    CHECK(jobs.workerCount() == 0);
    std::vector<int> order;
    std::thread::id id;
    jobs.submit([&](const CancelToken&) {
        order.push_back(1);
        id = std::this_thread::get_id();
    });
    jobs.submit([&](const CancelToken&) { order.push_back(2); });
    CHECK(order.empty());
    CHECK(jobs.pump(1000.0) == 2);
    CHECK(order == std::vector{1, 2});
    CHECK(id == std::this_thread::get_id());
    CHECK(jobs.pump(1000.0) == 0);
}

TEST_CASE("inline: a used-up budget ends pump after one job, cancelled jobs do not count") {
    JobSystem jobs(JobSystem::kInline);
    int ran = 0;
    jobs.submit([&](const CancelToken&) { ran += 100; }).cancel();
    for (int i = 0; i < 3; ++i) {
        jobs.submit([&](const CancelToken&) { ++ran; });
    }
    CHECK(jobs.pump(0.0) == 1);
    CHECK(ran == 1);
    CHECK(jobs.pump(1000.0) == 2);
    CHECK(ran == 3);
}

TEST_CASE("inline: an escaped exception is logged, the destructor drops and cancels queued jobs") {
    std::string text;
    eng::log::setSink([&](eng::log::Level, std::string_view line) { text += line; });
    bool ran = false;
    CancelToken token;
    {
        JobSystem jobs(JobSystem::kInline);
        jobs.submit([](const CancelToken&) { throw std::runtime_error("boom"); });
        CHECK(jobs.pump(0.0) == 1);
        token = jobs.submit([&](const CancelToken&) { ran = true; });
    }
    eng::log::setSink({});
    CHECK(text.find("job: exception: boom") != std::string::npos);
    CHECK(token.cancelled());
    CHECK_FALSE(ran);
}

TEST_CASE("pump does nothing with worker threads" * doctest::skip(!eng::jobs::kThreads)) {
    JobSystem jobs(1);
    CHECK(jobs.pump(1000.0) == 0);
}

}
