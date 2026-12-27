#include "audio/Stream.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace eng::audio {
namespace {

constexpr size_t kChunkFrames = 1024;     // decoded at once; a seek waits for no more than this
constexpr uint64_t kLoopFrames = 1 << 14; // a loop range up to this length stays decoded: a seek for every round costs too much

// The rest of a read that got too little.
void silence(float* out, uint32_t got, uint32_t frames, uint32_t channels, bool starved, rt::Counters* counters) noexcept {
    std::fill(out + size_t{got} * channels, out + size_t{frames} * channels, 0.0f);
    if (starved) {
        counters->streamStarved.fetch_add(1, std::memory_order_relaxed);
    }
}

} // namespace

// -------------------------------------------------------------------------------------------- StreamVoice

StreamVoice::StreamVoice(std::unique_ptr<IDecoder> decoder, const Desc& desc)
    : desc_(desc), loopEnd_(desc.loopEnd == 0 ? UINT64_MAX : desc.loopEnd), decoder_(std::move(decoder)),
      scratch_(kChunkFrames * desc.channels) {
    target_ = std::make_shared<Segment>(desc_.ringFrames, desc_.channels, desc_.startFrame);
    alive_.push_back(target_);
    current_ = target_.get();
}

// --- reader

uint32_t StreamVoice::read(float* out, uint32_t frames) noexcept {
    // The place for the old ring is free again as soon as the control side has collected; until then the old ring goes on.
    if (next_.load(std::memory_order_relaxed) && !retired_.load(std::memory_order_acquire)) {
        if (Segment* next = next_.exchange(nullptr, std::memory_order_acq_rel)) {
            retired_.store(current_, std::memory_order_release);
            current_ = next;
        }
    }
    const auto got = static_cast<uint32_t>(current_->ring.read(out, frames));
    if (got < frames) {
        const bool atEnd = current_->ended.load(std::memory_order_acquire) && current_->ring.available() == 0;
        silence(out, got, frames, desc_.channels, !atEnd, desc_.counters);
    }
    return got;
}

bool StreamVoice::finished() const noexcept {
    return !next_.load(std::memory_order_acquire) && current_->ended.load(std::memory_order_acquire) &&
           current_->ring.available() == 0;
}

// --- control

void StreamVoice::seek(uint64_t frame) {
    auto segment = std::make_shared<Segment>(desc_.ringFrames, desc_.channels, frame);
    collect();
    alive_.push_back(segment);
    {
        const std::lock_guard lock(mutex_);
        target_ = segment;
    }
    if (Segment* skipped = next_.exchange(segment.get(), std::memory_order_acq_rel)) { // the reader never saw it
        std::erase_if(alive_, [skipped](const auto& s) { return s.get() == skipped; });
    }
}

void StreamVoice::collect() {
    if (Segment* old = retired_.exchange(nullptr, std::memory_order_acq_rel)) {
        std::erase_if(alive_, [old](const auto& s) { return s.get() == old; });
    }
}

// --- filler

size_t StreamVoice::ready() const noexcept {
    const std::lock_guard lock(mutex_);
    return target_->ended.load(std::memory_order_relaxed) ? SIZE_MAX : target_->ring.available();
}

void StreamVoice::fill(size_t frames) noexcept {
    try {
        for (;;) {
            std::shared_ptr<Segment> target;
            {
                const std::lock_guard lock(mutex_);
                target = target_;
            }
            if (target != filling_) {
                filling_ = std::move(target);
                start(filling_->start);
            }
            rt::FrameRing& ring = filling_->ring;
            const size_t available = ring.available();
            if (filling_->ended.load(std::memory_order_relaxed) || available >= std::min(frames, ring.capacity())) {
                return;
            }
            const uint64_t got = produce(std::min(kChunkFrames, ring.capacity() - available));
            if (got == 0) {
                filling_->ended.store(true, std::memory_order_release);
                return;
            }
            ring.write(scratch_.data(), static_cast<size_t>(got));
        }
    } catch (...) { // no memory: the sound ends
        if (filling_) {
            filling_->ended.store(true, std::memory_order_release);
        }
    }
}

void StreamVoice::start(uint64_t frame) {
    if (desc_.loop && frame >= loopEnd_) {
        frame = desc_.loopStart + (frame - desc_.loopStart) % (loopEnd_ - desc_.loopStart);
    }
    fromLoop_ = false;
    usable_ = (frame == position_ && usable_) || decoder_->seek(frame);
    position_ = frame;
}

uint64_t StreamVoice::produce(uint64_t frames) {
    for (bool wrapped = false;; wrapped = true) {
        uint64_t got = 0;
        if (fromLoop_) {
            const size_t loopFrames = loop_.size() / desc_.channels;
            got = std::min<uint64_t>(frames, loopFrames - loopFrame_);
            std::copy_n(loop_.data() + loopFrame_ * desc_.channels, static_cast<size_t>(got) * desc_.channels, scratch_.data());
            loopFrame_ += static_cast<size_t>(got);
        } else if (usable_) {
            const uint64_t left = desc_.loop ? loopEnd_ - std::min(loopEnd_, position_) : frames;
            got = decoder_->read(scratch_.data(), std::min(frames, left));
            position_ += got;
        }
        if (got > 0) {
            return got;
        }
        if (!desc_.loop || wrapped || !wrap()) { // a loop range without a frame: the end
            return 0;
        }
    }
}

bool StreamVoice::wrap() {
    if (loop_.empty() && usable_ && position_ > desc_.loopStart && position_ - desc_.loopStart <= kLoopFrames) {
        std::vector<float> range(static_cast<size_t>(position_ - desc_.loopStart) * desc_.channels);
        size_t samples = 0;
        if (decoder_->seek(desc_.loopStart)) {
            while (samples < range.size()) {
                const uint64_t got = decoder_->read(range.data() + samples, (range.size() - samples) / desc_.channels);
                if (got == 0) {
                    break;
                }
                samples += static_cast<size_t>(got) * desc_.channels;
            }
        }
        range.resize(samples);
        loop_ = std::move(range);
        usable_ = false; // the next start seeks
    }
    if (!loop_.empty()) {
        fromLoop_ = true;
        loopFrame_ = 0;
        return true;
    }
    usable_ = decoder_->seek(desc_.loopStart);
    position_ = desc_.loopStart;
    return usable_;
}

// ----------------------------------------------------------------------------------------------- PcmVoice

uint32_t PcmVoice::read(float* out, uint32_t frames) noexcept {
    const auto got = static_cast<uint32_t>(ring_->ring.read(out, frames));
    if (got < frames) {
        silence(out, got, frames, ring_->ring.channels(), !finished(), counters_);
    }
    return got;
}
bool PcmVoice::finished() const noexcept {
    return ring_->released.load(std::memory_order_acquire) && ring_->ring.available() == 0;
}

} // namespace eng::audio
