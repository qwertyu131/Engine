#pragma once
// Queues between the control side and the real-time side (plan F17): one thread pushes, one thread pops, nobody waits.
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324) // padding because of alignas: each side writes its own cache line
#endif

namespace eng::audio::rt {

// Holds exactly N items. push = false when full, pop = false when empty.
template <class T, size_t N>
class Spsc {
    static_assert(N > 0 && (N & (N - 1)) == 0, "N is a power of two");
    static_assert(std::is_trivially_copyable_v<T>, "an item is copied on both sides");

public:
    static constexpr size_t kCapacity = N;

    bool push(const T& item) noexcept { return pushAll({&item, 1}); }

    // All items or none; the other side sees them at once.
    bool pushAll(std::span<const T> items) noexcept {
        const uint64_t tail = tail_.load(std::memory_order_relaxed);
        if (items.size() > N - static_cast<size_t>(tail - head_.load(std::memory_order_acquire))) {
            return false;
        }
        for (size_t i = 0; i < items.size(); ++i) {
            items_[static_cast<size_t>(tail + i) & (N - 1)] = items[i];
        }
        tail_.store(tail + items.size(), std::memory_order_relaxed);
        return true;
    }

    bool pop(T& item) noexcept {
        const uint64_t head = head_.load(std::memory_order_relaxed);
        if (head == tail_.load(std::memory_order_acquire)) {
            return false;
        }
        item = items_[static_cast<size_t>(head) & (N - 1)];
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    // Exact on the side that calls it: the pusher sees at least the real count, the popper at most.
    size_t size() const noexcept {
        const uint64_t head = head_.load(std::memory_order_acquire); // first: head never passes the tail read after it
        return static_cast<size_t>(tail_.load(std::memory_order_acquire) - head);
    }

private:
    alignas(64) std::atomic<uint64_t> head_{0}; // items popped
    alignas(64) std::atomic<uint64_t> tail_{0}; // items pushed
    alignas(64) std::array<T, N> items_{};
};

} // namespace eng::audio::rt

#ifdef _MSC_VER
#pragma warning(pop)
#endif
