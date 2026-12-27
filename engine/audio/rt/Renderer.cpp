#include "audio/rt/Renderer.h"

#include "audio/rt/Guard.h"
#include "audio/rt/fx/Effect.h"

#include <algorithm>
#include <chrono>

namespace eng::audio::rt {
namespace {

MixerDesc withQueue(MixerDesc desc, EventQueue& events) {
    desc.events = &events;
    return desc;
}

} // namespace

Renderer::Renderer(const MixerDesc& desc) : desc_(withQueue(desc, events_)), mixer_(desc_) {}

void Renderer::render(float* out, uint32_t frames) noexcept {
    const CallbackScope callback;
    const DenormalScope denormals;
    const auto start = std::chrono::steady_clock::now(); // no system call on our platforms: a counter of the CPU
    uint32_t left = frames;
    while (left > 0) {
        if (used_ == kBlockFrames) {
            applyCommands();
            mixer_.renderBlock(block_.data());
            if (tap_) {
                tap_->write(block_.data(), kBlockFrames, desc_.channels);
            }
            used_ = 0;
        }
        const uint32_t part = std::min(left, kBlockFrames - used_);
        out = std::copy_n(block_.data() + size_t{used_} * desc_.channels, size_t{part} * desc_.channels, out);
        used_ += part;
        left -= part;
    }
    clock_.store(clock_.load(std::memory_order_relaxed) + frames, std::memory_order_release);
    const auto ns = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
    if (ns > desc_.counters->renderNsPeak.load(std::memory_order_relaxed)) {
        desc_.counters->renderNsPeak.store(ns, std::memory_order_relaxed);
    }
}

void Renderer::applyCommands() noexcept {
    giveTapBack();
    // Only what is there now: the control side may push while this runs.
    Command command;
    for (size_t n = commands_.size(); n > 0 && commands_.pop(command); --n) {
        if (const auto* change = std::get_if<cmd::SetOutputTap>(&command)) {
            oldTap_ = tap_;
            tap_ = change->tap;
            giveTapBack();
        } else {
            mixer_.apply(command);
        }
    }
}

void Renderer::giveTapBack() noexcept {
    if (oldTap_ && events_.push(evt::TapReleased{oldTap_})) {
        oldTap_ = nullptr;
    }
}

} // namespace eng::audio::rt
