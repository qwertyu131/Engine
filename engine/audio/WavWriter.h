#pragma once
// Writes a WAV file whose header is right after a crash too (plan F17 Task 6).
#include <engine/audio/Capture.h>

#include <memory>
#include <span>

namespace eng::audio {

class WavWriter {
public:
    static constexpr uint64_t kMaxBytes = (uint64_t{4} << 30) - (uint64_t{1} << 20); // the sizes in the header have 32 bits

    // Refuses an existing file unless RecordDesc::overwrite; makes no directory. `maxBytes` is of the whole file.
    static Result<std::unique_ptr<WavWriter>> open(const RecordDesc&, uint32_t sampleRate, uint32_t channels,
                                                   uint64_t maxBytes = kMaxBytes);
    ~WavWriter(); // closes
    WavWriter(const WavWriter&) = delete;
    WavWriter& operator=(const WavWriter&) = delete;

    // Each second of signal the sizes in the header are brought up to date: a program that dies leaves a readable file. An Error when
    // the disk is full, or when the file is: then the frames that fitted are in it, and full() is true.
    Result<void> write(std::span<const float> interleaved);
    bool full() const;
    Result<RecordInfo> close(); // frames and seconds; again: the same answer

private:
    struct Impl;
    explicit WavWriter(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};

} // namespace eng::audio
