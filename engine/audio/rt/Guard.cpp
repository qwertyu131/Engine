#include "audio/rt/Guard.h"

namespace eng::audio::rt {
namespace {
constinit thread_local int depth = 0; // read inside operator new of the test program: no dynamic initialisation
} // namespace

CallbackScope::CallbackScope() noexcept {
    ++depth;
}
CallbackScope::~CallbackScope() {
    --depth;
}
bool CallbackScope::active() noexcept {
    return depth > 0;
}

} // namespace eng::audio::rt
