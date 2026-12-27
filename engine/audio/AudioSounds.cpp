// Sounds, the control side (plan F17 Task 3): loading, PCM streams, and who decodes the playing file streams:
//   device output       a pump thread of its own (a Worker), from the first stream on. It asks nobody: a host that loads a level
//                       for seconds, or a slow device list on the shared worker, does not stop the music.
//   no thread (web)     a job in Audio::update
//   Null and Offline    soundsFill, before each block
#include "audio/Impl.h"
#include "audio/Sound.h"
#include "audio/Stream.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>

namespace eng::audio {
namespace {

constexpr float kMaxPitch = 8;           // PlayDesc
constexpr size_t kFirstFrames = 4096;    // decoded by Audio::play itself: the voice starts at once
constexpr std::chrono::milliseconds kPumpWait{10}; // the smallest au.Stream.BufferMs is 50

uint64_t maxDecodedBytes() { // the cvar as it is now, not as of the last update
    return static_cast<uint64_t>(readCVars().maxDecodedMB) << 20;
}

// What one block can take from a stream, and a few frames for the filter of the resampler.
size_t blockNeed(const Audio::Impl& impl, uint32_t sampleRate) {
    return static_cast<size_t>(std::ceil(static_cast<double>(rt::kBlockFrames) * kMaxPitch * sampleRate / impl.desc.sampleRate)) + 64;
}

using OpenDecoder = std::function<Result<std::unique_ptr<IDecoder>>()>;

OpenDecoder decoderOfFile(std::filesystem::path path) {
    return [path = std::move(path)]() -> Result<std::unique_ptr<IDecoder>> {
        auto file = openFile(path);
        if (!file) {
            return std::unexpected(std::move(file.error()));
        }
        return openDecoder(std::move(*file));
    };
}
OpenDecoder decoderOfBytes(Bytes bytes) {
    return [bytes = std::move(bytes)] { return openDecoder(openMemory(bytes)); };
}

} // namespace

struct SoundsState {
    ~SoundsState() {
        {
            const std::lock_guard lock(mutex);
            stopping = true;
        }
        wake.notify_all();
    }

    void add(const std::shared_ptr<StreamVoice>& voice) {
        const std::lock_guard lock(mutex);
        std::erase_if(streams, [](const auto& s) { return s.expired(); });
        streams.push_back(voice);
    }

    // Calls f for each playing stream, outside the lock. One thread at a time per f that fills.
    template <class F>
    void forEach(F&& f) {
        for (size_t i = 0;; ++i) {
            std::shared_ptr<StreamVoice> voice;
            {
                const std::lock_guard lock(mutex);
                if (stopping || i >= streams.size()) {
                    return;
                }
                voice = streams[i].lock();
            }
            if (voice) {
                f(*voice);
            }
        }
    }

    void startPump() { // control side
        if (!pump.threaded()) {
            return;
        }
        {
            const std::lock_guard lock(mutex);
            hurry = true;
            if (pumping) {
                wake.notify_all();
                return;
            }
            pumping = true;
        }
        pump.post([this] {
            for (;;) {
                forEach([](StreamVoice& voice) { voice.fill(); });
                std::unique_lock lock(mutex);
                std::erase_if(streams, [](const auto& s) { return s.expired(); });
                if (stopping || streams.empty()) {
                    pumping = false;
                    return;
                }
                wake.wait_for(lock, kPumpWait, [this] { return stopping || hurry; });
                hurry = false;
            }
        });
    }

    explicit SoundsState(bool threaded) : pump(threaded) {}

    std::mutex mutex; // the rest up to `pump`; control side and pump thread
    std::condition_variable wake;
    std::vector<std::weak_ptr<StreamVoice>> streams;
    bool pumping = false, hurry = false, stopping = false;
    bool jobPosted = false; // control side: the job in Audio::update

    Worker pump; // the last member: its thread ends before the others go
};

namespace {

Result<VoiceSource> openFileStream(Audio::Impl& impl, const OpenDecoder& open, const PlayDesc& desc) {
    if (desc.loop && desc.loopEnd != 0 && desc.loopStart >= desc.loopEnd) {
        return std::unexpected(Error{2, "audio: loopStart must be before loopEnd"});
    }
    auto decoder = open();
    if (!decoder) {
        return std::unexpected(std::move(decoder.error()));
    }
    const SoundInfo info = (*decoder)->info();
    const auto wanted = static_cast<size_t>(static_cast<double>(readCVars().streamBufferMs) * info.sampleRate / 1000);
    auto voice = std::make_shared<StreamVoice>(std::move(*decoder), StreamVoice::Desc{
                                                                        .channels = info.channels,
                                                                        .ringFrames = std::max(wanted, 2 * blockNeed(impl, info.sampleRate)),
                                                                        .startFrame = desc.startFrame,
                                                                        .loop = desc.loop,
                                                                        .loopStart = desc.loopStart,
                                                                        .loopEnd = desc.loopEnd,
                                                                        .counters = &impl.counters,
                                                                    });
    voice->fill(kFirstFrames);
    impl.soundsState->add(voice);
    impl.soundsState->startPump();

    VoiceSource source;
    source.stream = voice.get();
    source.channels = info.channels;
    source.sampleRate = info.sampleRate;
    source.frames = info.frames;
    source.seek = [&impl, weak = std::weak_ptr(voice)](uint64_t frame) {
        if (const auto stream = weak.lock()) {
            stream->seek(frame);
            impl.soundsState->startPump();
        }
    };
    source.owner = std::move(voice);
    return source;
}

Result<SoundHandle> addDecoded(Audio::Impl& impl, OpenDecoder open, bool stream) {
    auto decoder = open();
    if (!decoder) {
        return std::unexpected(std::move(decoder.error()));
    }
    SoundEntry entry;
    if (stream) {
        entry.info = (*decoder)->info();
        entry.info.streamed = true;
        entry.open = [&impl, open = std::move(open)](const PlayDesc& desc) { return openFileStream(impl, open, desc); };
    } else {
        auto sound = decodeAll(**decoder, maxDecodedBytes());
        if (!sound) {
            return std::unexpected(std::move(sound.error()));
        }
        entry.info = std::move(sound->info);
        entry.samples = std::make_shared<const std::vector<float>>(std::move(sound->samples));
    }
    return impl.addSound(std::move(entry));
}

} // namespace

Result<void> soundsCreate(Audio::Impl& impl) {
    impl.soundsState = makeOpaque<SoundsState>(!impl.synchronous && impl.worker->threaded());
    return {};
}

void soundsUpdate(Audio::Impl& impl, double) {
    SoundsState& state = *impl.soundsState;
    state.forEach([](StreamVoice& voice) { voice.collect(); });
    if (impl.synchronous || state.pump.threaded() || state.jobPosted) {
        return;
    }
    state.jobPosted = true;
    impl.worker->post([&state] {
        state.jobPosted = false;
        state.forEach([](StreamVoice& voice) { voice.fill(); });
    });
}

void soundsFill(Audio::Impl& impl) noexcept {
    impl.soundsState->forEach([](StreamVoice& voice) { // the ring holds two blocks at least
        voice.collect();
        voice.fill();
    });
}

Result<VoiceSource> openVoiceSource(Audio::Impl& impl, SoundHandle sound, const PlayDesc& desc) {
    const auto it = impl.sounds.find(sound.id);
    if (it == impl.sounds.end()) {
        return std::unexpected(Error{2, "audio: unknown sound"});
    }
    const SoundEntry& entry = it->second;
    if (entry.open) {
        return entry.open(desc);
    }
    VoiceSource source;
    source.memory = {entry.samples->data(), entry.info.frames, entry.info.channels, entry.info.sampleRate};
    source.channels = entry.info.channels;
    source.sampleRate = entry.info.sampleRate;
    source.frames = entry.info.frames;
    source.owner = entry.samples;
    return source;
}

Result<SoundHandle> Audio::loadSound(const std::filesystem::path& path, bool stream) {
    auto open = decoderOfFile(path);
    if (stream) {
        // stb_vorbis needs the whole file in memory: read it once, not for every voice.
        auto decoder = open();
        if (decoder && (*decoder)->info().format == "vorbis") {
            decoder->reset();
            auto file = openFile(path);
            if (Bytes bytes = file ? readWhole(**file) : nullptr) {
                open = decoderOfBytes(std::move(bytes));
            }
        }
    }
    return addDecoded(*impl_, std::move(open), stream);
}

Result<SoundHandle> Audio::loadSound(std::span<const std::byte> file, bool stream) {
    return addDecoded(*impl_, decoderOfBytes(std::make_shared<const std::vector<std::byte>>(file.begin(), file.end())), stream);
}

Result<SoundHandle> Audio::createSound(const PcmView& pcm) {
    if (auto format = checkSoundFormat(pcm.channels, pcm.sampleRate); !format) {
        return std::unexpected(std::move(format.error()));
    }
    if (pcm.samples.size() % pcm.channels != 0) {
        return std::unexpected(Error{2, "audio: createSound() needs whole frames"});
    }
    if (const uint64_t limit = maxDecodedBytes(); pcm.samples.size_bytes() > limit) {
        return std::unexpected(tooLarge(pcm.samples.size_bytes(), limit));
    }
    SoundEntry entry;
    entry.info = {.frames = pcm.samples.size() / pcm.channels,
                  .channels = pcm.channels,
                  .sampleRate = pcm.sampleRate,
                  .format = "pcm"};
    entry.samples = std::make_shared<const std::vector<float>>(pcm.samples.begin(), pcm.samples.end());
    return impl_->addSound(std::move(entry));
}

Result<SoundHandle> Audio::createPcmStream(uint32_t channels, uint32_t sampleRate, float bufferSeconds) {
    if (auto format = checkSoundFormat(channels, sampleRate); !format) {
        return std::unexpected(std::move(format.error()));
    }
    if (!(bufferSeconds > 0 && bufferSeconds <= 60)) {
        return std::unexpected(Error{2, "audio: the buffer of a PCM stream is above 0 and at most 60 seconds"});
    }
    const auto frames = static_cast<size_t>(std::max(1.0, std::round(double{bufferSeconds} * sampleRate)));
    const auto ring = std::make_shared<PcmRing>(frames, channels);
    SoundEntry entry;
    entry.info = {.channels = channels, .sampleRate = sampleRate, .streamed = true, .format = "pcm"};
    entry.write = [ring](std::span<const float> samples) {
        return ring->ring.write(samples.data(), samples.size() / ring->ring.channels());
    };
    entry.released = [ring] { ring->released.store(true, std::memory_order_release); };
    entry.open = [ring, playing = std::weak_ptr<PcmVoice>(), sampleRate, &impl = *impl_](const PlayDesc&) mutable -> Result<VoiceSource> {
        if (!playing.expired()) { // the ring has one reader
            return std::unexpected(Error{2, "audio: a PCM stream plays in one voice at a time"});
        }
        auto voice = std::make_shared<PcmVoice>(ring, &impl.counters);
        playing = voice;
        VoiceSource source;
        source.stream = voice.get();
        source.channels = ring->ring.channels();
        source.sampleRate = sampleRate;
        source.owner = std::move(voice);
        return source;
    };
    return impl_->addSound(std::move(entry));
}

size_t Audio::writePcm(SoundHandle sound, std::span<const float> interleaved) {
    const auto it = impl_->sounds.find(sound.id);
    return it != impl_->sounds.end() && it->second.write ? it->second.write(interleaved) : 0;
}

std::optional<SoundInfo> Audio::soundInfo(SoundHandle sound) const {
    const auto it = impl_->sounds.find(sound.id);
    return it == impl_->sounds.end() ? std::nullopt : std::optional(it->second.info);
}

void Audio::releaseSound(SoundHandle sound) {
    const auto it = impl_->sounds.find(sound.id);
    if (it == impl_->sounds.end()) {
        return;
    }
    if (it->second.released) {
        it->second.released();
    }
    impl_->sounds.erase(it); // a voice keeps its samples through VoiceSource::owner
}

} // namespace eng::audio
