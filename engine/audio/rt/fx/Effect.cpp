#include "audio/rt/fx/Effect.h"

#include "audio/rt/fx/Biquad.h"
#include "audio/rt/fx/Delay.h"
#include "audio/rt/fx/Dynamics.h"
#include "audio/rt/fx/Reverb.h"

#include <cmath>

#if defined(_M_X64) || defined(__SSE2__)
#include <xmmintrin.h>
#endif

namespace eng::audio::rt {
namespace {

// The control register of the floating-point unit: denormal results and operands count as zero.
#if defined(_M_X64) || defined(__SSE2__)
constexpr uint64_t kFlush = 0x8040; // FTZ, DAZ
uint64_t control() noexcept {
    return _mm_getcsr();
}
void setControl(uint64_t value) noexcept {
    _mm_setcsr(static_cast<unsigned>(value));
}
#elif defined(__aarch64__) && defined(__GNUC__)
constexpr uint64_t kFlush = uint64_t{1} << 24; // FZ
uint64_t control() noexcept {
    uint64_t value = 0;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(value));
    return value;
}
void setControl(uint64_t value) noexcept {
    __asm__ __volatile__("msr fpcr, %0" : : "r"(value));
}
#else // WebAssembly has no such state: keepNormal
constexpr uint64_t kFlush = 0;
uint64_t control() noexcept {
    return 0;
}
void setControl(uint64_t) noexcept {}
#endif

std::unique_ptr<IEffect> make(const FilterDesc& d, uint32_t sampleRate, uint32_t channels) {
    return makeFilter(d, sampleRate, channels);
}
std::unique_ptr<IEffect> make(const DelayDesc& d, uint32_t sampleRate, uint32_t channels) {
    return makeDelay(d, sampleRate, channels);
}
std::unique_ptr<IEffect> make(const ReverbDesc& d, uint32_t sampleRate, uint32_t channels) {
    return makeReverb(d, sampleRate, channels);
}
std::unique_ptr<IEffect> make(const CompressorDesc& d, uint32_t sampleRate, uint32_t channels) {
    return makeCompressor(d, sampleRate, channels);
}
std::unique_ptr<IEffect> make(const LimiterDesc& d, uint32_t sampleRate, uint32_t channels) {
    return makeLimiter(d, sampleRate, channels);
}

} // namespace

std::unique_ptr<IEffect> makeEffect(const EffectDesc& desc, uint32_t sampleRate, uint32_t channels) {
    return std::visit([&](const auto& d) { return make(d, sampleRate, channels); }, desc);
}

uint32_t cleanSamples(float* samples, uint32_t count) noexcept {
    uint32_t bad = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const bool good = std::fabs(samples[i]) <= kLargestSample; // false for NaN
        samples[i] = good ? samples[i] : 0.0f;
        bad += !good;
    }
    return bad;
}

void keepNormal(float* samples, uint32_t count) noexcept {
    if constexpr (kFlush == 0) {
        for (uint32_t i = 0; i < count; ++i) {
            samples[i] += 1e-20f; // -400 dB
        }
    }
}

DenormalScope::DenormalScope() noexcept : old_(control()) {
    setControl(old_ | kFlush);
}
DenormalScope::~DenormalScope() {
    setControl(old_);
}

} // namespace eng::audio::rt
