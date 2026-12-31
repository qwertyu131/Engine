#pragma once
// The way of LoadProgress from the code that works to RendererDesc::onProgress (plan F10 Task 16). A report costs nothing
// without a receiver, and on a thread that has none, as the workers of the job system.
#include <engine/Progress.h>

#include <algorithm>
#include <cstddef>

namespace eng {

inline thread_local const ProgressCallback* progressReceiver = nullptr;

// Sends the reports of this thread to `receiver` while the object lives.
class ProgressScope {
public:
    explicit ProgressScope(const ProgressCallback& receiver) : before_(progressReceiver) {
        progressReceiver = receiver ? &receiver : nullptr;
    }
    ~ProgressScope() { progressReceiver = before_; }
    ProgressScope(const ProgressScope&) = delete;
    ProgressScope& operator=(const ProgressScope&) = delete;

private:
    const ProgressCallback* before_;
};

inline void reportProgress(LoadProgress::Stage stage, size_t done, size_t total) {
    if (progressReceiver && total > 0) {
        (*progressReceiver)({stage, static_cast<uint32_t>(std::min(done, total)), static_cast<uint32_t>(total)});
    }
}

} // namespace eng
