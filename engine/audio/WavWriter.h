#pragma once
// Writes a WAV file whose header is right after a crash too (plan F17 Task 6).
#include <engine/audio/Capture.h>

#include <memory>
#include <span>

namespace eng::audio {

class WavWriter {
public:
    static Result<std::unique_ptr<WavWriter>> open(const RecordDesc&, uint32_t sampleRate, uint32_t channels);
    ~WavWriter(); // closes
    WavWriter(const WavWriter&) = delete;
    WavWriter& operator=(const WavWriter&) = delete;

    Result<void> write(std::span<const float> interleaved);
    Result<RecordInfo> close();

private:
    struct Impl;
    explicit WavWriter(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};

} // namespace eng::audio
