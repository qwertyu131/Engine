#include "audio/Sound.h"

#include "audio/NotBuilt.h"

namespace eng::audio {

// Neutral body: F17 Task 3 replaces it.
Result<DecodedSound> decodeAll(IDecoder&, uint64_t) {
    return notBuilt(3);
}

} // namespace eng::audio
