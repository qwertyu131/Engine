#include "audio/Stream.h"

namespace eng::audio {

// Neutral bodies: F17 Task 3 replaces them.
uint32_t StreamVoice::read(float*, uint32_t) noexcept {
    return 0;
}
bool StreamVoice::finished() const noexcept {
    return true;
}

} // namespace eng::audio
