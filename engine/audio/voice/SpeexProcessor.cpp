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
#include <cstdint>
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

// How much of a processed signal is heard. While the program runs it goes from one block to the next.
struct Blend {
    bool on = false;
    uint32_t warm = 0;       // blocks until it is heard
    float before = 0, now = 0; // at the ends of the block
    void step() {
        before = now;
        if (!on) {
            now = 0;
        } else if (warm > 0) {
            --warm;
        } else {
            now = 1;
        }
    }
    bool over() const { return !on && now == 0; }
    bool full() const { return before == 1 && now == 1; }
    bool silent() const { return before == 0 && now == 0; }
    float at(uint32_t i, uint32_t frames) const { return before + (now - before) * static_cast<float>(i + 1) / static_cast<float>(frames); }
};

class SpeexProcessor final : public IVoiceProcessor {
public:
    explicit SpeexProcessor(const VoiceDesc& desc)
        : rate_(desc.sampleRate), channelCount_(desc.channels), frames_(voiceBlockFrames(desc.sampleRate)), channels_(desc.channels),
          in_(frames_), out_(frames_), played_(frames_), middle_(frames_) {
        set(desc.steps);
        for (Blend* blend : {&echo_, &clean_}) { // from the first block on: there is nothing before it
            blend->warm = 0;
            blend->now = blend->on ? 1.0f : 0.0f;
        }
    }

    void set(const MicProcessing& steps) override {
        const bool clean = steps.echoCancellation || steps.noiseSuppression; // the preprocessor also takes the rest of the echo
        for (Channel& channel : channels_) { // the new states first: they may throw
            if (clean && !channel.preprocess) {
                channel.preprocess = preprocess();
                clean_.warm = kWarmBlocks;
            }
            if (steps.echoCancellation && !channel.echo) {
                channel.echo = echo();
                echo_.warm = kWarmBlocks;
            } else if (steps.echoCancellation && !steps_.echoCancellation) { // it was fading: the played signal is another one
                speex_echo_state_reset(channel.echo.get());
            }
        }
        if (steps.autoGain && !gain_) {
            gain_ = gainControl();
            lastGain_ = 1;
        }
        for (Channel& channel : channels_) {
            if (channel.preprocess) {
                speex_preprocess_ctl(channel.preprocess.get(), SPEEX_PREPROCESS_SET_ECHO_STATE, channel.echo.get());
                int decibels = steps.noiseSuppression ? kNoiseDecibels : 0; // 0: only what is left of the echo
                speex_preprocess_ctl(channel.preprocess.get(), SPEEX_PREPROCESS_SET_NOISE_SUPPRESS, &decibels);
            }
        }
        steps_ = steps;
        echo_.on = steps.echoCancellation;
        clean_.on = clean;
    }

    bool idle() const override { return !channels_[0].echo && !channels_[0].preprocess && !gain_; }

    void process(float* capture, const float* playedOut, uint32_t frames) override {
        if (frames != frames_) {
            return;
        }
        if (playedOut) {
            std::transform(playedOut, playedOut + frames, played_.begin(), toInt16);
        } else {
            std::ranges::fill(played_, spx_int16_t{0});
        }
        echo_.step();
        clean_.step();
        for (uint32_t c = 0; c < channelCount_; ++c) {
            Channel& channel = channels_[c];
            if (!channel.preprocess) {
                continue;
            }
            for (uint32_t i = 0; i < frames; ++i) {
                in_[i] = toInt16(capture[i * channelCount_ + c]);
            }
            if (channel.echo) {
                speex_echo_cancellation(channel.echo.get(), in_.data(), played_.data(), out_.data());
                for (uint32_t i = 0; i < frames; ++i) {
                    in_[i] = echo_.full() ? out_[i] : toInt16(mixed(toFloat(in_[i]), toFloat(out_[i]), echo_.at(i, frames)));
                }
            }
            std::ranges::copy(in_, out_.begin());
            speex_preprocess_run(channel.preprocess.get(), out_.data());
            for (uint32_t i = 0; i < frames && !clean_.silent(); ++i) { // silent: the samples stay as they are, to the last bit
                capture[i * channelCount_ + c] =
                    clean_.full() ? toFloat(out_[i]) : mixed(toFloat(in_[i]), toFloat(out_[i]), clean_.at(i, frames));
            }
        }
        if (gain_) {
            applyGain(capture);
        }
        dropUnused();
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
        for (const auto& [on, name] : {std::pair{steps_.echoCancellation, "echo"}, {steps_.noiseSuppression, "noise"}, {steps_.autoGain, "gain"}}) {
            if (on) {
                text += (text.empty() ? "speexdsp: " : ", ") + std::string(name);
            }
        }
        return text.empty() ? "none" : text;
    }

private:
    static constexpr float kGainLevel = 18700;
    static constexpr int kNoiseDecibels = -15;
    static constexpr uint32_t kWarmBlocks = 2; // the preprocessor gives a block one block later: it is whole from the second one on

    struct Channel {
        Echo echo{nullptr, &speex_echo_state_destroy};
        Preprocess preprocess{nullptr, &speex_preprocess_state_destroy}; // there with `echo` too; goes first: it knows `echo`
    };

    static float mixed(float from, float to, float share) { return from + (to - from) * share; }

    Echo echo() const {
        int rate = static_cast<int>(rate_);
        Echo state(speex_echo_state_init(static_cast<int>(frames_), static_cast<int>(PlayedSignal::kEchoSeconds * rate)), &speex_echo_state_destroy);
        if (!state) {
            throw std::bad_alloc();
        }
        speex_echo_ctl(state.get(), SPEEX_ECHO_SET_SAMPLING_RATE, &rate);
        return state;
    }

    Preprocess preprocess() const {
        Preprocess state(speex_preprocess_state_init(static_cast<int>(frames_), static_cast<int>(rate_)), &speex_preprocess_state_destroy);
        if (!state) {
            throw std::bad_alloc();
        }
        return state;
    }

    Preprocess gainControl() const {
        Preprocess state = preprocess();
        int off = 0, on = 1;
        speex_preprocess_ctl(state.get(), SPEEX_PREPROCESS_SET_DENOISE, &off);
        speex_preprocess_ctl(state.get(), SPEEX_PREPROCESS_SET_AGC, &on);
        // Speex sums the loudness over the bands of one block, so the level goes with the root of its length. The factor is
        // measured: speech of any level ends near -20 dB (rms) at every rate.
        float level = kGainLevel * std::sqrt(static_cast<float>(frames_) / 512.0f);
        speex_preprocess_ctl(state.get(), SPEEX_PREPROCESS_SET_AGC_LEVEL, &level);
        return state;
    }

    void dropUnused() { // what is off and has faded
        for (Channel& channel : channels_) {
            if (channel.echo && echo_.over()) {
                if (channel.preprocess) {
                    speex_preprocess_ctl(channel.preprocess.get(), SPEEX_PREPROCESS_SET_ECHO_STATE, nullptr);
                }
                channel.echo.reset();
            }
            if (channel.preprocess && clean_.over()) {
                channel.preprocess.reset();
            }
        }
        if (gain_ && !steps_.autoGain) { // applyGain has brought it to 1
            gain_.reset();
        }
    }

    void applyGain(float* capture) {
        const uint32_t channels = channelCount_;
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
        const float to = steps_.autoGain ? std::min(std::pow(10.0f, static_cast<float>(db) / 20.0f), most) : 1.0f;
        for (uint32_t i = 0; i < frames_; ++i) {
            const float g = from + (to - from) * static_cast<float>(i + 1) / static_cast<float>(frames_);
            for (uint32_t c = 0; c < channels; ++c) {
                float& v = capture[i * channels + c];
                v = std::clamp(v * g, -1.0f, 1.0f);
            }
        }
        lastGain_ = to;
    }

    const uint32_t rate_, channelCount_, frames_;
    MicProcessing steps_; // that are on
    std::vector<Channel> channels_;
    Blend echo_, clean_;  // of the two states of a channel; the gain itself needs none
    Preprocess gain_{nullptr, &speex_preprocess_state_destroy};
    float lastGain_ = 1;
    std::vector<spx_int16_t> in_, out_, played_, middle_;
};

} // namespace

std::unique_ptr<IVoiceProcessor> makeSpeexProcessor(const VoiceDesc& desc) {
    return std::make_unique<SpeexProcessor>(desc);
}

} // namespace eng::audio
