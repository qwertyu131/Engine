#include "audio/rt/fx/Effect.h"

namespace eng::audio::rt {
namespace {

class PassThrough final : public IEffect {
public:
    void set(const EffectDesc&) noexcept override {}
    void process(float*, uint32_t, uint32_t) noexcept override {}
    void reset() noexcept override {}
};

} // namespace

// Neutral bodies: F17 Task 4 replaces them.
std::unique_ptr<IEffect> makeEffect(const EffectDesc&, uint32_t, uint32_t) {
    return std::make_unique<PassThrough>();
}

uint32_t cleanSamples(float*, uint32_t) noexcept {
    return 0;
}

DenormalScope::DenormalScope() noexcept = default;
DenormalScope::~DenormalScope() {
    (void)old_;
}

} // namespace eng::audio::rt
