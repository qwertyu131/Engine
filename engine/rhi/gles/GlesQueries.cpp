// GPU time of a frame (plan F10 Task 8): one GL_TIME_ELAPSED query of GL_EXT_disjoint_timer_query around each frame. The driver
// makes the results ready later, so there is a small ring of queries and a read takes only what is ready.
#include "GlesCommon.h"

namespace eng::rhi::gles {

void GlesDevice::beginTimer() {
    const FrameTimer& t = timers_[timerIndex_];
    timing_ = t.query != 0 && !t.pending;
    if (timing_) {
        gl_.BeginQuery(GL_TIME_ELAPSED_EXT, t.query);
    }
}

void GlesDevice::endTimer() {
    if (!timing_) {
        return;
    }
    gl_.EndQuery(GL_TIME_ELAPSED_EXT);
    timing_ = false;
    timers_[timerIndex_].pending = true;
    timerIndex_ = (timerIndex_ + 1) % static_cast<uint32_t>(timers_.size());
}

void GlesDevice::readTimers() {
    for (size_t i = 0; i < timers_.size(); ++i) { // the oldest first
        FrameTimer& t = timers_[(timerIndex_ + i) % timers_.size()];
        if (!t.pending) {
            continue;
        }
        GLuint ready = 0;
        gl_.GetQueryObjectuiv(t.query, GL_QUERY_RESULT_AVAILABLE, &ready);
        if (!ready) {
            return; // and the newer ones neither
        }
        GLuint64 ns = 0;
        gl_.GetQueryObjectui64v(t.query, GL_QUERY_RESULT, &ns);
        t.pending = false;
        GLint disjoint = 0; // the clock changed since the last look: no result up to now is good. Reading it clears it
        gl_.GetIntegerv(GL_GPU_DISJOINT_EXT, &disjoint);
        if (disjoint) {
            for (FrameTimer& other : timers_) {
                other.pending = false;
            }
            return;
        }
        if (ns > 0) { // 0: a frame without work. gpuFrameMs() == 0 means that there is no measurement
            gpuFrameMs_ = static_cast<double>(ns) / 1e6;
        }
    }
}

} // namespace eng::rhi::gles
