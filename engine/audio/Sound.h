#pragma once
// A decoded sound in memory (plan F17 Task 3).
#include "audio/Decoder.h"

#include <vector>

namespace eng::audio {

struct DecodedSound {
    SoundInfo info;
    std::vector<float> samples; // interleaved
};
Result<DecodedSound> decodeAll(IDecoder&, uint64_t maxBytes); // Error 2 above maxBytes

} // namespace eng::audio
