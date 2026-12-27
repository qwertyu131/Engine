#include "audio/third_party/Miniaudio.h"

namespace eng::audio {

ma_allocation_callbacks& miniaudioAllocations() noexcept {
    static ma_allocation_callbacks callbacks{}; // all null = the defaults
    return callbacks;
}

} // namespace eng::audio
