#pragma once
// The block loop (plan F17 Task 1): commands in, mixed frames out, engine events back.
//
// Sides: submit, popEvent and clock belong to the control side. render belongs to the one thread that pulls the output (a device
// callback, or the control side with Output::Null and Offline). applyCommands is for the control side while nobody calls render.
//
// About 1 MB because of its queues: make it on the heap.
#include "audio/rt/Guard.h"
#include "audio/rt/Mixer.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <span>

namespace eng::audio::rt {

class Renderer {
public:
    explicit Renderer(const MixerDesc&); // `events` is replaced by the own queue; `counters` outlives the renderer
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // All of them take effect at the start of the same block, or false: no room now, nothing was taken.
    bool submit(std::span<const Command> group) noexcept { return commands_.pushAll(group); }
    bool popEvent(EngineEvent& event) noexcept { return events_.pop(event); }
    uint64_t clock() const noexcept { return clock_.load(std::memory_order_acquire); } // frames handed out by render

    // Any count of frames: what is left of the last block is used first. Marks itself with CallbackScope.
    void render(float* interleaved, uint32_t frames) noexcept ENG_RT;
    // Takes the waiting commands without rendering: a stopped output must not let them pile up.
    void applyCommands() noexcept;

    // For the values that Mixer publishes through atomics (positions, levels), and for its tests.
    Mixer& mixer() noexcept { return mixer_; }

private:
    void giveTapBack() noexcept;

    MixerDesc desc_;
    Spsc<Command, kCommandCapacity> commands_;
    EventQueue events_;
    Mixer mixer_;
    std::atomic<uint64_t> clock_{0};
    std::array<float, size_t{kBlockFrames} * kMaxChannels> block_{};
    uint32_t used_ = kBlockFrames; // frames of block_ that were handed out
    IOutputTap* tap_ = nullptr;
    IOutputTap* oldTap_ = nullptr; // to give back, when events_ has room
};

} // namespace eng::audio::rt
