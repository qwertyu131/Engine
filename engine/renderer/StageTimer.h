#pragma once
// Wall-clock time of a stage of Renderer::instantiate (plan F8 Task 12, InstantiateStats).
#include <chrono>

namespace eng::renderer {

// Adds the milliseconds of its scope to `into`; what the scope added to `inner` meanwhile (a stage inside it) is left out.
class StageTimer {
public:
    explicit StageTimer(double& into, const double* inner = nullptr)
        : into_(into), inner_(inner), innerBefore_(inner ? *inner : 0.0) {}
    ~StageTimer() {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_).count();
        into_ += ms - (inner_ ? *inner_ - innerBefore_ : 0.0);
    }
    StageTimer(const StageTimer&) = delete;
    StageTimer& operator=(const StageTimer&) = delete;

private:
    double& into_;
    const double* inner_;
    double innerBefore_;
    std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
};

} // namespace eng::renderer
