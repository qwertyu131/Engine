// SpeexDSP 1.2.1 behind IVoiceProcessor (plan F17 Task 16, decision D2).
//
//   echo   speex_echo (an adaptive filter, one per channel), then the preprocessor on what is left of the echo
//   noise  speex_preprocess, one per channel
//   gain   a preprocessor of its own only measures: on the middle of the channels, after the other two. Its gain is applied here, so
//          both channels get the same, and a loud start does not clip
#include "audio/voice/PlayedSignal.h"
#include "audio/voice/VoiceProcessor.h"

#include <speex/speex_echo.h>
#include <speex/speex_preprocess.h>

#include <algorithm>
#include <cmath>
#include <new>
#include <utility>
#include <vector>

namespace eng::audio {
namespace {

using Echo = std::unique_ptr<SpeexEchoState, void (*)(SpeexEchoState*)>;
using Preprocess = std::unique_ptr<SpeexPreprocessState, void (*)(SpeexPreprocessState*)>;

constexpr float kPeak = 0.85f; // the gain ends here

spx_int16_t toInt16(float v) {
    return std::isfinite(v) ? static_cast<spx_int16_t>(std::lrint(std::clamp(v, -1.0f, 1.0f) * 32767.0f)) : spx_int16_t{0};
}
float toFloat(spx_int16_t v) {
    return static_cast<float>(v) / 32767.0f;
}

class SpeexProcessor final : public IVoiceProcessor {
public:
    explicit SpeexProcessor(const VoiceDesc& desc)
        : desc_(desc), frames_(voiceBlockFrames(desc.sampleRate)), in_(frames_), out_(frames_), played_(frames_), middle_(frames_) {
        const int frames = static_cast<int>(frames_);
        int rate = static_cast<int>(desc.sampleRate);
        for (uint32_t c = 0; c < desc.channels && (desc.echo || desc.noise); ++c) {
            Channel channel;
            channel.preprocess = preprocess();
            if (desc.echo) {
                channel.echo.reset(speex_echo_state_init(frames, static_cast<int>(PlayedSignal::kEchoSeconds * rate)));
                if (!channel.echo) {
                    throw std::bad_alloc();
                }
                speex_echo_ctl(channel.echo.get(), SPEEX_ECHO_SET_SAMPLING_RATE, &rate);
                speex_preprocess_ctl(channel.preprocess.get(), SPEEX_PREPROCESS_SET_ECHO_STATE, channel.echo.get());
            }
            if (!desc.noise) { // only what is left of the echo
                int none = 0;
                speex_preprocess_ctl(channel.preprocess.get(), SPEEX_PREPROCESS_SET_NOISE_SUPPRESS, &none);
            }
            channels_.push_back(std::move(channel));
        }
        if (desc.gain) {
            gain_ = preprocess();
            int off = 0, on = 1;
            speex_preprocess_ctl(gain_.get(), SPEEX_PREPROCESS_SET_DENOISE, &off);
            speex_preprocess_ctl(gain_.get(), SPEEX_PREPROCESS_SET_AGC, &on);
            // Speex sums the loudness over the bands of one block, so the level goes with the root of its length. The factor is
            // measured: speech of any level ends near -20 dB (rms) at every rate.
            float level = kGainLevel * std::sqrt(static_cast<float>(frames_) / 512.0f);
            speex_preprocess_ctl(gain_.get(), SPEEX_PREPROCESS_SET_AGC_LEVEL, &level);
        }
    }

    void process(float* capture, const float* playedOut, uint32_t frames) override {
        if (frames != frames_) {
            return;
        }
        const uint32_t channels = desc_.channels;
        if (desc_.echo && playedOut) {
            std::transform(playedOut, playedOut + frames, played_.begin(), toInt16);
        }
        for (uint32_t c = 0; c < channels_.size(); ++c) {
            for (uint32_t i = 0; i < frames; ++i) {
                in_[i] = toInt16(capture[i * channels + c]);
            }
            if (channels_[c].echo) {
                speex_echo_cancellation(channels_[c].echo.get(), in_.data(), played_.data(), out_.data());
                std::swap(in_, out_);
            }
            speex_preprocess_run(channels_[c].preprocess.get(), in_.data());
            for (uint32_t i = 0; i < frames; ++i) {
                capture[i * channels + c] = toFloat(in_[i]);
            }
        }
        if (gain_) {
            applyGain(capture);
        }
    }

    void playedMoved() override {
        for (Channel& channel : channels_) {
            if (channel.echo) {
                speex_echo_state_reset(channel.echo.get());
            }
        }
    }

    std::string applied() const override {
        std::string text;
        for (const auto& [on, name] : {std::pair{desc_.echo, "echo"}, {desc_.noise, "noise"}, {desc_.gain, "gain"}}) {
            if (on) {
                text += (text.empty() ? "speexdsp: " : ", ") + std::string(name);
            }
        }
        return text;
    }

private:
    static constexpr float kGainLevel = 18700;

    struct Channel {
        Echo echo{nullptr, &speex_echo_state_destroy};
        Preprocess preprocess{nullptr, &speex_preprocess_state_destroy}; // goes first: it knows `echo`
    };

    Preprocess preprocess() const {
        Preprocess state(speex_preprocess_state_init(static_cast<int>(frames_), static_cast<int>(desc_.sampleRate)),
                         &speex_preprocess_state_destroy);
        if (!state) {
            throw std::bad_alloc();
        }
        return state;
    }

    void applyGain(float* capture) {
        const uint32_t channels = desc_.channels;
        float peak = 0;
        for (uint32_t i = 0; i < frames_; ++i) {
            float sum = 0;
            for (uint32_t c = 0; c < channels; ++c) {
                float& v = capture[i * channels + c];
                v = std::isfinite(v) ? std::clamp(v, -1.0f, 1.0f) : 0.0f;
                sum += v;
                peak = std::max(peak, std::abs(v));
            }
            middle_[i] = toInt16(sum / static_cast<float>(channels));
        }
        speex_preprocess_run(gain_.get(), middle_.data());
        spx_int32_t db = 0;
        speex_preprocess_ctl(gain_.get(), SPEEX_PREPROCESS_GET_AGC_GAIN, &db);
        const float most = peak > 0 ? std::max(1.0f, kPeak / peak) : 1e3f; // a signal that is louder by itself is not touched for it
        const float from = std::min(lastGain_, most);
        const float to = std::min(std::pow(10.0f, static_cast<float>(db) / 20.0f), most);
        for (uint32_t i = 0; i < frames_; ++i) {
            const float g = from + (to - from) * static_cast<float>(i + 1) / static_cast<float>(frames_);
            for (uint32_t c = 0; c < channels; ++c) {
                float& v = capture[i * channels + c];
                v = std::clamp(v * g, -1.0f, 1.0f);
            }
        }
        lastGain_ = to;
    }

    const VoiceDesc desc_;
    const uint32_t frames_;
    std::vector<Channel> channels_;
    Preprocess gain_{nullptr, &speex_preprocess_state_destroy};
    float lastGain_ = 1;
    std::vector<spx_int16_t> in_, out_, played_, middle_;
};

} // namespace

std::unique_ptr<IVoiceProcessor> makeSpeexProcessor(const VoiceDesc& desc) {
    if (!desc.echo && !desc.noise && !desc.gain) {
        return nullptr;
    }
    return std::make_unique<SpeexProcessor>(desc);
}

} // namespace eng::audio
