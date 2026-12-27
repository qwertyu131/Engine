// Decoding and streaming (plan F17 Task 3). The files in tests/assets/f17 come from scripts/make_f17_assets.py, which says what
// they hold. The tests read a voice's source directly, as the mixer does; the suite audio.e2e.decode plays through the mixer.
#include <doctest/doctest.h>

#include "AudioTestUtil.h"
#include "FakeBackend.h"

#include "audio/Decoder.h"
#include "audio/Sound.h"
#include "audio/Stream.h"
#include "audio/rt/Guard.h"
#include "core/CVar.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <set>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// after windows.h
#include <psapi.h>
#endif

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

namespace {

namespace fs = std::filesystem;
const fs::path kAssets = ENG_TEST_F17_ASSETS;
const std::vector<std::string> kTones = {"tone.wav", "tone.flac", "tone.mp3", "tone.ogg", "tone.opus"};

std::vector<std::byte> readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    REQUIRE_MESSAGE(!text.empty(), path.string());
    const auto bytes = std::as_bytes(std::span(text));
    return {bytes.begin(), bytes.end()};
}

DecodedSound decodeFile(const std::string& name) {
    auto source = openFile(kAssets / name);
    REQUIRE(source);
    auto decoder = openDecoder(std::move(*source));
    REQUIRE_MESSAGE(decoder, name);
    auto sound = decodeAll(**decoder, uint64_t{512} << 20);
    REQUIRE_MESSAGE(sound, name);
    return std::move(*sound);
}

std::unique_ptr<Audio> offline(uint32_t sampleRate = 48000, float streamMs = 50) { // a short ring: more refills
    registerCVars();
    CVarRegistry::get().set("au.Stream.BufferMs", std::to_string(streamMs), CVarSource::Code);
    auto a = Audio::create({.output = Output::Offline, .sampleRate = sampleRate});
    REQUIRE(a);
    return std::move(*a);
}

VoiceSource openVoice(Audio& audio, SoundHandle sound, const PlayDesc& desc = {}) {
    auto source = openVoiceSource(implOf(audio), sound, desc);
    REQUIRE(source);
    return std::move(*source);
}

SoundHandle load(Audio& audio, const std::string& name, bool stream) {
    auto sound = audio.loadSound(kAssets / name, stream);
    REQUIRE_MESSAGE(sound, name);
    return *sound;
}

// Plays a stream as Output::Offline does: soundsFill, then one block in the callback. Stops at the end of the sound.
std::vector<float> pull(Audio& audio, VoiceSource& voice, size_t frames, uint32_t block = rt::kBlockFrames) {
    std::vector<float> out(frames * voice.channels, 7.0f);
    size_t done = 0;
    while (done < frames && !voice.stream->finished()) {
        soundsFill(implOf(audio));
        const rt::CallbackScope callback;
        const auto want = static_cast<uint32_t>(std::min<size_t>(block, frames - done));
        const uint32_t got = voice.stream->read(out.data() + done * voice.channels, want);
        done += got;
        if (got < want) {
            break;
        }
    }
    out.resize(done * voice.channels);
    return out;
}

std::vector<float> slice(const std::vector<float>& samples, uint32_t channels, size_t first, size_t frames) {
    const auto begin = samples.begin() + static_cast<ptrdiff_t>(first * channels);
    return {begin, begin + static_cast<ptrdiff_t>(frames * channels)};
}

const std::vector<float>& samplesOf(Audio& audio, SoundHandle sound) {
    return *implOf(audio).sounds.at(sound.id).samples;
}

double frequency(const std::vector<float>& mono, uint32_t sampleRate) { // from the first to the last rising zero crossing
    double first = -1, last = -1;
    int periods = -1;
    for (size_t i = 1; i < mono.size(); ++i) {
        if (mono[i - 1] < 0 && mono[i] >= 0) {
            last = static_cast<double>(i - 1) + mono[i - 1] / static_cast<double>(mono[i - 1] - mono[i]);
            first = periods < 0 ? last : first;
            ++periods;
        }
    }
    return periods > 0 ? periods * static_cast<double>(sampleRate) / (last - first) : 0;
}

size_t committedPeak() { // bytes of this process, the highest so far; 0 where it is not known or not meaningful
#if defined(_WIN32) && !defined(__SANITIZE_ADDRESS__)
    PROCESS_MEMORY_COUNTERS counters{};
    return K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)) ? counters.PeakPagefileUsage : 0;
#else
    return 0;
#endif
}

Result<std::unique_ptr<IDecoder>> openBytes(std::span<const std::byte> bytes) {
    return openDecoder(openMemory(bytes));
}

} // namespace

TEST_SUITE_BEGIN("audio.decode");

TEST_CASE("WAV: every format gives the exact values") {
    for (const char* name : {"values_u8.wav", "values_s16.wav", "values_s24.wav", "values_s32.wav", "values_f32.wav"}) {
        CAPTURE(name);
        const DecodedSound sound = decodeFile(name);
        CHECK(sound.samples == std::vector<float>{-1.0f, -0.5f, 0.0f, 0.5f});
        CHECK(sound.info.frames == 4);
        CHECK(sound.info.channels == 1);
        CHECK(sound.info.sampleRate == 48000);
        CHECK(sound.info.format == "wav");
    }
}

TEST_CASE("FLAC equals its WAV twin") {
    const DecodedSound wav = decodeFile("tone.wav");
    const DecodedSound flac = decodeFile("tone.flac");
    CHECK(wav.info.frames == 24000);
    CHECK(flac.info.frames == 24000);
    CHECK(flac.info.channels == 2);
    CHECK(flac.info.format == "flac");
    CHECK(flac.samples == wav.samples);
    CHECK(wav.samples[2 * 30] == doctest::Approx(0.5 * std::sin(6.283185307 * 440 * 30 / 48000)).epsilon(1e-4)); // left
    CHECK(wav.samples[2 * 30 + 1] == doctest::Approx(0.25 * std::sin(6.283185307 * 660 * 30 / 48000)).epsilon(1e-3));
}

TEST_CASE("MP3, Vorbis, Opus: the right tone") {
    struct Row {
        const char *name, *format;
        uint32_t sampleRate;
        int64_t frames, codecFrame;
    };
    for (const Row& row : {Row{"tone.mp3", "mp3", 44100, 22050, 1152}, Row{"tone.ogg", "vorbis", 44100, 22050, 1024},
                           Row{"tone.opus", "opus", 48000, 24000, 960}}) {
        CAPTURE(row.name);
        const DecodedSound sound = decodeFile(row.name);
        CHECK(sound.info.format == row.format);
        CHECK(sound.info.channels == 1);
        REQUIRE(sound.info.sampleRate == row.sampleRate);
        CHECK(std::abs(static_cast<int64_t>(sound.info.frames) - row.frames) <= row.codecFrame);
        // The tone starts and stops at once; the ringing of a codec there is no error of ours.
        const size_t edge = row.sampleRate / 20;
        const auto middle = slice(sound.samples, 1, edge, sound.samples.size() - 2 * edge);
        CHECK(frequency(middle, row.sampleRate) == doctest::Approx(440).epsilon(1.0 / 440));
        CHECK(std::ranges::max(middle) == doctest::Approx(0.5).epsilon(0.03));
        CHECK(-std::ranges::min(middle) == doctest::Approx(0.5).epsilon(0.03));
    }
}

TEST_CASE("the format comes from the content; anything else is an error") {
    const std::string unknown = "audio: unknown sound format";
    const std::string text = "This is no sound file. It has no header that a decoder knows, only words.";
    CHECK(openBytes({}).error().message == unknown);
    CHECK(openBytes(std::as_bytes(std::span(text))).error().message == unknown);
    CHECK(openBytes(std::as_bytes(std::span(text))).error().exitCode == 2);

    auto a = offline();
    const auto dir = fs::temp_directory_path() / ("eng_f17_names_" + std::to_string(std::random_device{}()));
    fs::create_directories(dir);
    fs::copy_file(kAssets / "tone.opus", dir / "wrong.wav");
    const auto sound = a->loadSound(dir / "wrong.wav");
    REQUIRE(sound);
    CHECK(a->soundInfo(*sound)->format == "opus");
    CHECK_FALSE(a->soundInfo(*sound)->streamed);

    const auto missing = a->loadSound(dir / "missing.wav");
    REQUIRE_FALSE(missing);
    CHECK(missing.error().exitCode == 2);
    CHECK(missing.error().message.contains("missing.wav"));
    CHECK_FALSE(a->loadSound(dir)); // a directory
    fs::remove_all(dir);
}

TEST_CASE("a path with letters outside ASCII") {
    const auto dir = fs::temp_directory_path() / ("eng_f17_path_" + std::to_string(std::random_device{}())) / u8"ç ses ü";
    fs::create_directories(dir);
    fs::copy_file(kAssets / "values_s16.wav", dir / u8"ton.wav");
    auto a = offline();
    for (bool stream : {false, true}) {
        CAPTURE(stream);
        const auto sound = a->loadSound(dir / u8"ton.wav", stream);
        REQUIRE(sound);
        CHECK(a->soundInfo(*sound)->frames == 4);
        CHECK(a->soundInfo(*sound)->streamed == stream);
        a->releaseSound(*sound); // closes the file, else remove_all fails
    }
    const auto missing = a->loadSound(dir / u8"yok ş 音.wav"); // no code page has all of these
    REQUIRE_FALSE(missing);
    CHECK(missing.error().message.contains(reinterpret_cast<const char*>(u8"yok ş 音.wav")));
    fs::remove_all(dir.parent_path());
}

TEST_CASE("a memory sound has a size limit, a stream has none") {
    auto a = offline();
    CVarRegistry::get().set("au.Asset.MaxDecodedMB", "1", CVarSource::Code);
    std::vector<std::byte> wav = readFile(kAssets / "values_s16.wav");
    const uint32_t data = 2 * 300'000; // 1.14 MB as float
    wav.resize(44 + data);
    std::memcpy(wav.data() + 40, &data, 4);
    const auto sound = a->loadSound(wav);
    REQUIRE_FALSE(sound);
    CHECK(sound.error().exitCode == 2);
    CHECK(sound.error().message ==
          "audio: the decoded sound has 1.1 MB, au.Asset.MaxDecodedMB allows 1 MB; load it with stream = true");
    CHECK(a->loadSound(wav, true));

    const std::vector<float> pcm(300'000);
    CHECK_FALSE(a->createSound({.samples = pcm}));

    CVarRegistry::get().set("au.Asset.MaxDecodedMB", "2", CVarSource::Code); // the next sound, without an update
    CHECK(a->loadSound(wav));
    CHECK(a->createSound({.samples = pcm}));

    // A header that names too few frames, or none, does not get around the limit; one that names too many costs nothing.
    struct Lying final : IDecoder {
        uint64_t claimed = 0, left = 0;
        SoundInfo info() const override { return {.frames = claimed, .channels = 2, .sampleRate = 48000}; }
        uint64_t read(float* out, uint64_t frames) override {
            frames = std::min<uint64_t>({frames, left, 1000});
            std::fill_n(out, frames * 2, 0.5f);
            left -= frames;
            return frames;
        }
        bool seek(uint64_t) override { return false; }
    };
    const uint64_t limit = 100'000 * 2 * sizeof(float);
    for (uint64_t claimed : {uint64_t{0}, uint64_t{10}, uint64_t{100'000}}) {
        CAPTURE(claimed);
        Lying decoder;
        decoder.claimed = claimed;
        decoder.left = 100'000;
        const auto fits = decodeAll(decoder, limit);
        REQUIRE(fits);
        CHECK(fits->info.frames == 100'000);
        CHECK(fits->samples == std::vector<float>(200'000, 0.5f));
        decoder.left = 100'001;
        CHECK(decodeAll(decoder, limit).error().exitCode == 2);
        decoder.left = 3;
        CHECK(decodeAll(decoder, limit)->samples.capacity() < 100);
    }
}

TEST_CASE("createSound copies, and refuses what is no sound") {
    auto a = offline();
    std::vector<float> pcm = {0.25f, -0.25f, 0.5f, -0.5f};
    const auto sound = a->createSound({.samples = pcm, .channels = 2, .sampleRate = 44100});
    REQUIRE(sound);
    pcm.assign(4, 9.0f);
    CHECK(samplesOf(*a, *sound) == std::vector<float>{0.25f, -0.25f, 0.5f, -0.5f});
    const auto info = a->soundInfo(*sound);
    CHECK(info->frames == 2);
    CHECK(info->sampleRate == 44100);
    CHECK(info->format == "pcm");
    a->releaseSound(*sound);
    CHECK_FALSE(a->soundInfo(*sound));

    CHECK(a->createSound({})); // no frames: a sound that ends at once
    CHECK(a->createSound({.samples = pcm, .channels = 3}).error().message == "audio: createSound() needs whole frames");
    CHECK(a->createSound({.samples = pcm, .channels = 0}).error().exitCode == 2);
    CHECK(a->createSound({.samples = std::vector<float>(9), .channels = 9}).error().message == "audio: a sound has 1 to 8 channels, not 9");
    CHECK(a->createSound({.samples = pcm, .sampleRate = 999}).error().message ==
          "audio: the sample rate of a sound is 1000 to 384000 Hz, not 999");
}

TEST_CASE("surround channels of Vorbis and Opus come in the order of WAVE files") {
    for (uint32_t channels : {1u, 2u, 4u}) {
        CHECK(vorbisChannelOrder(channels) == nullptr);
    }
    // From the tables in the two specifications, by speaker name.
    const std::vector<std::pair<std::vector<std::string>, std::vector<std::string>>> layouts = {
        {{"FL", "FC", "FR"}, {"FL", "FR", "FC"}},
        {{"FL", "FC", "FR", "BL", "BR"}, {"FL", "FR", "FC", "BL", "BR"}},
        {{"FL", "FC", "FR", "BL", "BR", "LFE"}, {"FL", "FR", "FC", "LFE", "BL", "BR"}},
        {{"FL", "FC", "FR", "SL", "SR", "BC", "LFE"}, {"FL", "FR", "FC", "LFE", "BC", "SL", "SR"}},
        {{"FL", "FC", "FR", "SL", "SR", "BL", "BR", "LFE"}, {"FL", "FR", "FC", "LFE", "BL", "BR", "SL", "SR"}},
    };
    for (const auto& [vorbis, wave] : layouts) {
        const uint8_t* order = vorbisChannelOrder(static_cast<uint32_t>(vorbis.size()));
        REQUIRE(order);
        for (size_t i = 0; i < wave.size(); ++i) {
            CHECK(vorbis.at(order[i]) == wave[i]);
        }
    }
}

namespace {

// Opens, decodes, seeks and decodes again. What is allowed: an Error 2 with a text, or a sound.
void checkHostile(std::span<const std::byte> bytes) {
    const auto start = std::chrono::steady_clock::now();
    const uint64_t cap = uint64_t{64} << 20;
    if (auto decoder = openBytes(bytes)) {
        const SoundInfo info = (*decoder)->info();
        REQUIRE(info.channels >= 1);
        REQUIRE(info.channels <= rt::kMaxChannels);
        REQUIRE(info.sampleRate >= 1000);
        REQUIRE(info.sampleRate <= 384000);
        if (auto sound = decodeAll(**decoder, cap)) {
            REQUIRE(sound->samples.size() == sound->info.frames * info.channels);
            REQUIRE(sound->samples.capacity() * sizeof(float) <= cap);
            REQUIRE(std::ranges::all_of(sound->samples, [](float v) { return std::isfinite(v); }));
            std::vector<float> out(size_t{512} * info.channels);
            for (uint64_t frame : {sound->info.frames / 2, info.frames, uint64_t{0}, std::numeric_limits<uint64_t>::max()}) {
                if ((*decoder)->seek(frame)) {
                    REQUIRE((*decoder)->read(out.data(), 512) <= 512);
                }
            }
        } else {
            REQUIRE(sound.error().exitCode == 2);
        }
    } else {
        REQUIRE(decoder.error().exitCode == 2);
        REQUIRE(decoder.error().message.starts_with("audio: "));
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    REQUIRE(seconds < 1.0);
}

struct BitWriter { // Vorbis: the lowest bit first
    std::vector<uint8_t> bytes;
    int used = 8;
    void put(uint64_t value, int bits) {
        for (int i = 0; i < bits; ++i, ++used) {
            if (used == 8) {
                bytes.push_back(0);
                used = 0;
            }
            bytes.back() = static_cast<uint8_t>(bytes.back() | (value >> i & 1) << used);
        }
    }
    void text(std::string_view s) {
        for (char c : s) {
            put(static_cast<uint8_t>(c), 8);
        }
    }
};

void addPage(std::vector<uint8_t>& file, const std::vector<uint8_t>& packet, uint8_t flags, uint8_t number) {
    std::vector<uint8_t> page = {'O', 'g', 'g', 'S', 0, flags};
    page.resize(26);
    page[18] = number;
    page.push_back(static_cast<uint8_t>(packet.size() / 255 + 1));
    page.insert(page.end(), packet.size() / 255, 255);
    page.push_back(static_cast<uint8_t>(packet.size() % 255));
    file.insert(file.end(), page.begin(), page.end());
    file.insert(file.end(), packet.begin(), packet.end());
}

} // namespace

TEST_CASE("hostile: every fixture cut and changed") {
    const size_t before = committedPeak();
    std::vector<std::string> names = kTones;
    names.insert(names.end(), {"values_u8.wav", "values_s16.wav", "values_s24.wav", "values_s32.wav", "values_f32.wav"});
    for (const std::string& name : names) {
        const std::vector<std::byte> good = readFile(kAssets / name);
        for (size_t i = 0; i < 64; ++i) {
            const size_t cut = i < 16 ? std::min(i * 7, good.size()) : good.size() * (i - 16) / 48; // headers and all over the file
            CAPTURE(name);
            CAPTURE(cut);
            checkHostile(std::span(good).first(cut));
        }
        std::mt19937 random(17);
        for (int i = 0; i < 256; ++i) {
            std::vector<std::byte> bad = good;
            const size_t range = i % 2 ? good.size() : std::min<size_t>(good.size(), 200); // half of them in the headers
            const size_t at = random() % range;
            bad[at] ^= static_cast<std::byte>(1 + random() % 255);
            CAPTURE(name);
            CAPTURE(at);
            checkHostile(bad);
        }
    }
    CHECK(committedPeak() - before < size_t{128} << 20);
}

TEST_CASE("hostile: headers that lie") {
    const size_t before = committedPeak();
    const std::vector<std::byte> good = readFile(kAssets / "values_s16.wav");
    const auto put = [](std::vector<std::byte>& file, size_t at, auto value) { std::memcpy(file.data() + at, &value, sizeof(value)); };
    const auto decoded = [](std::span<const std::byte> file) -> std::vector<float> {
        checkHostile(file);
        auto decoder = openBytes(file);
        REQUIRE(decoder);
        auto sound = decodeAll(**decoder, uint64_t{1} << 20);
        REQUIRE(sound);
        return sound->samples;
    };
    const std::vector<float> values = {-1.0f, -0.5f, 0.0f, 0.5f};

    SUBCASE("WAV: a data chunk of 4 GB") {
        auto bad = good;
        put(bad, 40, uint32_t{0xFFFFFFF0});
        CHECK(decoded(bad) == values);
    }
    SUBCASE("RF64: 2^63 bytes") {
        std::vector<std::byte> bad(good.size() + 36);
        const auto text = [&](size_t at, const char* s) { std::memcpy(bad.data() + at, s, 4); };
        std::copy(good.begin() + 12, good.end(), bad.begin() + 48); // "fmt " and the rest behind the ds64 chunk
        text(0, "RF64");
        put(bad, 4, uint32_t{0xFFFFFFFF});
        text(8, "WAVE");
        text(12, "ds64");
        put(bad, 16, uint32_t{28});
        put(bad, 20, uint64_t{1} << 63); // riff, data, frames
        put(bad, 28, uint64_t{1} << 63);
        put(bad, 36, uint64_t{1} << 62);
        put(bad, 76, uint32_t{0xFFFFFFFF}); // size of the data chunk: see ds64
        CHECK(decoded(bad) == values);
        put(bad, 28, ~uint64_t{0}); // the end of the data wraps around
        CHECK(decoded(bad) == values);
    }
    SUBCASE("WAV: a chunk of size 0") {
        std::vector<std::byte> bad(good.begin(), good.begin() + 12);
        const char empty[8] = {'L', 'I', 'S', 'T', 0, 0, 0, 0};
        for (int i = 0; i < 1000; ++i) {
            const auto bytes = std::as_bytes(std::span(empty));
            bad.insert(bad.end(), bytes.begin(), bytes.end());
        }
        bad.insert(bad.end(), good.begin() + 12, good.end());
        CHECK(decoded(bad) == values);

        auto none = good;
        put(none, 40, uint32_t{0});
        CHECK(decoded(none).empty());
        auto format = good;
        put(format, 16, uint32_t{0});
        checkHostile(format);
    }
    SUBCASE("WAV: 65535 channels, 0 channels, an unknown encoding, no numbers") {
        auto bad = good;
        put(bad, 22, uint16_t{65535});
        CHECK_FALSE(openBytes(bad));
        put(bad, 22, uint16_t{0});
        CHECK_FALSE(openBytes(bad));
        auto encoding = good;
        put(encoding, 20, uint16_t{0x55}); // MP3 inside a WAV file
        CHECK(openBytes(encoding).error().message == "audio: this kind of WAV file is not supported");
        auto numbers = readFile(kAssets / "values_f32.wav");
        put(numbers, 44, std::numeric_limits<float>::quiet_NaN());
        put(numbers, 48, std::numeric_limits<float>::infinity());
        CHECK(decoded(numbers) == std::vector<float>{0.0f, 0.0f, 0.0f, 0.5f});
    }
    SUBCASE("FLAC: 2^36 - 1 frames") {
        auto bad = readFile(kAssets / "tone.flac");
        bad[21] |= std::byte{0x0F};
        put(bad, 22, uint32_t{0xFFFFFFFF});
        checkHostile(bad);
        auto a = offline();
        CHECK(a->loadSound(bad).error().message.contains("load it with stream = true")); // 512 GB by its header
        auto stream = a->loadSound(bad, true);
        REQUIRE(stream);
        VoiceSource voice = openVoice(*a, *stream);
        CHECK(pull(*a, voice, 100'000).size() == 2 * 24000);
    }
    SUBCASE("Ogg: a page without a body") {
        const std::vector<std::byte> ogg = readFile(kAssets / "tone.ogg");
        checkHostile(std::span(ogg).first(27));
        auto bad = ogg;
        bad[26] = std::byte{0};
        checkHostile(bad);
        auto opus = readFile(kAssets / "tone.opus");
        checkHostile(std::span(opus).first(28));
        opus[26] = std::byte{0};
        checkHostile(opus);
    }
    SUBCASE("Vorbis: 17 KB that ask for 700 MB of code books") {
        std::vector<uint8_t> file;
        BitWriter first;
        first.put(1, 8);
        first.text("vorbis");
        first.put(0, 32); // version
        first.put(1, 8);  // channels
        first.put(48000, 32);
        first.put(0, 64);
        first.put(0, 32);
        first.put(0xB8, 8); // blocks of 256 and 2048
        first.put(1, 8);
        addPage(file, first.bytes, 2, 0);
        BitWriter comment;
        comment.put(3, 8);
        comment.text("vorbis");
        comment.put(0, 64);
        comment.put(1, 8);
        addPage(file, comment.bytes, 0, 1);
        BitWriter setup;
        setup.put(5, 8);
        setup.text("vorbis");
        setup.put(255, 8);
        for (int book = 0; book < 256; ++book) {
            setup.put(0x564342, 24);
            setup.put(2, 16);       // dimensions
            setup.put(1 << 17, 24); // entries
            setup.put(1, 1);        // ordered: all of them have the length 17
            setup.put(16, 5);
            setup.put(1 << 17, 18);
            setup.put(1, 4); // a table of 362 values
            setup.put(0, 64);
            setup.put(0, 4);
            setup.put(0, 1);
            for (int i = 0; i < 362; ++i) {
                setup.put(1, 1);
            }
        }
        addPage(file, setup.bytes, 0, 2);
        const auto bytes = std::as_bytes(std::span(file));
        checkHostile(bytes);
        CHECK_FALSE(openBytes(bytes));
    }
    CHECK(committedPeak() - before < size_t{128} << 20);
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("audio.stream");

TEST_CASE("PCM stream: a ring that the host fills") {
    auto a = offline();
    const auto sound = a->createPcmStream(1, 48000, 0.01f); // 480 frames
    REQUIRE(sound);
    CHECK(a->soundInfo(*sound)->streamed);
    std::vector<float> in(600);
    for (size_t i = 0; i < in.size(); ++i) {
        in[i] = static_cast<float>(i + 1) / 1024;
    }
    CHECK(a->writePcm(*sound, in) == 480);
    CHECK(a->writePcm(*sound, in) == 0);

    VoiceSource voice = openVoice(*a, *sound);
    CHECK(voice.frames == 0);
    CHECK_FALSE(voice.seek);
    CHECK(pull(*a, voice, 480, 100) == slice(in, 1, 0, 480));
    CHECK(a->stats().streamStarved == 0);

    std::vector<float> out(128, 7.0f);
    CHECK(voice.stream->read(out.data(), 128) == 0);
    CHECK(out == std::vector<float>(128)); // silence
    CHECK(a->stats().streamStarved == 1);
    CHECK_FALSE(voice.stream->finished());

    CHECK(a->writePcm(*sound, std::span(in).last(120)) == 120);
    CHECK(pull(*a, voice, 120, 60) == slice(in, 1, 480, 120));

    CHECK(a->writePcm(*sound, std::span(in).first(50)) == 50);
    a->releaseSound(*sound); // plays what is left, then ends
    CHECK(a->writePcm(*sound, in) == 0);
    CHECK_FALSE(voice.stream->finished());
    CHECK(voice.stream->read(out.data(), 128) == 50);
    CHECK(slice(out, 1, 0, 50) == slice(in, 1, 0, 50));
    CHECK(voice.stream->finished());
    CHECK(a->stats().streamStarved == 1); // the end is no gap
    CHECK(testAllocationsInCallback() == 0);
}

TEST_CASE("PCM stream: whole frames, one voice, sane sizes") {
    auto a = offline();
    const auto sound = a->createPcmStream(2, 44100, 0.1f);
    REQUIRE(sound);
    CHECK(a->writePcm(*sound, std::vector<float>(7)) == 3);
    {
        const VoiceSource voice = openVoice(*a, *sound);
        const auto second = openVoiceSource(implOf(*a), *sound, {});
        REQUIRE_FALSE(second);
        CHECK(second.error().message == "audio: a PCM stream plays in one voice at a time");
    }
    CHECK(openVoiceSource(implOf(*a), *sound, {})); // the first one is gone
    CHECK_FALSE(a->createPcmStream(0, 48000, 0.1f));
    CHECK_FALSE(a->createPcmStream(1, 48000, 0.0f));
    CHECK_FALSE(a->createPcmStream(1, 48000, 61.0f));
    CHECK_FALSE(a->createPcmStream(1, 48000, std::numeric_limits<float>::quiet_NaN()));
    CHECK(a->writePcm(SoundHandle{999}, std::vector<float>(2)) == 0);
}

TEST_CASE("a stream gives the samples of the memory sound") {
    auto a = offline();
    for (const std::string& name : kTones) { // the plan asks for WAV and FLAC; the others are the same decoder twice
        CAPTURE(name);
        const SoundHandle memory = load(*a, name, false), stream = load(*a, name, true);
        CHECK(a->soundInfo(stream)->streamed);
        for (uint32_t block : {128u, 1024u, 77u}) {
            VoiceSource voice = openVoice(*a, stream);
            CHECK(voice.channels == a->soundInfo(memory)->channels);
            CHECK(voice.sampleRate == a->soundInfo(memory)->sampleRate);
            CHECK(pull(*a, voice, 1'000'000, block) == samplesOf(*a, memory));
            CHECK(voice.stream->finished());
        }
    }
    CHECK(a->stats().streamStarved == 0);
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
}

TEST_CASE("a stream from bytes in memory, after its sound is released") {
    auto a = offline();
    for (const std::string& name : kTones) {
        CAPTURE(name);
        std::vector<std::byte> bytes = readFile(kAssets / name);
        const auto stream = a->loadSound(bytes, true);
        REQUIRE(stream);
        bytes.assign(bytes.size(), std::byte{0}); // it was copied
        VoiceSource voice = openVoice(*a, *stream);
        a->releaseSound(*stream);
        CHECK(pull(*a, voice, 1'000'000) == decodeFile(name).samples);
    }
}

TEST_CASE("a stream loops without a gap") {
    auto a = offline();
    struct Range {
        uint64_t start, end;
    };
    for (const std::string& name : kTones) {
        const SoundHandle memory = load(*a, name, false), stream = load(*a, name, true);
        const std::vector<float>& samples = samplesOf(*a, memory);
        const auto [frames, channels, rate, streamed, format] = *a->soundInfo(memory);
        for (const Range range : {Range{0, 0}, Range{0, 1'000'000}, Range{1000, 1100}, Range{500, 501}, Range{1000, 21000}}) {
            CAPTURE(name);
            CAPTURE(range.start);
            CAPTURE(range.end);
            const uint64_t end = range.end == 0 ? frames : std::min(range.end, frames);
            std::vector<float> expected = slice(samples, channels, 0, end);
            for (int round = 0; round < 3; ++round) {
                const auto part = slice(samples, channels, range.start, end - range.start);
                expected.insert(expected.end(), part.begin(), part.end());
            }
            VoiceSource voice = openVoice(*a, stream, {.loop = true, .loopStart = range.start, .loopEnd = range.end});
            CHECK(pull(*a, voice, expected.size() / channels) == expected);
            CHECK_FALSE(voice.stream->finished());
        }
    }
    CHECK(a->stats().streamStarved == 0);

    // Ranges without a frame end the stream; they do not hang.
    const SoundHandle stream = load(*a, "tone.wav", true);
    CHECK(openVoiceSource(implOf(*a), stream, {.loop = true, .loopStart = 5, .loopEnd = 5}).error().exitCode == 2);
    VoiceSource behind = openVoice(*a, stream, {.loop = true, .loopStart = 50'000});
    CHECK(pull(*a, behind, 100'000).size() == 2 * 24000);
    CHECK(behind.stream->finished());
    std::vector<std::byte> header = readFile(kAssets / "values_s16.wav");
    header.resize(44);
    const auto empty = a->loadSound(header, true);
    REQUIRE(empty);
    VoiceSource nothing = openVoice(*a, *empty, {.loop = true});
    CHECK(pull(*a, nothing, 100).empty());
    CHECK(nothing.stream->finished());
}

TEST_CASE("start and seek in a stream") {
    auto a = offline();
    for (const std::string& name : {"tone.wav", "tone.flac", "tone.mp3", "tone.ogg"}) { // Opus: the next test
        CAPTURE(name);
        const SoundHandle memory = load(*a, name, false), stream = load(*a, name, true);
        const std::vector<float>& samples = samplesOf(*a, memory);
        const auto [frames, channels, rate, streamed, format] = *a->soundInfo(memory);
        const std::vector<float> rest = slice(samples, channels, 12345, frames - 12345);

        VoiceSource voice = openVoice(*a, stream, {.startFrame = 12345});
        CHECK(pull(*a, voice, 1'000'000) == rest);

        voice = openVoice(*a, stream);
        CHECK(pull(*a, voice, 300) == slice(samples, channels, 0, 300));
        voice.seek(12345);
        CHECK(pull(*a, voice, 1'000'000) == rest);
        CHECK(voice.stream->finished());
        voice.seek(100); // back from the end
        CHECK_FALSE(voice.stream->finished());
        voice.seek(7000); // the last one counts
        voice.seek(12345);
        CHECK(pull(*a, voice, 1'000'000) == rest);
        voice.seek(0);
        CHECK(pull(*a, voice, 1'000'000) == samples);
        voice.seek(frames);
        CHECK(pull(*a, voice, 100).empty());
        CHECK(voice.stream->finished());
        voice.seek(uint64_t{1} << 40);
        CHECK(pull(*a, voice, 100).empty());
        CHECK(voice.stream->finished());
    }
    CHECK(a->stats().streamStarved == 0);

    const SoundHandle memory = load(*a, "tone.wav", false), stream = load(*a, "tone.wav", true);
    VoiceSource voice = openVoice(*a, stream, {.loop = true, .loopStart = 1000, .loopEnd = 2000});
    CHECK(pull(*a, voice, 2500).size() == 5000);
    voice.seek(500); // before the range
    auto expected = slice(samplesOf(*a, memory), 2, 500, 1500);
    const auto part = slice(samplesOf(*a, memory), 2, 1000, 1000);
    expected.insert(expected.end(), part.begin(), part.end());
    CHECK(pull(*a, voice, 2500) == expected);
    voice.seek(3250); // behind the range: wraps into it
    CHECK(pull(*a, voice, 750) == slice(samplesOf(*a, memory), 2, 1250, 750));
}

TEST_CASE("Opus: a seek goes to the right frame") {
    auto a = offline();
    const SoundHandle memory = load(*a, "tone.opus", false), stream = load(*a, "tone.opus", true);
    VoiceSource voice = openVoice(*a, stream);
    voice.seek(12345);
    const auto got = pull(*a, voice, 1'000'000);
    const auto wanted = slice(samplesOf(*a, memory), 1, 12345, a->soundInfo(memory)->frames - 12345);
    REQUIRE(got.size() == wanted.size());
    // The decoder starts 80 ms before the place (RFC 7845) and nears the state that it has without a seek: the place is exact, the
    // samples nearly.
    const auto difference = [&](size_t shift) { // rms against the memory sound, moved by shift - 1 frames
        double sum = 0;
        for (size_t i = 1; i + 1 < got.size(); ++i) {
            const double d = got[i] - wanted[i + shift - 1];
            sum += d * d;
        }
        return std::sqrt(sum / static_cast<double>(got.size()));
    };
    CHECK(difference(1) < 0.015);
    CHECK(difference(0) > 0.02);
    CHECK(difference(2) > 0.02);
}

TEST_CASE("offline never starves: pitch 8 at the lowest output rate") {
    auto a = offline(8000);
    const SoundHandle memory = load(*a, "tone.flac", false), stream = load(*a, "tone.flac", true);
    VoiceSource voice = openVoice(*a, stream);
    CHECK(pull(*a, voice, 1'000'000, 128 * 8 * 48000 / 8000) == samplesOf(*a, memory));
    CHECK(a->stats().streamStarved == 0);
}

TEST_CASE("a device stream without a worker thread: update fills, a gap is silence and counted") {
    registerCVars();
    CVarRegistry::get().set("au.Stream.BufferMs", "50", CVarSource::Code);
    auto [a, fake] = make();
    REQUIRE(a);
    const SoundHandle memory = load(*a, "tone.wav", false), stream = load(*a, "tone.wav", true);
    VoiceSource voice = openVoice(*a, stream);
    std::vector<float> got, block(2 * 128);
    const auto read = [&] {
        block.assign(block.size(), 7.0f);
        const uint32_t n = voice.stream->read(block.data(), 128);
        CHECK(std::all_of(block.begin() + 2 * n, block.end(), [](float v) { return v == 0; }));
        got.insert(got.end(), block.begin(), block.begin() + 2 * n);
        return n;
    };
    while (read() == 128) { // no update: the ring runs dry
    }
    CHECK(got.size() < 2 * 24000);
    CHECK_FALSE(voice.stream->finished());
    CHECK(a->stats().streamStarved == 1);
    read();
    CHECK(a->stats().streamStarved == 2);
    while (!voice.stream->finished()) {
        a->update(0.01);
        read();
    }
    CHECK(got == samplesOf(*a, memory)); // nothing was lost in the gap
}

TEST_CASE("a device stream with its thread: nobody calls update") {
    registerCVars();
    CVarRegistry::get().set("au.Stream.BufferMs", "50", CVarSource::Code);
    auto [a, fake] = make({.threadedWorker = true});
    REQUIRE(a);
    const SoundHandle memory = load(*a, "tone.wav", false), stream = load(*a, "tone.wav", true);
    const std::vector<float>& samples = samplesOf(*a, memory);
    VoiceSource voice = openVoice(*a, stream);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    const auto play = [&](size_t frames) { // the reader's thread; stops at the end of the sound
        std::vector<float> got;
        std::thread([&] {
            std::vector<float> block(2 * 128);
            while (got.size() < 2 * frames && !voice.stream->finished() && std::chrono::steady_clock::now() < deadline) {
                uint32_t n = 0;
                {
                    const rt::CallbackScope callback;
                    n = voice.stream->read(block.data(), 128);
                }
                got.insert(got.end(), block.begin(), block.begin() + 2 * n);
                if (n < 128) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
            }
        }).join();
        return got;
    };
    CHECK(play(1'000'000) == samples);
    for (uint64_t frame : {12345u, 0u, 20000u, 3u}) {
        voice.seek(frame);
        const auto got = play(2000);
        const size_t frames = got.size() / 2;
        CHECK(frames >= 2000);
        CHECK(got == slice(samples, 2, frame, frames));
    }
    // Many voices that come and go, some while the thread decodes them.
    for (int i = 0; i < 200; ++i) {
        std::vector<VoiceSource> voices;
        for (int k = 0; k < 4; ++k) {
            voices.push_back(openVoice(*a, stream, {.startFrame = static_cast<uint64_t>(k) * 1000}));
        }
        voices[1].seek(static_cast<uint64_t>(i) * 100);
        a->update(0.001);
    }
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
    CHECK(std::chrono::steady_clock::now() < deadline);
    voice.seek(0);
    a.reset(); // while the thread decodes
}

TEST_SUITE_END();

// Through the finished mixer. Task 8 registers this suite.
TEST_SUITE_BEGIN("audio.e2e.decode");

TEST_CASE("a stream sounds like the memory sound, also in a loop") {
    makeExact();
    for (const char* name : {"tone.wav", "tone.flac"}) {
        CAPTURE(name);
        for (const PlayDesc& desc : {PlayDesc{}, PlayDesc{.loop = true}, PlayDesc{.pitch = 1.5f}, PlayDesc{.startFrame = 12345}}) {
            std::vector<float> out[2];
            for (int stream : {0, 1}) {
                auto a = offline();
                REQUIRE(a->play(load(*a, name, stream != 0), desc));
                out[stream] = renderFrames(*a, 80'000);
                CHECK(a->stats().streamStarved == 0);
            }
            CHECK(std::ranges::any_of(out[0], [](float v) { return v != 0; }));
            CHECK(out[0] == out[1]);
        }
    }
}

TEST_CASE("seek in a playing stream; a PCM stream until its release") {
    makeExact();
    auto a = offline();
    const SoundHandle memory = load(*a, "tone.wav", false), stream = load(*a, "tone.wav", true);
    const auto voice = a->play(stream);
    REQUIRE(voice);
    CHECK(renderFrames(*a, 1280).size() == 2560);
    REQUIRE(a->seek(*voice, 12345));
    CHECK(renderFrames(*a, 2000) == slice(samplesOf(*a, memory), 2, 12345, 2000));
    a->stop(*voice);
    CHECK(renderFrames(*a, 4800).size() == 9600);

    const auto pcm = a->createPcmStream(2, 48000, 0.1f);
    REQUIRE(pcm);
    REQUIRE(a->writePcm(*pcm, std::vector<float>(2 * 1000, 0.5f)) == 1000);
    const auto live = a->play(*pcm);
    REQUIRE(live);
    const auto out = renderFrames(*a, 1280);
    CHECK(out[2 * 999] == 0.5f);
    CHECK(out[2 * 1000] == 0.0f);
    a->update(0);
    CHECK(a->voiceState(*live) == VoiceState::Playing);
    a->releaseSound(*pcm);
    CHECK(renderFrames(*a, 1280).size() == 2560);
    a->update(0);
    CHECK(a->voiceState(*live) == VoiceState::Ended);
}

TEST_SUITE_END();
