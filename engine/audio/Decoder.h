#pragma once
// File formats (plan F17 Task 3).
#include <engine/Result.h>
#include <engine/audio/Types.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>

namespace eng::audio {

class IByteSource {
public:
    virtual ~IByteSource() = default;
    virtual size_t read(void* out, size_t bytes) = 0; // fewer at the end or on an error
    virtual bool seek(uint64_t position) = 0;         // from the start
    virtual uint64_t position() const = 0;
    virtual uint64_t size() const = 0;
};
Result<std::unique_ptr<IByteSource>> openFile(const std::filesystem::path&);
std::unique_ptr<IByteSource> openMemory(std::span<const std::byte>); // copies

class IDecoder {
public:
    virtual ~IDecoder() = default;
    virtual SoundInfo info() const = 0;
    virtual uint64_t read(float* out, uint64_t frames) = 0;
    virtual bool seek(uint64_t frame) = 0;
};
Result<std::unique_ptr<IDecoder>> openDecoder(std::unique_ptr<IByteSource>); // by content, never by file name

} // namespace eng::audio
