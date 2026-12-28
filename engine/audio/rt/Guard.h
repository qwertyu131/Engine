#pragma once
// Marks the code that runs in an audio callback (plan F17 section 4): below this scope there is no allocation, lock, wait, system
// call, file, log, exception or cvar. The test program counts violations while active().
//
// ENG_RT after the noexcept of a callback says the same to clang 20: with -fsanitize=realtime a malloc, lock or system call below
// that function is reported (CI: linux-gfx, job audio).
#ifdef __clang__
#if __has_cpp_attribute(clang::nonblocking)
#define ENG_RT [[clang::nonblocking]]
#endif
#endif
#ifndef ENG_RT
#define ENG_RT
#endif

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
