#include "audio/Sound.h"

#include "audio/rt/Block.h"

#include <algorithm>
#include <format>

namespace eng::audio {

Error tooLarge(uint64_t bytes, uint64_t maxBytes) {
    constexpr double kMB = 1 << 20;
    return {2, std::format("audio: the decoded sound has {:.1f} MB, au.Asset.MaxDecodedMB allows {} MB; load it with stream = true",
                           static_cast<double>(bytes) / kMB, static_cast<double>(maxBytes) / kMB)};
}

Result<DecodedSound> decodeAll(IDecoder& decoder, uint64_t maxBytes) {
    constexpr uint64_t kFirst = 1 << 15; // frames
    DecodedSound out;
    out.info = decoder.info();
    const uint32_t channels = out.info.channels;
    const uint64_t frameBytes = channels * sizeof(float);
    const uint64_t maxFrames = maxBytes / frameBytes;
    const uint64_t claimed = out.info.frames;
    if (claimed > maxFrames) {
        return std::unexpected(tooLarge(claimed <= UINT64_MAX / frameBytes ? claimed * frameBytes : UINT64_MAX, maxBytes));
    }
    // The header's count is no more than a hint: the memory grows with what was really decoded.
    uint64_t frames = 0, room = 0;
    for (;;) {
        if (frames == room) {
            if (room == maxFrames) {
                float more[rt::kMaxChannels];
                if (decoder.read(more, 1) > 0) {
                    return std::unexpected(tooLarge(maxBytes + frameBytes, maxBytes));
                }
                break;
            }
            room = std::min(std::max(kFirst, frames * 2), maxFrames);
            if (claimed > frames) {
                room = std::min(room * 2, claimed);
            }
            out.samples.reserve(static_cast<size_t>(room * channels));
            out.samples.resize(static_cast<size_t>(room * channels));
        }
        const uint64_t got = decoder.read(out.samples.data() + frames * channels, room - frames);
        if (got == 0) {
            break;
        }
        frames += got;
    }
    out.samples.resize(static_cast<size_t>(frames * channels));
    if (out.samples.capacity() - out.samples.size() > out.samples.size() / 8) {
        out.samples.shrink_to_fit();
    }
    out.info.frames = frames;
    return out;
}

} // namespace eng::audio
