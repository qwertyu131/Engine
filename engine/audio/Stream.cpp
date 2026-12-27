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
    target_ = std::make_shared<Segment>(desc_, desc_.startFrame, 0);
    target_->heard = true; // Audio::play decodes the first frames itself
    alive_.push_back(target_);
    current_ = target_.get();
}

// --- reader

uint32_t StreamVoice::read(float* out, uint32_t frames) noexcept {
    const auto got = static_cast<uint32_t>(current_->ring.read(out, frames));
    if (got < frames) {
        const bool atEnd = current_->ended.load(std::memory_order_acquire) && current_->ring.available() == 0;
        const bool seeking = !current_->heard || waiting_ || next_.load(std::memory_order_relaxed);
        silence(out, got, frames, desc_.channels, !atEnd && !seeking, desc_.counters);
    }
    current_->heard |= got > 0;
    return got;
}

bool StreamVoice::finished() const noexcept {
    return !waiting_ && !next_.load(std::memory_order_acquire) && current_->ended.load(std::memory_order_acquire) &&
           current_->ring.available() == 0;
}

void StreamVoice::seeked() noexcept {
    ++seeked_;
    if (Segment* next = next_.exchange(nullptr, std::memory_order_acq_rel)) {
        if (waiting_) {
            retire(waiting_);
        }
        waiting_ = next;
    }
    if (waiting_ && waiting_->number <= seeked_) { // else the command of a later seek is still on its way
        retire(current_);
        current_ = waiting_;
        waiting_ = nullptr;
    }
}

void StreamVoice::retire(Segment* segment) noexcept {
    segment->below = retired_.load(std::memory_order_relaxed);
    while (!retired_.compare_exchange_weak(segment->below, segment, std::memory_order_release, std::memory_order_relaxed)) {
    } // again only when `collect` has just emptied it
}

// --- control

void StreamVoice::seek(uint64_t frame) {
    auto segment = std::make_shared<Segment>(desc_, frame, ++seeks_);
    collect();
    alive_.push_back(segment);
    if (Segment* skipped = next_.exchange(segment.get(), std::memory_order_acq_rel)) { // the reader never saw it
        std::erase_if(alive_, [skipped](const auto& s) { return s.get() == skipped; });
    }
    const std::lock_guard lock(mutex_);
    target_ = std::move(segment);
}

void StreamVoice::collect() {
    for (Segment* old = retired_.exchange(nullptr, std::memory_order_acquire); old;) {
        Segment* const below = old->below;
        std::erase_if(alive_, [old](const auto& s) { return s.get() == old; });
        old = below;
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
