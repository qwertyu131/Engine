#pragma once
// Streamed sounds (plan F17 Task 3).
#include "audio/Decoder.h"
#include "audio/rt/Block.h"

namespace eng::audio {

// One playing file stream: a ring of au.Stream.BufferMs that the worker or soundsFill fills and the mixer reads.
class StreamVoice final : public rt::ISourceStream {
public:
    uint32_t read(float* out, uint32_t frames) noexcept override;
    bool finished() const noexcept override;
};

} // namespace eng::audio
