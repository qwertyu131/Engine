#include "audio/Decoder.h"

#include "audio/NotBuilt.h"

namespace eng::audio {
namespace {

class Empty final : public IByteSource {
public:
    size_t read(void*, size_t) override { return 0; }
    bool seek(uint64_t position) override { return position == 0; }
    uint64_t position() const override { return 0; }
    uint64_t size() const override { return 0; }
};

} // namespace

// Neutral bodies: F17 Task 3 replaces them.
Result<std::unique_ptr<IByteSource>> openFile(const std::filesystem::path&) {
    return notBuilt(3);
}
std::unique_ptr<IByteSource> openMemory(std::span<const std::byte>) {
    return std::make_unique<Empty>();
}
Result<std::unique_ptr<IDecoder>> openDecoder(std::unique_ptr<IByteSource>) {
    return notBuilt(3);
}

} // namespace eng::audio
