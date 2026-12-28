#pragma once
// File formats (plan F17 Task 3): WAV, FLAC, MP3 (miniaudio), Vorbis (stb_vorbis), Opus (opusfile).
//
// Files are hostile: every size that a header names is checked against what the file holds, or it only limits, and never sizes an
// allocation. A damaged file is an Error or a shorter sound. A decoder is used by one thread at a time.
#include <engine/Result.h>
#include <engine/audio/Types.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

namespace eng::audio {

using Bytes = std::shared_ptr<const std::vector<std::byte>>;

class IByteSource {
public:
    virtual ~IByteSource() = default;
    virtual size_t read(void* out, size_t bytes) = 0; // fewer at the end or on an error
    virtual bool seek(uint64_t position) = 0;         // from the start; false beyond the end
    virtual uint64_t position() const = 0;
    virtual uint64_t size() const = 0;
    virtual Bytes memory() const { return nullptr; } // the whole file, when it is in memory anyway
};
Result<std::unique_ptr<IByteSource>> openFile(const std::filesystem::path&);
std::unique_ptr<IByteSource> openMemory(std::span<const std::byte>); // copies
std::unique_ptr<IByteSource> openMemory(Bytes);                      // shares
Bytes readWhole(IByteSource&);                                       // null when the file cannot be read to its end

class IDecoder {
public:
    virtual ~IDecoder() = default;
    // As the header says; decoding can give another count of frames. 0 = the header does not say. `format` is "wav", "flac", "mp3",
    // "vorbis" or "opus".
    virtual SoundInfo info() const = 0;
    // Interleaved, in the channel order of WAVE files. The count that was decoded; fewer than asked for is no end, only 0 is.
    virtual uint64_t read(float* out, uint64_t frames) = 0;
    virtual bool seek(uint64_t frame) = 0; // false: no such frame; read then gives nothing until a seek succeeds
};
Result<std::unique_ptr<IDecoder>> openDecoder(std::unique_ptr<IByteSource>); // by content, never by file name

// What a sound may be, wherever it comes from: 1 to 8 channels, 1000 to 384000 Hz. Else Error 2.
Result<void> checkSoundFormat(uint32_t channels, uint32_t sampleRate);

// Vorbis and Opus store surround channels in their own order. Channel i of a WAVE file is channel [i] of the result; null when the
// orders are the same.
const uint8_t* vorbisChannelOrder(uint32_t channels) noexcept;

} // namespace eng::audio
