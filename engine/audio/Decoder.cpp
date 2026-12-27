#include "audio/Decoder.h"

#include "audio/rt/Block.h"
#include "audio/third_party/MiniaudioDecoders.h"

#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>
#if ENG_AUDIO_OPUS
#include <opusfile.h>
#endif

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <limits>
#include <string>
#include <utility>

namespace eng::audio {
namespace {

std::unexpected<Error> failure(std::string text) {
    return std::unexpected(Error{2, std::move(text)});
}

// ----------------------------------------------------------------------------------------------- sources

class FileSource final : public IByteSource {
public:
    FileSource(std::ifstream file, uint64_t size) : file_(std::move(file)), size_(size) {}

    size_t read(void* out, size_t bytes) override {
        bytes = static_cast<size_t>(std::min<uint64_t>(bytes, size_ - position_));
        file_.read(static_cast<char*>(out), static_cast<std::streamsize>(bytes));
        const auto got = static_cast<size_t>(file_.gcount());
        position_ += got;
        return got;
    }
    bool seek(uint64_t position) override {
        if (position > size_) {
            return false;
        }
        file_.clear();
        if (!file_.seekg(static_cast<std::streamoff>(position))) {
            return false;
        }
        position_ = position;
        return true;
    }
    uint64_t position() const override { return position_; }
    uint64_t size() const override { return size_; }

private:
    std::ifstream file_;
    uint64_t size_;
    uint64_t position_ = 0;
};

class MemorySource final : public IByteSource {
public:
    explicit MemorySource(Bytes bytes) : bytes_(std::move(bytes)) {}

    size_t read(void* out, size_t bytes) override {
        bytes = std::min(bytes, bytes_->size() - position_);
        if (bytes > 0) {
            std::memcpy(out, bytes_->data() + position_, bytes);
        }
        position_ += bytes;
        return bytes;
    }
    bool seek(uint64_t position) override {
        if (position > bytes_->size()) {
            return false;
        }
        position_ = static_cast<size_t>(position);
        return true;
    }
    uint64_t position() const override { return position_; }
    uint64_t size() const override { return bytes_->size(); }
    Bytes memory() const override { return bytes_; }

private:
    Bytes bytes_;
    size_t position_ = 0;
};

// fseek for the libraries: whence 0 = start, 1 = here, 2 = end. False outside the file.
bool seekFrom(IByteSource& source, int64_t offset, int whence) {
    const uint64_t base = whence == 0 ? 0 : whence == 1 ? source.position() : source.size();
    if (offset < 0 && uint64_t{0} - static_cast<uint64_t>(offset) > base) {
        return false;
    }
    return source.seek(base + static_cast<uint64_t>(offset));
}

// ---------------------------------------------------------------------------------------------- decoders

// What all formats share: the order of the channels, and no sample that is not a number.
class Decoder : public IDecoder {
public:
    SoundInfo info() const final { return info_; }

    uint64_t read(float* out, uint64_t frames) final {
        const uint32_t channels = info_.channels;
        frames = usable_ ? decode(out, frames) : 0;
        for (uint64_t i = 0; i < frames * channels; ++i) {
            out[i] = std::isfinite(out[i]) ? out[i] : 0.0f;
        }
        if (order_) {
            std::array<float, rt::kMaxChannels> frame;
            for (uint64_t i = 0; i < frames; ++i, out += channels) {
                std::copy_n(out, channels, frame.begin());
                for (uint32_t c = 0; c < channels; ++c) {
                    out[c] = frame[order_[c]];
                }
            }
        }
        return frames;
    }
    bool seek(uint64_t frame) final { return usable_ = seekTo(frame); }

protected:
    virtual uint64_t decode(float* out, uint64_t frames) = 0;
    virtual bool seekTo(uint64_t frame) = 0;

    SoundInfo info_;
    const uint8_t* order_ = nullptr;

private:
    bool usable_ = true;
};

class MiniaudioDecoder final : public Decoder { // WAV, FLAC, MP3
public:
    explicit MiniaudioDecoder(eng_ma_kind kind) : kind_(kind) {}
    ~MiniaudioDecoder() override { eng_ma_close(decoder_); }
    Result<void> open(std::unique_ptr<IByteSource> source) {
        source_ = std::move(source);
        const eng_ma_file file = {
            .user = source_.get(),
            .size = source_->size(),
            .read = [](void* user, void* out, size_t bytes) { return static_cast<IByteSource*>(user)->read(out, bytes); },
            .seek = [](void* user, ma_int64 offset, int whence) -> ma_bool32 {
                return seekFrom(*static_cast<IByteSource*>(user), offset, whence) ? MA_TRUE : MA_FALSE;
            },
            .tell = [](void* user) { return static_cast<ma_int64>(static_cast<IByteSource*>(user)->position()); },
        };
        eng_ma_info info{};
        const ma_result result = eng_ma_open(kind_, &file, &miniaudioAllocations(), &info, &decoder_);
        if (result == MA_FORMAT_NOT_SUPPORTED) {
            return failure("audio: this kind of WAV file is not supported");
        }
        if (result != MA_SUCCESS) { // MP3 is the last format that is tried
            return failure(kind_ == ENG_MA_WAV ? "audio: damaged WAV file" : kind_ == ENG_MA_FLAC ? "audio: damaged FLAC file"
                                                                                                  : "audio: unknown sound format");
        }
        info_ = {.frames = info.frames, .channels = info.channels, .sampleRate = info.sampleRate,
                 .format = kind_ == ENG_MA_WAV ? "wav" : kind_ == ENG_MA_FLAC ? "flac" : "mp3"};
        return {};
    }

private:
    uint64_t decode(float* out, uint64_t frames) override { return eng_ma_read(decoder_, out, frames); }
    // An MP3 file has no table of places: a seek decodes from the start of the file, or from here when it goes forward.
    bool seekTo(uint64_t frame) override { return eng_ma_seek(decoder_, frame) == MA_TRUE; }

    const eng_ma_kind kind_;
    std::unique_ptr<IByteSource> source_;
    eng_ma_decoder* decoder_ = nullptr;
};

class VorbisDecoder final : public Decoder {
public:
    ~VorbisDecoder() override { stb_vorbis_close(vorbis_); }
    Result<void> open(std::unique_ptr<IByteSource> source) {
        if (source->size() > INT_MAX) {
            return failure("audio: a Vorbis file over 2 GB is not supported");
        }
        bytes_ = readWhole(*source); // stb_vorbis decodes from memory
        if (!bytes_) {
            return failure("audio: cannot read the file");
        }
        int error = 0;
        vorbis_ = stb_vorbis_open_memory(reinterpret_cast<const unsigned char*>(bytes_->data()), static_cast<int>(bytes_->size()),
                                         &error, nullptr);
        if (!vorbis_) {
            return failure(std::format("audio: damaged or unsupported Vorbis file (stb_vorbis error {})", error));
        }
        const stb_vorbis_info info = stb_vorbis_get_info(vorbis_);
        info_ = {.frames = stb_vorbis_stream_length_in_samples(vorbis_),
                 .channels = static_cast<uint32_t>(info.channels),
                 .sampleRate = info.sample_rate,
                 .format = "vorbis"};
        order_ = vorbisChannelOrder(info_.channels);
        return {};
    }

private:
    uint64_t decode(float* out, uint64_t frames) override {
        const auto channels = static_cast<int>(info_.channels);
        const auto part = static_cast<int>(std::min<uint64_t>(frames, 1 << 16)); // the length is an int, in samples
        return static_cast<uint64_t>(stb_vorbis_get_samples_float_interleaved(vorbis_, channels, out, part * channels));
    }
    bool seekTo(uint64_t frame) override {
        if (frame == 0) {
            return stb_vorbis_seek_start(vorbis_) != 0;
        }
        return frame < info_.frames && stb_vorbis_seek(vorbis_, static_cast<unsigned>(frame)) != 0;
    }

    Bytes bytes_;
    stb_vorbis* vorbis_ = nullptr;
};

#if ENG_AUDIO_OPUS
class OpusDecoder final : public Decoder {
public:
    ~OpusDecoder() override { op_free(opus_); }
    Result<void> open(std::unique_ptr<IByteSource> source) {
        source_ = std::move(source);
        const OpusFileCallbacks callbacks = {
            .read = [](void* user, unsigned char* out, int bytes) {
                return static_cast<int>(static_cast<IByteSource*>(user)->read(out, static_cast<size_t>(std::max(bytes, 0))));
            },
            .seek = [](void* user, opus_int64 offset, int whence) {
                return seekFrom(*static_cast<IByteSource*>(user), offset, whence == SEEK_SET ? 0 : whence == SEEK_CUR ? 1 : 2) ? 0 : -1;
            },
            .tell = [](void* user) { return static_cast<opus_int64>(static_cast<IByteSource*>(user)->position()); },
            .close = nullptr,
        };
        int error = 0;
        opus_ = op_open_callbacks(source_.get(), &callbacks, nullptr, 0, &error);
        if (!opus_) {
            return failure(std::format("audio: damaged or unsupported Opus file (opusfile error {})", error));
        }
        info_ = {.frames = static_cast<uint64_t>(std::max<ogg_int64_t>(op_pcm_total(opus_, -1), 0)),
                 .channels = static_cast<uint32_t>(op_channel_count(opus_, 0)),
                 .sampleRate = 48000, // always
                 .format = "opus"};
        order_ = vorbisChannelOrder(info_.channels); // RFC 7845 takes over the order of Vorbis
        return {};
    }

private:
    uint64_t decode(float* out, uint64_t frames) override {
        const auto samples = static_cast<int>(std::min<uint64_t>(frames, 1 << 16) * info_.channels);
        int link = 0;
        int got = 0;
        do {
            got = op_read_float(opus_, out, samples, &link);
        } while (got == OP_HOLE); // each hole is a lost page: the file ends sooner or later
        // Several streams in one file may have different channels; the sound has those of the first.
        return got > 0 && static_cast<uint32_t>(op_channel_count(opus_, link)) == info_.channels ? static_cast<uint64_t>(got) : 0;
    }
    bool seekTo(uint64_t frame) override {
        return frame <= static_cast<uint64_t>(std::numeric_limits<ogg_int64_t>::max()) &&
               op_pcm_seek(opus_, static_cast<ogg_int64_t>(frame)) == 0;
    }

    std::unique_ptr<IByteSource> source_;
    OggOpusFile* opus_ = nullptr;
};
#endif

template <class T, class... Args>
Result<std::unique_ptr<IDecoder>> open(std::unique_ptr<IByteSource> source, Args... args) {
    auto decoder = std::make_unique<T>(args...);
    if (auto result = decoder->open(std::move(source)); !result) {
        return std::unexpected(std::move(result.error()));
    }
    const SoundInfo info = decoder->info();
    if (auto result = checkSoundFormat(info.channels, info.sampleRate); !result) {
        return std::unexpected(std::move(result.error()));
    }
    return decoder;
}

} // namespace

Result<std::unique_ptr<IByteSource>> openFile(const std::filesystem::path& path) {
    std::error_code error;
    const uint64_t size = std::filesystem::file_size(path, error); // an error for a directory too
    std::ifstream file;
    if (!error) {
        file.open(path, std::ios::binary); // the path keeps its native letters
    }
    if (!file.is_open()) {
        const std::u8string name = path.u8string();
        return failure(std::format("audio: cannot open {}", std::string(name.begin(), name.end())));
    }
    return std::make_unique<FileSource>(std::move(file), size);
}
std::unique_ptr<IByteSource> openMemory(std::span<const std::byte> bytes) {
    return openMemory(std::make_shared<const std::vector<std::byte>>(bytes.begin(), bytes.end()));
}
std::unique_ptr<IByteSource> openMemory(Bytes bytes) {
    return std::make_unique<MemorySource>(std::move(bytes));
}

Bytes readWhole(IByteSource& source) {
    if (Bytes bytes = source.memory()) {
        return bytes;
    }
    std::vector<std::byte> bytes(static_cast<size_t>(source.size()));
    if (!source.seek(0) || source.read(bytes.data(), bytes.size()) != bytes.size()) {
        return nullptr;
    }
    return std::make_shared<const std::vector<std::byte>>(std::move(bytes));
}

Result<std::unique_ptr<IDecoder>> openDecoder(std::unique_ptr<IByteSource> source) {
    // An Ogg page: 27 bytes, up to 255 lengths, then the first packet.
    std::array<char, 27 + 255 + 8> head{};
    source->read(head.data(), head.size());
    source->seek(0);
    const auto has = [&](size_t at, std::string_view text) { return std::memcmp(head.data() + at, text.data(), text.size()) == 0; };

    if ((has(0, "RIFF") || has(0, "RF64")) && has(8, "WAVE")) {
        return open<MiniaudioDecoder>(std::move(source), ENG_MA_WAV);
    }
    if (has(0, "fLaC")) {
        return open<MiniaudioDecoder>(std::move(source), ENG_MA_FLAC);
    }
    if (has(0, "OggS")) {
        if (has(27 + static_cast<size_t>(static_cast<uint8_t>(head[26])), "OpusHead")) {
#if ENG_AUDIO_OPUS
            return open<OpusDecoder>(std::move(source));
#else
            return failure("audio: this build has no Opus decoder (ENG_AUDIO_OPUS)");
#endif
        }
        return open<VorbisDecoder>(std::move(source));
    }
    return open<MiniaudioDecoder>(std::move(source), ENG_MA_MP3);
}

Result<void> checkSoundFormat(uint32_t channels, uint32_t sampleRate) {
    if (channels < 1 || channels > rt::kMaxChannels) {
        return failure(std::format("audio: a sound has 1 to 8 channels, not {}", channels));
    }
    if (sampleRate < 1000 || sampleRate > 384000) {
        return failure(std::format("audio: the sample rate of a sound is 1000 to 384000 Hz, not {}", sampleRate));
    }
    return {};
}

const uint8_t* vorbisChannelOrder(uint32_t channels) noexcept {
    static constexpr uint8_t k3[] = {0, 2, 1};                // FL FC FR
    static constexpr uint8_t k5[] = {0, 2, 1, 3, 4};          // FL FC FR BL BR
    static constexpr uint8_t k6[] = {0, 2, 1, 5, 3, 4};       // FL FC FR BL BR LFE
    static constexpr uint8_t k7[] = {0, 2, 1, 6, 5, 3, 4};    // FL FC FR SL SR BC LFE
    static constexpr uint8_t k8[] = {0, 2, 1, 7, 5, 6, 3, 4}; // FL FC FR SL SR BL BR LFE
    switch (channels) {
    case 3: return k3;
    case 5: return k5;
    case 6: return k6;
    case 7: return k7;
    case 8: return k8;
    default: return nullptr;
    }
}

} // namespace eng::audio
