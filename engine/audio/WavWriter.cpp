#include "audio/WavWriter.h"

#include "audio/NotBuilt.h"

namespace eng::audio {

struct WavWriter::Impl {};

// Neutral bodies: F17 Task 6 replaces them.
WavWriter::WavWriter(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
WavWriter::~WavWriter() = default;

Result<std::unique_ptr<WavWriter>> WavWriter::open(const RecordDesc&, uint32_t, uint32_t) {
    return notBuilt(6);
}
Result<void> WavWriter::write(std::span<const float>) {
    return notBuilt(6);
}
Result<RecordInfo> WavWriter::close() {
    return notBuilt(6);
}

} // namespace eng::audio
