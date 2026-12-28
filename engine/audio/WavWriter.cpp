#include "audio/WavWriter.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <share.h>
#endif

namespace eng::audio {
namespace {

struct FileCloser {
    void operator()(std::FILE* file) const { std::fclose(file); }
};
using File = std::unique_ptr<std::FILE, FileCloser>;

// New files are made with "x", so no other program can put a file there between a check and the open. Others may read meanwhile.
File openForWriting(const std::filesystem::path& path, bool overwrite) {
#ifdef _WIN32
    return File(_wfsopen(path.c_str(), overwrite ? L"wb" : L"wbx", _SH_DENYWR));
#else
    return File(std::fopen(path.c_str(), overwrite ? "wb" : "wbx"));
#endif
}

std::string utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

uint32_t bytesPerSample(SampleFormat format) {
    return format == SampleFormat::Pcm16 ? 2 : format == SampleFormat::Pcm24 ? 3 : 4;
}

void append(std::vector<uint8_t>& out, uint32_t value, uint32_t bytes) { // little-endian, as WAV
    for (uint32_t i = 0; i < bytes; ++i) {
        out.push_back(static_cast<uint8_t>(value >> (8 * i)));
    }
}
void append(std::vector<uint8_t>& out, const char* id) {
    out.insert(out.end(), id, id + 4);
}

int32_t toInteger(float value, double scale) { // no dither
    if (std::isnan(value)) {
        return 0;
    }
    return static_cast<int32_t>(std::round(std::clamp(static_cast<double>(value) * scale, -scale, scale - 1)));
}

} // namespace

struct WavWriter::Impl {
    std::string name; // UTF-8, for messages
    SampleFormat format{};
    uint32_t sampleRate = 0, channels = 0;
    uint32_t frameBytes = 0;
    uint32_t headerBytes = 0;
    uint64_t maxFrames = 0;
    File file;
    uint64_t frames = 0;
    uint64_t framesInHeader = 0;
    bool failed = false;
    std::vector<uint8_t> bytes; // converted

    std::vector<uint8_t> header(bool closed = false) const {
        const auto dataBytes = static_cast<uint32_t>(frames * frameBytes);
        const bool isFloat = format == SampleFormat::Float32;
        std::vector<uint8_t> h;
        append(h, "RIFF");
        append(h, headerBytes - 8 + dataBytes + (closed ? dataBytes % 2 : 0), 4);
        append(h, "WAVE");
        append(h, "fmt ");
        append(h, isFloat ? 18 : 16, 4);
        append(h, isFloat ? 3 : 1, 2);
        append(h, channels, 2);
        append(h, sampleRate, 4);
        append(h, sampleRate * frameBytes, 4);
        append(h, frameBytes, 2);
        append(h, frameBytes / channels * 8, 2);
        if (isFloat) { // a format other than PCM needs the size of its extension, and `fact`
            append(h, 0, 2);
            append(h, "fact");
            append(h, 4, 4);
            append(h, static_cast<uint32_t>(frames), 4);
        }
        append(h, "data");
        append(h, dataBytes, 4);
        return h;
    }

    bool put(const std::vector<uint8_t>& data) { return std::fwrite(data.data(), 1, data.size(), file.get()) <= data.size(); }

    // The samples reach the system before the sizes that count them.
    bool updateHeader() {
        framesInHeader = frames;
        return std::fflush(file.get()) == 0 && std::fseek(file.get(), 0, SEEK_SET) == 0 && put(header()) &&
               std::fflush(file.get()) <= 0 && std::fseek(file.get(), 0, SEEK_END) == 0;
    }

    std::unexpected<Error> cannotWrite() {
        failed = true;
        return std::unexpected(Error{2, std::format("recording: cannot write {}", name)});
    }
};

WavWriter::WavWriter(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
WavWriter::~WavWriter() {
    (void)close();
}

Result<std::unique_ptr<WavWriter>> WavWriter::open(const RecordDesc& desc, uint32_t sampleRate, uint32_t channels, uint64_t maxBytes) {
    auto impl = std::make_unique<Impl>();
    Impl& w = *impl;
    w.name = utf8(desc.path);
    w.format = desc.format;
    w.sampleRate = sampleRate;
    w.channels = channels;
    w.frameBytes = bytesPerSample(desc.format) * channels;
    w.headerBytes = static_cast<uint32_t>(w.header().size());
    w.maxFrames = (std::min(maxBytes, kMaxBytes) - w.headerBytes - 1) / w.frameBytes; // 1: the padding
    errno = 0;
    w.file = openForWriting(desc.path, desc.overwrite);
    if (!w.file) {
        const int error = errno;
        const std::string why = error == EEXIST ? "the file exists already" : std::generic_category().message(error);
        return std::unexpected(Error{2, std::format("recording: cannot create {}: {}", w.name, why)});
    }
    if (!w.updateHeader()) {
        return w.cannotWrite();
    }
    return std::unique_ptr<WavWriter>(new WavWriter(std::move(impl)));
}

Result<void> WavWriter::write(std::span<const float> interleaved) {
    Impl& w = *impl_;
    if (!w.file || w.failed) {
        return w.cannotWrite();
    }
    const uint64_t offered = interleaved.size() / w.channels;
    const uint64_t frames = std::min(offered, w.maxFrames - w.frames);
    const auto samples = interleaved.first(static_cast<size_t>(frames * w.channels));
    w.bytes.clear();
    if (w.format == SampleFormat::Float32) {
        w.bytes.resize(samples.size_bytes()); // every platform here is little-endian
        if (!samples.empty()) {
            std::memcpy(w.bytes.data(), samples.data(), w.bytes.size());
        }
    } else {
        const uint32_t bytes = bytesPerSample(w.format);
        const double scale = w.format == SampleFormat::Pcm16 ? 32768 : 8388608;
        w.bytes.reserve(samples.size() * bytes);
        for (const float v : samples) {
            append(w.bytes, static_cast<uint32_t>(toInteger(v, scale)), bytes);
        }
    }
    if (!w.put(w.bytes)) {
        return w.cannotWrite();
    }
    w.frames += frames;
    if (w.frames - w.framesInHeader >= w.sampleRate && !w.updateHeader()) {
        return w.cannotWrite();
    }
    if (frames < offered) {
        return std::unexpected(Error{2, std::format("recording: {} is full: a WAV file ends below 4 GiB", w.name)});
    }
    return {};
}

bool WavWriter::full() const {
    return impl_->frames == impl_->maxFrames;
}

Result<RecordInfo> WavWriter::close() {
    Impl& w = *impl_;
    if (w.file) {
        std::FILE* file = w.file.get();
        const bool odd = w.frames * w.frameBytes % 2 != 0; // a chunk has an even size
        bool ok = !odd || std::fputc(0, file) != EOF;
        ok = ok && std::fflush(file) == 0 && std::fseek(file, 0, SEEK_SET) == 0 && w.put(w.header(true));
        ok = std::fclose(w.file.release()) == 0 && ok;
        if (!ok) {
            w.failed = true;
        }
    }
    if (w.failed) {
        return w.cannotWrite();
    }
    return RecordInfo{.frames = w.frames, .seconds = static_cast<double>(w.frames) / w.sampleRate};
}

} // namespace eng::audio
