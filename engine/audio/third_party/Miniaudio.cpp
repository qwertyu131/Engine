#include "audio/third_party/Miniaudio.h"

#include <cstdlib>

namespace eng::audio {

ma_allocation_callbacks& miniaudioAllocations() noexcept {
    // Named, not left null: the file decoders take null functions for a failed allocation (ma_malloc); only ma_context_init and
    // ma_device_init replace them.
    static ma_allocation_callbacks callbacks{
        .pUserData = nullptr,
        .onMalloc = [](size_t size, void*) { return std::malloc(size); },
        .onRealloc = [](void* p, size_t size, void*) { return std::realloc(p, size); },
        .onFree = [](void* p, void*) { std::free(p); },
    };
    return callbacks;
}

} // namespace eng::audio
