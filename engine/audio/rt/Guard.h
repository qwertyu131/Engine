#pragma once
// Marks the code that runs in an audio callback (plan F17 section 4): below this scope there is no allocation, lock, wait, system
// call, file, log, exception or cvar. The test program counts violations while active().

namespace eng::audio::rt {

class CallbackScope {
public:
    CallbackScope() noexcept;
    ~CallbackScope();
    CallbackScope(const CallbackScope&) = delete;
    CallbackScope& operator=(const CallbackScope&) = delete;

    static bool active() noexcept; // on this thread
};

} // namespace eng::audio::rt
