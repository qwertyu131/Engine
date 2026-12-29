// The C++ side of probe.mjs (plan F17 Task 13 Step 0): may JavaScript call an export while another one is suspended by JSPI?
#include <emscripten/emscripten.h>

#include <cstdint>

namespace {
constexpr int kWords = 4096;

int work(int seed, int depth) { // its own 16 KB of the C stack in every call
    volatile uint32_t words[kWords];
    for (int i = 0; i < kWords; ++i) {
        words[i] = static_cast<uint32_t>(seed * 31 + i);
    }
    const int below = depth > 0 ? work(seed + 1, depth - 1) : 0;
    int wrong = 0;
    for (int i = 0; i < kWords; ++i) {
        wrong += words[i] != static_cast<uint32_t>(seed * 31 + i);
    }
    return wrong + below;
}
} // namespace

extern "C" {
// In JSPI_EXPORTS: suspended for `ms` with a full stack frame. Returns the words that changed meanwhile.
EMSCRIPTEN_KEEPALIVE int slow(int ms) {
    volatile uint32_t words[kWords];
    for (int i = 0; i < kWords; ++i) {
        words[i] = static_cast<uint32_t>(i) ^ 0xA5A5A5A5u;
    }
    emscripten_sleep(static_cast<unsigned>(ms));
    int wrong = 0;
    for (int i = 0; i < kWords; ++i) {
        wrong += words[i] != (static_cast<uint32_t>(i) ^ 0xA5A5A5A5u);
    }
    return wrong + work(1000, 3);
}
// Not in JSPI_EXPORTS: a plain call, 0 = right.
EMSCRIPTEN_KEEPALIVE int quick(int seed) {
    return work(seed, 5);
}
}
