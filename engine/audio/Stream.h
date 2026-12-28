#pragma once
// Streamed sounds (plan F17 Task 3): files that are decoded while they play, and PCM that the host writes.
#include "audio/Decoder.h"
#include "audio/rt/Block.h"
#include "audio/rt/FrameRing.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace eng::audio {

// One playing file stream. Three sides, each one thread at a time:
//   real-time  read, finished, seeked: atomics and one ring, nothing else
//   filler     fill: decodes ahead (the pump thread, or soundsFill); the only user of the decoder after the constructor
//   control    seek, collect
// A seek makes a new ring, which is filled at once. The reader changes over in `seeked`, when the mixer applies the command of that
// seek and sets its position, so the two agree. Of several seeks on their way only the last one is played.
class StreamVoice final : public rt::ISourceStream {
public:
    struct Desc {
        uint32_t channels = 0;       // of the decoder
        size_t ringFrames = 0;       // how far fill decodes ahead
        uint64_t startFrame = 0;
        bool loop = false;           // [loopStart, loopEnd); loopEnd 0 or behind the end = the end of the file
        uint64_t loopStart = 0, loopEnd = 0;
        rt::Counters* counters = nullptr; // outlives the voice
    };
    StreamVoice(std::unique_ptr<IDecoder>, const Desc&);

    // The rest of `out` is filled with zeros. Fewer frames before the end count as one starved block, but not while a seek is on its
    // way or its first frames are not decoded yet: that silence is short, and no buffer was too small.
    uint32_t read(float* out, uint32_t frames) noexcept override;
    bool finished() const noexcept override; // not while a seek is on its way
    void seeked() noexcept override;

    void fill(size_t frames = SIZE_MAX) noexcept; // until so many frames are ready, or the ring is full, or the sound ends
    size_t ready() const noexcept;                // frames; filler side

    void seek(uint64_t frame); // one `seeked` follows. A frame beyond the end ends the stream, or wraps when it loops
    void collect();            // frees what the reader has left behind; now and then

private:
    struct Segment { // what plays from one start or seek on
        Segment(const Desc& desc, uint64_t first, uint64_t seek) : ring(desc.ringFrames, desc.channels), start(first), number(seek) {}
        rt::FrameRing ring;
        const uint64_t start;
        const uint64_t number;          // of the seek; 0 = the start
        std::atomic<bool> ended{false}; // nothing more comes
        bool heard = false;             // reader: it gave a frame
        Segment* below = nullptr;       // in the stack `retired_`
    };

    void start(uint64_t frame);
    void retire(Segment*) noexcept;
    uint64_t produce(uint64_t frames); // decodes into scratch_, wraps; 0 = the end
    bool wrap();

    const Desc desc_;
    const uint64_t loopEnd_; // UINT64_MAX = the end of the file

    // filler
    std::unique_ptr<IDecoder> decoder_;
    std::shared_ptr<Segment> filling_;
    std::vector<float> scratch_;
    uint64_t position_ = 0;   // of the decoder
    bool usable_ = true;      // false after a seek that failed
    std::vector<float> loop_; // a short loop range is decoded once
    size_t loopFrame_ = 0;    // the next one of loop_
    bool fromLoop_ = false;

    // control -> filler
    mutable std::mutex mutex_; // never taken by the reader
    std::shared_ptr<Segment> target_;

    // control -> reader -> control
    std::vector<std::shared_ptr<Segment>> alive_; // control: all that the reader can see
    uint64_t seeks_ = 0;                          // control
    std::atomic<Segment*> next_{nullptr};
    std::atomic<Segment*> retired_{nullptr}; // a stack: the reader pushes, `collect` takes all
    Segment* current_ = nullptr;             // reader
    Segment* waiting_ = nullptr;             // reader: taken from next_, its command has not come yet
    uint64_t seeked_ = 0;                    // reader: calls so far
};

// Audio::createPcmStream: the ring outlives the voice that plays it, and the other way round.
struct PcmRing {
    PcmRing(size_t frames, uint32_t channels) : ring(frames, channels) {}
    rt::FrameRing ring;               // control side writes
    std::atomic<bool> released{false}; // no more writes: the voice ends when the ring is empty
};
class PcmVoice final : public rt::ISourceStream {
public:
    PcmVoice(std::shared_ptr<PcmRing> ring, rt::Counters* counters) : ring_(std::move(ring)), counters_(counters) {}
    uint32_t read(float* out, uint32_t frames) noexcept override; // as StreamVoice
    bool finished() const noexcept override;

private:
    std::shared_ptr<PcmRing> ring_;
    rt::Counters* counters_;
};

} // namespace eng::audio
