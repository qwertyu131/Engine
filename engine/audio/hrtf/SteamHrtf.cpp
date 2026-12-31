#include "audio/hrtf/SteamHrtf.h"

#include "core/Log.h"

#include <phonon.h>

#include <algorithm>
#include <array>
#include <format>
#include <new>
#include <utility>

namespace eng::audio {
namespace {

// A source ahead has 2.0 dB more power through this HRTF than through the pan (pink noise up to 20 kHz); this takes it away.
constexpr float kVolume = 0.8f;

// All allocations of Steam Audio but the plans of its FFT come here, so operator new of a program sees them. 64 is the only alignment
// that it asks for.
constexpr std::align_val_t kAlignment{64};
void* IPLCALL allocate(IPLsize size, IPLsize alignment) {
    return alignment <= static_cast<IPLsize>(kAlignment) ? ::operator new(size, kAlignment, std::nothrow) : nullptr;
}
void IPLCALL release(void* p) {
    ::operator delete(p, kAlignment);
}
void IPLCALL logLine(IPLLogLevel level, const char* text) {
    if (level == IPL_LOGLEVEL_WARNING || level == IPL_LOGLEVEL_ERROR) {
        ENG_LOG_WARN("audio: Steam Audio: {}", text);
    }
}

// One for the process: Steam Audio keeps its version and callbacks in global variables, which each new context writes again.
IPLContext context() {
    static const IPLContext made = [] {
        IPLContextSettings settings{};
        settings.version = STEAMAUDIO_VERSION;
        settings.logCallback = logLine;
        settings.allocateCallback = allocate;
        settings.freeCallback = release;
        settings.simdLevel = IPL_SIMDLEVEL_SSE2;
        IPLContext c = nullptr;
        return iplContextCreate(&settings, &c) == IPL_STATUS_SUCCESS ? c : nullptr;
    }();
    return made;
}

} // namespace

struct SteamHrtf::Data {
    IPLAudioSettings settings{};
    IPLHRTF hrtf = nullptr;

    Data() = default;
    ~Data() { iplHRTFRelease(&hrtf); }
    Data(const Data&) = delete;
    Data& operator=(const Data&) = delete;
};

// Steam Audio takes and gives whole blocks. A voice that starts inside a block has silence before its first sample; one that is
// paused or stops there has silence after the last one.
class SteamHrtf::Binaural final : public rt::IBinaural {
public:
    Binaural(IPLHRTF hrtf, IPLBinauralEffect effect) noexcept : hrtf_(hrtf), effect_(effect) {}
    ~Binaural() override { iplBinauralEffectRelease(&effect_); }
    Binaural(const Binaural&) = delete;
    Binaural& operator=(const Binaural&) = delete;

    void reset() noexcept override {
        iplBinauralEffectReset(effect_);
        fresh_ = true;
    }

    void process(const float* mono, float* stereo, uint32_t frames, const Vec3& d) noexcept override {
        const uint32_t at = std::exchange(fresh_, false) ? rt::kBlockFrames - frames : 0;
        in_.fill(0);
        std::copy_n(mono, frames, in_.begin() + at);
        const bool somewhere = d[0] != 0 || d[1] != 0 || d[2] != 0;
        IPLBinauralEffectParams params{};
        params.direction = somewhere ? IPLVector3{d[0], d[1], d[2]} : IPLVector3{0, 0, -1}; // the same axes as ours
        params.interpolation = IPL_HRTFINTERPOLATION_BILINEAR;
        params.spatialBlend = 1;
        params.hrtf = hrtf_;
        float* in[] = {in_.data()};
        float* out[] = {left_.data(), right_.data()};
        IPLAudioBuffer from{1, rt::kBlockFrames, in}, to{2, rt::kBlockFrames, out};
        iplBinauralEffectApply(effect_, &params, &from, &to);
        for (uint32_t k = 0; k < frames; ++k) {
            stereo[2 * k] = left_[at + k];
            stereo[2 * k + 1] = right_[at + k];
        }
    }

    uint32_t tailFrames() const noexcept override { return 3 * rt::kBlockFrames; } // its FFT, after a window that waits 32 frames

private:
    IPLHRTF hrtf_;
    IPLBinauralEffect effect_;
    bool fresh_ = true;
    std::array<float, rt::kBlockFrames> in_{}, left_{}, right_{};
};

Result<std::unique_ptr<SteamHrtf>> SteamHrtf::create(uint32_t sampleRate) {
    if (sampleRate != 24000 && sampleRate != 44100 && sampleRate != 48000) {
        return std::unexpected(Error{2, std::format("audio: HRTF needs a sample rate of 24000, 44100 or 48000, not {}", sampleRate)});
    }
    auto data = std::make_unique<Data>();
    data->settings = {static_cast<IPLint32>(sampleRate), rt::kBlockFrames};
    IPLHRTFSettings settings{};
    settings.type = IPL_HRTFTYPE_DEFAULT;
    settings.volume = kVolume;
    settings.normType = IPL_HRTFNORMTYPE_NONE;
    if (!context() || iplHRTFCreate(context(), &data->settings, &settings, &data->hrtf) != IPL_STATUS_SUCCESS) {
        return std::unexpected(Error{3, "audio: Steam Audio cannot load its HRTF"});
    }
    return std::unique_ptr<SteamHrtf>(new SteamHrtf(std::move(data)));
}

SteamHrtf::SteamHrtf(std::unique_ptr<Data> data) : data_(std::move(data)) {}
SteamHrtf::~SteamHrtf() = default;

rt::IBinaural* SteamHrtf::take() {
    if (!free_.empty()) {
        Binaural* b = free_.back();
        free_.pop_back();
        b->reset();
        return b;
    }
    IPLBinauralEffectSettings settings{data_->hrtf};
    IPLBinauralEffect effect = nullptr;
    if (iplBinauralEffectCreate(context(), &data_->settings, &settings, &effect) != IPL_STATUS_SUCCESS) {
        return nullptr;
    }
    all_.push_back(std::make_unique<Binaural>(data_->hrtf, effect));
    return all_.back().get();
}

void SteamHrtf::giveBack(rt::IBinaural* binaural) {
    free_.push_back(static_cast<Binaural*>(binaural));
}

} // namespace eng::audio
