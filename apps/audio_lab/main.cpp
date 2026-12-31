// audio_lab (plan F17 Task 8): checks by hand with real sound devices; docs/audio.md has the list. Public interface only.
//
// It opens a microphone only for --record, --monitor and --level, and then prints "microphone: OPEN" and "microphone: CLOSED".
// Without an option it prints the help and opens nothing. Exit codes: 0, 2 = wrong use or a file, 3 = device or permission.
#include "FromChars.h"
#include "Microphone.h"

#include <engine/CVar.h>
#include <engine/audio/Audio.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <exception>
#include <format>
#include <fstream>
#include <functional>
#include <numbers>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {

namespace fs = std::filesystem;
using namespace eng;
using namespace eng::audio;

constexpr const char* kHelp = R"(audio_lab: tries out the audio library with the sound devices of this computer.

  --list-devices                      the outputs and microphones, with their ids
  --play <file> [--loop] [--3d-orbit] a WAV, FLAC, MP3, Ogg Vorbis or Opus file; --3d-orbit: it circles around you
  --tone <hz>                         a quiet sine tone (-20 dB)
  --render <file> --out <wav>         mixes a file into a new WAV file; no device is used
  --mic-status                        may this program use a microphone? Opens nothing
  --mic-request                       asks the system for the permission; opens nothing
  --record <wav>                      the microphone into a new WAV file
  --level                             the level of the microphone
  --monitor                           you hear the microphone; use headphones

  --seconds <s>                       length: --play (default: to the end), --tone (3), --record (5), --level, --monitor (10)
  --device <id>                       an id of --list-devices: the output, or the microphone of --record, --level, --monitor

  Steps that can be tried out; a program that was built without one says so.
  --hrtf                              --play with --3d-orbit: for headphones, also from behind
  --echo --noise --gain               --record, --level, --monitor: echo cancellation, noise suppression, automatic gain
  --switch <s>                        turns the chosen steps off and on again every <s> seconds, and prints it: hear the difference
  --help

Ctrl+C ends a mode early. Only --record, --level and --monitor open a microphone; they print a line when it opens and when it closes.
Exit code: 0, 2 = wrong use or a file, 3 = device or permission.
)";

constexpr double kMaxSeconds = 24 * 3600;

volatile std::sig_atomic_t stopRequested = 0;

template <class... Args>
void say(std::format_string<Args...> format, Args&&... args) {
    const std::string line = std::format(format, std::forward<Args>(args)...) + "\n";
    std::fwrite(line.data(), 1, line.size(), stdout);
    std::fflush(stdout); // the user watches it, also through a pipe
}

std::unexpected<Error> usage(std::string text) {
    return std::unexpected(Error{2, std::move(text)});
}

fs::path pathOf(const std::string& utf8) {
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

// ---------------------------------------------------------------------------------------- command line

struct Options {
    std::string mode; // the option that chose it; empty = help
    std::string value; // its file or number
    std::optional<std::string> out, device;
    std::optional<double> seconds;
    bool loop = false, orbit = false, hrtf = false;
    MicProcessing mic;
    std::optional<double> switchSeconds;
};

std::optional<double> numberOf(const std::string& text) {
    double value = 0;
    const auto [end, error] = eng::compat::fromChars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size() && std::isfinite(value) ? std::optional(value) : std::nullopt;
}

struct Mode {
    const char* name;
    bool value;
    const char* extras; // the other options that it takes
};
constexpr std::array kModes{
    Mode{"--list-devices", false, ""},
    Mode{"--play", true, "--loop --3d-orbit --hrtf --switch --seconds --device"},
    Mode{"--tone", true, "--seconds --device"},
    Mode{"--render", true, "--out"},
    Mode{"--mic-status", false, ""},
    Mode{"--mic-request", false, ""},
    Mode{"--record", true, "--echo --noise --gain --switch --seconds --device"},
    Mode{"--level", false, "--echo --noise --gain --switch --seconds --device"},
    Mode{"--monitor", false, "--echo --noise --gain --switch --seconds --device"},
};

Result<Options> parse(const std::vector<std::string>& args) {
    Options o;
    const Mode* mode = nullptr;
    std::vector<std::string> extras;
    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg == "--help") {
            return Options{};
        }
        const auto value = [&]() -> Result<std::string> {
            if (i + 1 == args.size()) {
                return usage(arg + " needs a value");
            }
            return args[++i];
        };
        if (const auto it = std::ranges::find_if(kModes, [&](const Mode& m) { return arg == m.name; }); it != kModes.end()) {
            if (mode) {
                return usage(std::format("{} and {} exclude each other", mode->name, arg));
            }
            mode = &*it;
            o.mode = arg;
            if (mode->value) {
                auto v = value();
                if (!v) {
                    return std::unexpected(v.error());
                }
                o.value = *v;
            }
            continue;
        }
        if (std::ranges::find(extras, arg) != extras.end()) {
            return usage(arg + " is there twice");
        }
        extras.push_back(arg);
        if (arg == "--loop") {
            o.loop = true;
        } else if (arg == "--3d-orbit") {
            o.orbit = true;
        } else if (arg == "--hrtf") {
            o.hrtf = true;
        } else if (arg == "--echo") {
            o.mic.echoCancellation = true;
        } else if (arg == "--noise") {
            o.mic.noiseSuppression = true;
        } else if (arg == "--gain") {
            o.mic.autoGain = true;
        } else if (arg == "--out" || arg == "--device" || arg == "--seconds" || arg == "--switch") {
            auto v = value();
            if (!v) {
                return std::unexpected(v.error());
            }
            if (arg == "--out") {
                o.out = *v;
            } else if (arg == "--device") {
                o.device = *v;
            } else {
                std::optional<double>& number = arg == "--switch" ? o.switchSeconds : o.seconds;
                number = numberOf(*v);
                if (!number || *number <= 0 || *number > kMaxSeconds) {
                    return usage(arg + " needs a number above 0");
                }
            }
        } else {
            return usage("unknown option " + arg + "; see --help");
        }
    }
    for (const std::string& extra : extras) {
        if (!mode || !(std::string(" ") + mode->extras + " ").contains(" " + extra + " ")) {
            return usage(mode ? std::format("{} does not go with {}", extra, mode->name) : extra + " needs a mode; see --help");
        }
    }
    if (o.hrtf && !o.orbit) {
        return usage("--hrtf needs --3d-orbit: a sound without a place does not change");
    }
    if (o.switchSeconds && !o.hrtf && o.mic == MicProcessing{}) {
        return usage("--switch needs a step to switch; see --help");
    }
    registerCVars(); // a cvar is there when the program has the code
    if (o.hrtf && !CVarRegistry::get().find("au.Hrtf.Enable")) {
        return usage("this program has no HRTF (it was built without ENG_AUDIO_HRTF)");
    }
    if (o.mic != MicProcessing{} && !CVarRegistry::get().find("au.Mic.NoiseSuppression")) {
        return usage("this program cannot process the microphone (it was built without ENG_AUDIO_VOICE)");
    }
    return o;
}

// The steps of the command line while a mode runs: on at the start, and with --switch off and on in turns.
class Steps {
public:
    Steps(const Options& o, std::function<void(bool)> turn) : every_(o.switchSeconds), turn_(std::move(turn)) {}
    void at(double seconds) {
        const bool on = !every_ || std::fmod(std::floor(seconds / *every_), 2) == 0;
        if (on != std::exchange(on_, on)) {
            turn_(on);
        }
    }

private:
    std::optional<double> every_;
    std::function<void(bool)> turn_;
    bool on_ = true;
};

// --------------------------------------------------------------------------------------------- devices

Result<std::unique_ptr<Audio>> openAudio() { // the output is opened and silent until something plays
    return Audio::create({});
}

Result<void> useOutput(Audio& audio, const Options& o) {
    return o.device ? audio.setOutputDevice(*o.device) : Result<void>{};
}

// Calls `step` with the seconds since the start, about 100 times per second, until it returns false or Ctrl+C is pressed.
void run(Audio& audio, const std::function<bool(double)>& step) {
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    auto last = start;
    while (!stopRequested) {
        const auto now = Clock::now();
        audio.update(std::chrono::duration<double>(now - last).count());
        last = now;
        for (const Event& e : audio.takeEvents()) {
            switch (e.type) {
            case EventType::OutputLost: say("output: lost"); break;
            case EventType::OutputChanged: say("output: now {}", e.text.empty() ? "another device" : e.text); break;
            case EventType::DeviceListChanged: say("devices: the list changed"); break;
            default: break;
            }
        }
        if (!step(std::chrono::duration<double>(now - start).count())) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void letItSound(Audio& audio) { // what the limiter and the device still hold
    run(audio, [](double seconds) { return seconds < 0.2; });
}

Result<void> listDevices() {
    auto audio = openAudio();
    if (!audio) {
        return std::unexpected(audio.error());
    }
    for (const DeviceKind kind : {DeviceKind::Output, DeviceKind::Input}) {
        const auto devices = (*audio)->devices(kind);
        say("{}", kind == DeviceKind::Output ? "outputs:" : "microphones:");
        for (const DeviceInfo& d : devices) {
            say("  {} {}\n      {}", d.isDefault ? "*" : " ", d.name, d.id);
        }
        if (devices.empty()) {
            say("    none");
        }
    }
    say("* = the system default");
    return {};
}

// ------------------------------------------------------------------------------------------------ play

Spatial orbitAt(double seconds) { // once around the listener in 8 s, 2 m away
    const double turn = 2 * std::numbers::pi / 8, angle = turn * seconds;
    const auto sine = static_cast<float>(std::sin(angle)), cosine = static_cast<float>(std::cos(angle));
    const auto speed = static_cast<float>(2 * turn);
    return {.position = {2 * sine, 0, -2 * cosine}, .velocity = {speed * cosine, 0, speed * sine}};
}

Result<void> play(const Options& o) {
    auto created = openAudio();
    if (!created) {
        return std::unexpected(created.error());
    }
    Audio& audio = **created;
    if (auto used = useOutput(audio, o); !used) {
        return used;
    }
    const auto sound = audio.loadSound(pathOf(o.value), true);
    if (!sound) {
        return std::unexpected(sound.error());
    }
    const auto hrtf = [](bool on) {
        CVarRegistry::get().find("au.Hrtf.Enable")->set(on, CVarSource::Console);
        say("HRTF: {}", on ? "on" : "off");
    };
    if (o.hrtf) {
        hrtf(true);
    }
    Steps steps(o, hrtf);
    PlayDesc desc{.loop = o.loop};
    if (o.orbit) {
        desc.spatial = orbitAt(0);
    }
    const auto voice = audio.play(*sound, desc);
    if (!voice) {
        return std::unexpected(voice.error());
    }
    const SoundInfo info = audio.soundInfo(*sound).value_or(SoundInfo{});
    say("playing: {}, {} channels, {} Hz, {:.1f} s", info.format, info.channels, info.sampleRate,
        static_cast<double>(info.frames) / std::max(info.sampleRate, 1u));
    run(audio, [&](double seconds) {
        if (o.orbit) {
            audio.setSpatial(*voice, orbitAt(seconds));
        }
        if (o.hrtf) {
            steps.at(seconds);
        }
        return audio.voiceState(*voice) != VoiceState::Ended && !(o.seconds && seconds >= *o.seconds);
    });
    audio.stop(*voice, 0.05f);
    stopRequested = 0; // the fade below is short
    letItSound(audio);
    return {};
}

Result<void> tone(const Options& o) {
    const auto hz = numberOf(o.value);
    if (!hz || *hz < 20 || *hz > 20000) {
        return usage("--tone needs a frequency from 20 to 20000 Hz");
    }
    auto created = openAudio();
    if (!created) {
        return std::unexpected(created.error());
    }
    Audio& audio = **created;
    if (auto used = useOutput(audio, o); !used) {
        return used;
    }
    // A loop of whole periods, so that its seam cannot be heard.
    const double rate = audio.sampleRate();
    const double periods = std::max(1.0, std::round(*hz));
    std::vector<float> samples(static_cast<size_t>(std::round(periods * rate / *hz)));
    for (size_t i = 0; i < samples.size(); ++i) {
        samples[i] = static_cast<float>(0.1 * std::sin(2 * std::numbers::pi * periods * static_cast<double>(i) /
                                                       static_cast<double>(samples.size())));
    }
    const auto sound = audio.createSound({.samples = samples, .channels = 1, .sampleRate = audio.sampleRate()});
    if (!sound) {
        return std::unexpected(sound.error());
    }
    const auto voice = audio.play(*sound, {.loop = true, .fadeInSeconds = 0.02f});
    if (!voice) {
        return std::unexpected(voice.error());
    }
    const double length = o.seconds.value_or(3);
    say("tone: {} Hz at -20 dB, {} s", *hz, length);
    run(audio, [&](double seconds) { return seconds < length; });
    audio.stop(*voice, 0.02f);
    stopRequested = 0;
    letItSound(audio);
    return {};
}

// ---------------------------------------------------------------------------------------------- render

void put(std::ofstream& file, uint32_t value, int bytes) { // little endian
    for (int i = 0; i < bytes; ++i) {
        file.put(static_cast<char>(value >> (8 * i) & 0xff));
    }
}

void writeHeader(std::ofstream& file, uint32_t channels, uint32_t rate, uint32_t dataBytes) { // 16-bit PCM
    file.write("RIFF", 4);
    put(file, 36 + dataBytes, 4);
    file.write("WAVEfmt ", 8);
    put(file, 16, 4);
    put(file, 1, 2);
    put(file, channels, 2);
    put(file, rate, 4);
    put(file, rate * channels * 2, 4);
    put(file, channels * 2, 2);
    put(file, 16, 2);
    file.write("data", 4);
    put(file, dataBytes, 4);
}

Result<void> render(const Options& o) {
    if (!o.out) {
        return usage("--render needs --out <wav>");
    }
    const fs::path target = pathOf(*o.out);
    std::error_code ignored;
    if (fs::exists(target, ignored)) {
        return usage("the file of --out exists already");
    }
    auto created = Audio::create({.output = Output::Offline});
    if (!created) {
        return std::unexpected(created.error());
    }
    Audio& audio = **created;
    const auto sound = audio.loadSound(pathOf(o.value), true);
    if (!sound) {
        return std::unexpected(sound.error());
    }
    const SoundInfo info = audio.soundInfo(*sound).value_or(SoundInfo{});
    const auto voice = audio.play(*sound);
    if (!voice) {
        return std::unexpected(voice.error());
    }
    // As long as the sound, without the delay of the limiter. A length that the file does not tell: until the voice ends.
    const uint64_t rate = audio.sampleRate(), channels = audio.channels();
    const uint64_t length = info.sampleRate > 0 ? (info.frames * rate + info.sampleRate - 1) / info.sampleRate : 0;
    const uint64_t mostFrames = (uint64_t{0xffffffff} - 36) / (channels * 2);
    if (length > mostFrames) {
        return usage("the result is too long for a WAV file (4 GiB)");
    }
    std::ofstream file(target, std::ios::binary);
    if (!file) {
        return usage("cannot write the file of --out");
    }
    writeHeader(file, static_cast<uint32_t>(channels), static_cast<uint32_t>(rate), 0);
    std::vector<float> block(1024 * channels);
    if (auto dropped = audio.render(std::span(block).first(audio.outputLatencyFrames() * channels)); !dropped) {
        return dropped;
    }
    uint64_t written = 0;
    bool more = true;
    while (more && !stopRequested) {
        const uint64_t frames = std::min<uint64_t>(1024, (length > 0 ? length : mostFrames) - written);
        const auto part = std::span(block).first(frames * channels);
        if (auto rendered = audio.render(part); !rendered) {
            return rendered;
        }
        audio.update(0);
        for (const float v : part) {
            put(file, static_cast<uint32_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767)), 2);
        }
        written += frames;
        more = length > 0 ? written < length : written < mostFrames && audio.voiceState(*voice) != VoiceState::Ended;
    }
    file.seekp(0);
    writeHeader(file, static_cast<uint32_t>(channels), static_cast<uint32_t>(rate), static_cast<uint32_t>(written * channels * 2));
    file.close();
    if (!file) {
        return usage("cannot write the file of --out");
    }
    say("rendered: {} frames, {} Hz, {} channels", written, rate, channels);
    return {};
}

// ------------------------------------------------------------------------------------------ microphone

const char* textOf(MicPermission permission) {
    switch (permission) {
    case MicPermission::Unknown: return "unknown (the system tells it only when a microphone is opened)";
    case MicPermission::NotRequired: return "not required";
    case MicPermission::NotAsked: return "not asked yet; use --mic-request";
    case MicPermission::Granted: return "granted";
    case MicPermission::Denied:
#ifdef __APPLE__
        return "denied by the user (System Settings, Privacy & Security, Microphone)";
#else
        return "denied by the user (Windows: ms-settings:privacy-microphone)";
#endif
    case MicPermission::Restricted:
#ifdef __APPLE__
        return "restricted by the system";
#else
        return "restricted by the system (Windows: ms-settings:privacy-microphone)";
#endif
    case MicPermission::UsageDescriptionMissing: return "usage description missing (NSMicrophoneUsageDescription in Info.plist)";
    }
    return "";
}

Result<void> microphoneState(bool request) {
    auto created = openAudio();
    if (!created) {
        return std::unexpected(created.error());
    }
    Audio& audio = **created;
    if (request) {
        audio.requestMicrophone(); // the answer is an event, which `run` takes; the state tells the same
        run(audio, [&](double seconds) { return seconds < 60 && (seconds < 0.1 || audio.microphonePermission() == MicPermission::NotAsked); });
    }
    const MicPermission state = audio.microphonePermission();
    say("microphone permission: {}", textOf(state));
    const bool refused = state != MicPermission::Granted && state != MicPermission::NotRequired && state != MicPermission::Unknown;
    if (request && refused) {
        return std::unexpected(Error{3, "microphone: no permission"});
    }
    return {};
}

Microphone microphoneOf(Audio& audio) {
    return Microphone(audio, [&audio](const Microphone::Step& step) { run(audio, step); }, [](const char* line) { say("{}", line); });
}

// Until `length` seconds of the microphone have arrived. By its own frames: a busy computer may deliver them late.
Result<void> listen(const Options& o, Audio& audio, Microphone& microphone, double length, const std::function<void(double)>& step) {
    const auto processing = [&] { say("microphone processing: {}", microphone.capture().appliedProcessing()); };
    Steps steps(o, [&](bool on) {
        (void)microphone.capture().setProcessing(on ? o.mic : MicProcessing{}); // a microphone that has failed is seen below
        processing();
    });
    if (o.mic != MicProcessing{}) {
        processing();
    }
    (void)microphone.drain(); // from before the start
    const double wanted = length * CaptureDesc{}.sampleRate;
    double got = 0, lastArrival = 0;
    bool stalled = false;
    run(audio, [&](double seconds) {
        if (const uint64_t frames = microphone.drain(); frames > 0) {
            got += static_cast<double>(frames);
            lastArrival = seconds;
        }
        stalled = seconds - lastArrival > kStallSeconds;
        steps.at(seconds);
        if (step) {
            step(seconds);
        }
        return got < wanted && !stalled && !microphone.failure();
    });
    if (auto failed = microphone.failure()) {
        return std::unexpected(*failed);
    }
    return stalled ? Result<void>(std::unexpected(Error{3, "microphone: the device gives no signal"})) : Result<void>{};
}

Result<void> record(const Options& o) {
    const fs::path target = pathOf(o.value);
    std::error_code error;
    if (fs::exists(target, error)) { // before the microphone is opened
        return usage("the file of --record exists already");
    }
    auto created = openAudio();
    if (!created) {
        return std::unexpected(created.error());
    }
    Microphone microphone = microphoneOf(**created);
    if (auto opened = microphone.open(o.device, o.mic); !opened) {
        return opened;
    }
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), error); // startRecording says what is wrong
    }
    const double length = o.seconds.value_or(5);
    if (auto started = microphone.capture().startRecording({.path = target, .maxSeconds = length}); !started) {
        return started;
    }
    auto result = listen(o, **created, microphone, length, {});
    const auto info = microphone.capture().stopRecording(); // also after a failure: the file holds what came before
    if (!info) {
        return result ? Result<void>(std::unexpected(info.error())) : result;
    }
    say("recorded: {:.2f} s, {} frames lost", info->seconds, info->overruns);
    return result;
}

double decibels(float level) {
    return 20 * std::log10(std::max(level, 1e-5f));
}

Result<void> level(const Options& o) {
    auto created = openAudio();
    if (!created) {
        return std::unexpected(created.error());
    }
    Microphone microphone = microphoneOf(**created);
    if (auto opened = microphone.open(o.device, o.mic); !opened) {
        return opened;
    }
    double next = 0;
    return listen(o, **created, microphone, o.seconds.value_or(10), [&](double seconds) {
        if (seconds >= next) {
            next = seconds + 0.1;
            const Level now = microphone.capture().level();
            const auto bars = static_cast<size_t>(std::clamp((decibels(now.peak) + 60) / 2, 0.0, 30.0));
            say("peak {:6.1f} dB  rms {:6.1f} dB  {}", decibels(now.peak), decibels(now.rms), std::string(bars, '#'));
        }
    });
}

Result<void> monitor(const Options& o) {
    auto created = openAudio();
    if (!created) {
        return std::unexpected(created.error());
    }
    Microphone microphone = microphoneOf(**created);
    if (auto opened = microphone.open(o.device, o.mic); !opened) {
        return opened;
    }
    if (auto on = microphone.capture().setMonitor({}, 1); !on) {
        return on;
    }
    return listen(o, **created, microphone, o.seconds.value_or(10), {});
}

// ------------------------------------------------------------------------------------------------ main

int runLab(const std::vector<std::string>& args) {
    const auto options = parse(args);
    Result<void> result;
    if (!options) {
        result = std::unexpected(options.error());
    } else if (const std::string& mode = options->mode; mode.empty()) {
        std::fputs(kHelp, stdout);
    } else {
        result = mode == "--list-devices" ? listDevices()
                 : mode == "--play"       ? play(*options)
                 : mode == "--tone"       ? tone(*options)
                 : mode == "--render"     ? render(*options)
                 : mode == "--record"     ? record(*options)
                 : mode == "--level"      ? level(*options)
                 : mode == "--monitor"    ? monitor(*options)
                                          : microphoneState(mode == "--mic-request");
    }
    if (!result) {
        std::fprintf(stderr, "audio_lab: %s\n", result.error().message.c_str());
        return result.error().exitCode;
    }
    return 0;
}

int guarded(const std::function<int()>& body) {
    std::signal(SIGINT, [](int) { stopRequested = 1; });
    try {
        return body();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "audio_lab: %s\n", e.what());
        return 2;
    }
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    const UINT before = GetConsoleOutputCP(); // 0 without a console
    SetConsoleOutputCP(CP_UTF8);              // names of devices
    const int code = guarded([&] {
        std::vector<std::string> args;
        for (int i = 0; i < argc; ++i) {
            const std::u8string text = fs::path(argv[i]).u8string();
            args.emplace_back(text.begin(), text.end());
        }
        return runLab(args);
    });
    if (before != 0) {
        SetConsoleOutputCP(before);
    }
    return code;
}
#else
int main(int argc, char** argv) {
    return guarded([&] { return runLab(std::vector<std::string>(argv, argv + argc)); });
}
#endif
