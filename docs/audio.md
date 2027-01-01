# Audio (`engine::audio`)

A separate, optional library: playback, mixing, effects, 3D sound, offline rendering and the microphone. The renderer does not
need it, and it does not need the renderer. Headers: `<engine/audio/*.h>`, namespace `eng::audio`, CMake target `engine::audio`,
option `ENG_AUDIO` (ON on Windows and in the presets `linux-clang`, `macos-clang`, `ios` and those of Android and the web). Version 0.12.0
(`<engine/audio/Version.h>`), counted apart from the renderer facade.

**The microphone opens only in `Audio::openCapture`.** Creating an `Audio`, listing devices, reading the permission, asking for it
(`requestMicrophone`) and loading an ini with a device name open nothing. One exception: a browser can only be asked by opening the
microphone, so on the web `requestMicrophone` opens it and closes it at once when the user allows it.

In a project that uses an installed package (`README.md`, "Use as a library"):

```cmake
find_package(Engine 1.0 REQUIRED CONFIG COMPONENTS audio)   # fails when the package was built with ENG_AUDIO=OFF
target_link_libraries(my_app PRIVATE engine::audio)
```

`tests/install/audio_consumer` is a complete small program. The licences of the libraries inside (miniaudio, stb_vorbis, Opus, opusfile,
libogg) are in `licenses/` of the package. `docs/audio-changelog.md` lists the changes of the interface; before 1.0.0 a MINOR version may
change a declaration.

## Play a sound

```cpp
#include <engine/audio/Audio.h>
using namespace eng::audio;

auto created = Audio::create(descFromCVars());          // or Audio::create({}): the system default output
if (!created) { /* created.error().message, exitCode 2 or 3 */ }
Audio& audio = **created;

auto step  = audio.loadSound("sounds/step.wav");        // decoded into memory
auto music = audio.loadSound("sounds/music.ogg", true); // decoded while it plays
if (!step || !music) { /* the error names the reason */ }
auto effects = audio.createBus("effects");
(void)audio.play(*music, {.volume = 0.5f, .loop = true, .fadeInSeconds = 1.0f});
(void)audio.play(*step, {.bus = *effects, .spatial = Spatial{.position = {2, 0, -1}}});

// once per frame
audio.update(frameSeconds);
for (const Event& e : audio.takeEvents()) { /* VoiceEnded, OutputChanged, ... */ }
```

A computer without a sound device is no error: `state()` is `NoDevice`, the clock runs on, voices keep their time, and the output
starts when a device appears.

## Record

```cpp
if (audio.microphonePermission() == MicPermission::NotAsked) {
    audio.requestMicrophone();      // the answer comes later as the event MicPermissionChanged
}
auto mic = audio.openCapture();     // from here on the microphone is open
if (!mic) { /* e.g. "microphone: access denied by the system (Settings: ms-settings:privacy-microphone)" */ }
(void)(*mic)->startRecording({.path = "Saved/Recordings/take.wav"});   // 16-bit WAV; the directory must exist
// ... update() each frame; (*mic)->level() for a meter, (*mic)->read(buffer) for the samples ...
auto info = (*mic)->stopRecording();                                   // frames, seconds, lost frames
audio.closeCapture(*mic);           // closed; the pointer is no longer valid
```

- One capture at a time. A refusal can also come after `openCapture`: `state()` is then `Failed`, `failure()` and `message()` say why,
  and there is one event `CaptureFailed`. Close it in that case too.
- `CaptureState::Stopped` is reserved: nothing in the library sets it. A capture is `Opening`, `Running` or `Failed` until
  `closeCapture`.
- `read`, a recording and the monitor each have their own buffer, so a slow reader does not damage a recording.
- A recording never overwrites a file unless `overwrite` is set, and stays readable when the program is killed: at most the last
  second is missing. `Pcm16` and `Pcm24` clamp to -1..1; `Float32` keeps every value as it came.
- `setMonitor(bus, volume)` lets the user hear the microphone. It is off until that call, and with loudspeakers it can howl.
- Echo cancellation, noise suppression and automatic gain in `CaptureDesc` are wishes. `appliedProcessing()` says what runs; on
  Windows, Linux, macOS and Android that is `"none"` unless the library was built with `ENG_AUDIO_VOICE` (next section).
- `setProcessing({.noiseSuppression = true})` changes the three while the microphone is open: it is not closed, and a recording has
  no gap. The cvars `au.Mic.*` do the same. A step is on at the start when `CaptureDesc` or its cvar asks for it; after that the last
  change counts, and a cvar changes only its own step.

### Echo cancellation, noise suppression, gain control

A build with `-DENG_AUDIO_VOICE=ON` (off by default, on in the Android presets) holds SpeexDSP 1.2.1, and the three wishes work on Windows, Linux, macOS and Android:
`openCapture({.echoCancellation = true, .noiseSuppression = true})` gives `appliedProcessing()` = `"speexdsp: echo, noise"`. In a browser
the browser does it, and the option changes nothing. Without a wish the samples are the same as without the option.

The option decides only whether the code is in the program. Each step is turned on and off while the microphone is open, by
`Capture::setProcessing` or its cvar, and leaves the others as they are: the gain keeps its level when noise suppression comes and
goes. A step fades in over one block, two blocks after the call, and fades out over the next block; with all three off the samples pass
unchanged again. With echo cancellation or noise suppression the signal is one block (about 11 ms at 48 kHz) later than without; the
crossfade hides that, and the number of frames stays the same. So at such a switch about 11 ms of sound come twice, or are left out. In a program without the code `setProcessing` with a wish is an error (exit code 3) and the cvars `au.Mic.*` do not exist.

- It works on blocks of 8 to 16 ms (512 frames at 48 kHz) on a thread of its own, never in a callback. `read`, the level, a recording
  and the monitor all get the processed signal, about 30 ms later than without. Less than one block at the end of a capture or a
  recording is lost.
- **Echo** means what this `Audio` plays; sound of other programs is not known and stays. The delay between playing and hearing is
  measured from the two signals, up to 0.6 s, and an echo tail of 0.1 s is covered. After the canceller comes the stage of Speex that
  lowers what is left of the echo (residual echo suppression), so the values below are those of both together; while you speak at the same
  time it can make your voice a little quieter. After a change of the delay (another device) it takes a few
  seconds until the echo is gone again. The canceller hears the played sound as one channel, so less is reached with wide stereo sound. The measured values with computed signals: more than 35 dB lower with one clock, 32, 21 and 14 dB when
  the clocks of the two devices differ by 20, 50 and 100 ppm.
- **Noise** falls by about 13 dB in the pauses (white noise 20 dB below the voice).
- **Gain** brings a voice to about -20 dB (rms), from -40 dB within 5 s (a low and a high voice, noise and a chord came to between -20.2 and -19.0 dB), with at most 30 dB of gain. It is the same for both channels, and
  a loud start does not clip.

All of this was measured with computed signals. With a real microphone, loudspeaker and voice it is **not verified**.

## HRTF for headphones

A build with `-DENG_AUDIO_HRTF=ON` (off by default, on in the Android presets) holds the core of Steam Audio 4.8.1. With `au.Hrtf.Enable 1` a 3D sound goes through a
measured human head and its ears instead of the pan, so that with headphones it can also be behind, above or below the listener.
It is for headphones: with loudspeakers leave it off. The web build has no HRTF.

- The `au.Hrtf.MaxVoices` loudest real 3D voices have it, the others are panned as before. 2D sounds never change.
- Both cvars are live: `au.Hrtf.Enable` can be changed while sounds play. A voice moves to the pan in 10 ms and to HRTF in 18 ms, without a click,
  and goes on where it is. A voice that is paused leaves nothing behind that would be heard at the resume.
- It needs two output channels and a rate of 24000, 44100 or 48000 Hz; otherwise there is one warning in the log and all is panned.
- The first 3D sound after it is turned on takes about 16 ms longer to start (the HRTF is loaded); each voice costs about 0.5 % of the time
  of a block (0.0125 ms of 2.67).
- The sound comes about 1.5 ms later than with the pan, and a voice ends 8 ms after its last sample (384 frames at 48 kHz).
- The head is one person's (subject 124 of the CIPIC database), so the effect is not equally good for everyone. From straight ahead the
  two ears are equal within 0.5 dB for sound with the same energy in each octave; single high tones differ by more, 8 dB at 4 kHz.

All of this was measured with computed signals. How it sounds is **not verified**: nobody has listened with headphones yet.

## Rules

**Threads.** One thread at a time calls the functions of an `Audio`, of its `Capture` and of `SceneAudio`, as with
`eng::Renderer`. The library never calls the host from another thread: everything that happens is an event, collected by `update`
and fetched with `takeEvents`. Call both once per frame; from 4096 waiting events on, new ones are dropped and counted
(`Stats::droppedEvents`).

**Time.** Sound is made in blocks of 128 frames. What was called since the last `update`, `play` or `render` takes effect together
at the start of a block. Changes of volume, pan and pitch ramp over 10 ms; the first values of a voice apply at once. `atClock`
starts a sound at an exact frame of `clock()`. The limiter at the end delays the output by 5 ms (`outputLatencyFrames()`: 240 at
48 kHz); the delay of the device comes on top.

**Suspend and resume.** `suspend` closes the output device, `resume` opens the same choice again (a named device, or the system default as
it is then) and the sound goes on where it was. The caller of `resume` waits for that open: under 1 ms on the silent devices of
miniaudio, not measured on real ones. When the device is gone meanwhile, the next `update` reports `OutputLost` and tries the default.

**COM (Windows).** `Audio::create` makes the thread that calls it part of the multithreaded COM apartment (`CoInitializeEx`) while
the `Audio` lives, unless the thread has chosen an apartment before. A thread that needs `OleInitialize` or a single-threaded apartment, for a window with
drag and drop for example, calls that first.

**Units and axes.** As glTF: metres, seconds, radians, +Y up, right-handed, a listener or node looks along its -Z. Volumes are linear
(0.5 is -6 dB), levels in effects are in dB. Cone angles are full angles.

**Errors.** A `Result` error has exit code 2 for wrong use and files, 3 for devices and permission. An unknown or ended handle gives
`false`, an empty value or no effect. Numbers that are not finite are refused and change nothing.

**Real-time safety.** The device's thread takes no lock, allocates nothing and writes no log. Problems there are counted in `stats()`
and logged by `update`.

## Events

| Event | When | Filled in |
|---|---|---|
| `VoiceEnded` | a voice is over, whatever ended it; once per voice | `voice` |
| `DeviceListChanged` | a device came or went | |
| `OutputChanged` | the output moved to another device | `text` = its name |
| `OutputLost` | the output device is gone; the default is tried next | `text` = its name |
| `StateChanged` | `state()` has another value | |
| `MicPermissionChanged` | `microphonePermission()` has an answer | |
| `CaptureStarted`, `CaptureFailed` | the microphone runs, or it was refused or lost | `capture`; `text` = the reason |

## Cvars

Call `registerCVars()` before `Renderer::create`, else the ini layer reports `au.*` as unknown. An ini that was loaded earlier still
applies.

| Cvar | Default | Range | Effect |
|---|---|---|---|
| `au.Enable` | 1 | 0, 1 | 0: the next `create` opens no device and no microphone; the program runs on, silent. `Output::Offline` is not affected |
| `au.MasterVolume` | 1.0 | 0..4 | live |
| `au.Mute` | 0 | 0, 1 | live; the sounds go on |
| `au.MaxVoices` | 64 | 1..256 | live; most voices that are mixed, at most `AudioDesc::voicePool` |
| `au.Limiter` | 1 | 0, 1 | live; without it there is no delay of 5 ms, and loud sums can clip |
| `au.DopplerFactor` | 1.0 | 0..10 | live |
| `au.SpeedOfSound` | 343 | 1..10000 | live, metres per second |
| `au.DevicePollSeconds` | 1.0 | 0..60 | live; how often the device list is read. 0 = never: then only an unplugged output moves |
| `au.OutputDevice` | empty | device id | live; empty = the system default |
| `au.InputDevice` | empty | device id | the next `openCapture` with an empty `device` |
| `au.SampleRate`, `au.Channels`, `au.BufferMs` | 48000, 2, 20 | 8000..192000; 1, 2, 6, 8; 1..1000 | through `descFromCVars`, the next `create` |
| `au.Stream.BufferMs` | 500 | 50..5000 | the next streamed voice; how far it is decoded ahead |
| `au.Asset.MaxDecodedMB` | 512 | 1..4096 | the next sound in memory; stream longer ones |
| `au.Hrtf.Enable` | 0 | 0, 1 | live; 3D sounds for headphones. Only in a build with `ENG_AUDIO_HRTF` |
| `au.Hrtf.MaxVoices` | 16 | 1..256 | live; most voices with HRTF, the loudest ones. Only in a build with `ENG_AUDIO_HRTF` |
| `au.Mic.EchoCancellation`, `au.Mic.NoiseSuppression`, `au.Mic.AutoGain` | 0 | 0, 1 | live, each one alone. Only in a build with `ENG_AUDIO_VOICE` and in a browser |

## Permission for the microphone

| Platform | State before the first use | What the host must do |
|---|---|---|
| Windows | `Granted`, `Denied`, `Restricted` or `Unknown`. There is no prompt for desktop programs, only the switch "Let desktop apps access your microphone" | nothing; when it is denied, offer the page `ms-settings:privacy-microphone` |
| macOS | `NotAsked`, or `UsageDescriptionMissing`: see below | `NSMicrophoneUsageDescription` in `Info.plist`; with the hardened runtime also the entitlement `com.apple.security.device.audio-input` |
| iOS | `NotAsked`, or `UsageDescriptionMissing` as on macOS | `NSMicrophoneUsageDescription` in `Info.plist` |
| Android | `NotAsked`, or `Denied` when the user refused in an earlier run; without an Activity `Unknown` | an `AndroidContext` in `AudioDesc::nativeContext`, `RECORD_AUDIO` in the manifest, and pass on the answer of the Activity: see below |
| Web | `NotAsked`, `Granted`, `Denied`; a browser that does not tell gives `NotAsked` until `requestMicrophone` has run, then `Granted`, `Denied` or `Unknown`; without https `Unknown` | serve the page by https or from localhost; start sound and ask for the microphone from a click: see "In a browser" |
| Linux | `NotRequired` | nothing |

`openCapture` never shows a prompt: in the state `NotAsked` it is an error that names `requestMicrophone`. A prompt that nobody answers
leaves the state at `NotAsked`.

**macOS.** The system ends a program that asks for the microphone, or opens it, without `NSMicrophoneUsageDescription`. The library looks
for that text first: without it the state is `UsageDescriptionMissing`, `requestMicrophone` asks nobody, and `openCapture` is an error
that names the key. A program without a bundle carries its `Info.plist` in itself, as `audio_lab` does
(`-Wl,-sectcreate,__TEXT,__info_plist,<file>`). When the user takes the permission back, macOS goes on with silence and no error; so while
the microphone is open the library looks at the permission once per second and ends the capture with `CaptureFailed`. A microphone that is
unplugged is `CaptureFailed` too: the library never goes on with another one by itself. The sound follows the default output through
the device list, as on Windows, so it moves within `au.DevicePollSeconds`. It passes in CI on arm64, on the silent
devices of miniaudio. **Not verified,** because no Mac was used: real devices, the prompt (for a program in a terminal it may name the
terminal), and all of Core Audio, which is compiled and linked but has not run. One case to look at: miniaudio says that Core Audio can
report a stop during an interruption, or after sleep and wake. The library takes it for a lost device: the sound opens its output again,
but a capture ends with `DeviceLost`, and the host has to open it once more.

**iOS.** The library sets the category of the app's `AVAudioSession`: `Playback`, and `PlayAndRecord` only while a microphone is
open. The program must not set another one while an `Audio` with a device lives. With `Playback` the sound goes on when the ring switch is
on silent. Other apps are silent meanwhile; `suspend` lets them go on, so call it when the app goes to the background and `resume` when it
comes back, unless the program has the background mode for audio.

- The system chooses the devices. The lists have only the devices in use, none marked as the default, and a microphone only while one is
  open; `setOutputDevice` has no effect on the route. A `CaptureDesc::device` that is not in use gives `NoDevice`. When headphones come
  or go the sound moves at once, with `OutputChanged`. A capture whose microphone changes that way ends with `DeviceLost`.
- With an open microphone, headphones without a wire keep the sound; their own microphone is not used, because the system would lower
  the sound to the quality of a phone call.
- **An interruption** (a phone call, another app): the state is `Suspended`, `clock()` stands still, and a capture ends with
  `CaptureFailed` and `DeviceLost`; its file is closed and complete. `openCapture` gives `DeviceBusy` until it is over. Then the sound goes
  on by itself; the microphone stays closed until the host opens it. The system does not always say that an interruption is over. So the
  library tries again when the app comes to the front, and in `resume()`.

The library is compiled and linked for iPhone, iPad and the simulator (iOS 16.3 or later), and `apps/ios_smoke` starts with it in the
simulator and reads the state of a silent engine. The rules above are tested with a scripted session on the silent devices of miniaudio.
**Not verified,** because no iPhone or iPad was used: the session itself, the prompt, real devices, a real interruption. There is no
echo cancellation or HRTF build for iOS that was tried.

**Android.** An app gives the library its Activity and hands the user's answer back. `apps/android` does all of it.

```cpp
#include <engine/audio/Android.h>
eng::audio::AndroidContext activity{.javaVm = app->activity->vm, .activity = app->activity->clazz};   // of a NativeActivity
desc.nativeContext = &activity;                     // AudioDesc; read in Audio::create only
// called by the Activity's onRequestPermissionsResult through JNI, on any thread:
engAudioPermissionResult(granted);                  // 1 allowed, 0 not allowed, -1 the arrays of the answer are empty
```

```xml
<uses-permission android:name="android.permission.RECORD_AUDIO" />   <!-- only an app that opens the microphone -->
<uses-feature android:name="android.hardware.microphone" android:required="false" />
```

- `requestMicrophone` shows the question of the system. Until the user answers, the state is `NotAsked`, also after an earlier refusal.
  From Android 11 on the system shows the question at most twice; then it answers `Denied` at once, and only its settings change that. Without
  the line in the manifest the answer is `Denied` too. Android ends an app whose permission is taken away while it runs.
- **Devices.** AAudio has no list of devices, so `devices()` has two entries that always stay the same, "Default output (Android)" and "Default
  microphone (Android)". Android chooses the real ones. When headphones come or go the sound moves with them, with `OutputChanged`; a
  capture whose microphone changes that way ends with `DeviceLost`, as on the other systems. Reading the list opens nothing.
- **Leaving the app.** Call `suspend` when the Activity is paused and `resume` when it is back, and close the microphone: Android gives an
  app that is not in front only silence. The library does not know the Activity's life and does nothing by itself. It does not ask for
  the audio focus either, so the sound of other apps goes on beside it.
- **Built in.** The Android presets turn HRTF and voice processing on (`ENG_AUDIO_HRTF`, `ENG_AUDIO_VOICE`); `-D<option>=OFF` leaves one out. Steam
  Audio supports Android on both processors, SpeexDSP is plain C, and the processing of Android itself cannot be relied on: which steps a phone has
  depends on its maker, and the program cannot measure it. The library asks for a microphone signal without such steps (AAudio's default
  preset, "voice recognition"), so nothing is done twice. All four can be switched while the program runs, as on a desktop.

It is compiled for `arm64-v8a` and `x86_64`, API 29 and newer, and needs nothing but the system's `libaaudio.so`.
**Not verified,** because no Android phone was used: a real microphone, loudspeaker and headphones, the time from a call to the sound,
a change of the device, Bluetooth, and a yes to the question of the system.

**Linux.** The library looks for PulseAudio, ALSA and JACK, in this order, when the program runs, so a build needs none of their
packages. It passes in CI without a sound device, on the silent devices of miniaudio. There `audio_lab --list-devices` also ran with
the real ALSA library: without a sound card the engine runs on without output, and the lists are empty. ALSA's own `null` device
("Discard all samples"), which is always there and records silence, is left out. **Not verified:** real devices, PulseAudio and JACK. From the source: when none of the three can be loaded,
`Audio::create` is an error (exit code 3); a desktop with PipeWire is reached through its PulseAudio server.

## Sounds on scene nodes

`SceneAudio` needs no renderer, only a function that gives world matrices. Velocities for the Doppler effect come from the positions
of two updates; call `teleport()` after a jump.

```cpp
#include <engine/audio/SceneAudio.h>

SceneAudio sceneAudio(audio);
auto engineSound = audio.play(*motor, {.loop = true, .spatial = Spatial{}});
if (engineSound) { sceneAudio.attach(*engineSound, scene, nodeOfTheCar, {.refDistance = 2}); }
// once per frame, before audio.update
sceneAudio.listenerFromCamera(camera);
sceneAudio.update(frameSeconds, [&](eng::SceneHandle s, uint32_t node) -> std::optional<eng::Mat4> {
    auto m = renderer.nodeWorldMatrix(s, node);
    return m ? std::optional(*m) : std::nullopt;
});
```

A behaviour graph of the scene (KHR_interactivity, `docs/interactivity.md`) starts sounds through its custom events:

```cpp
for (const eng::GraphEvent& e : renderer.takeGraphEvents(scene)) {
    if (e.id == "door/open") {                             // a name of your scene
        if (auto voice = audio.play(*doorSound, {.spatial = Spatial{}})) {
            sceneAudio.attach(*voice, scene, doorNode);
        }
    }
}
```

**In the viewer.** The CVars panel of `apps/viewer` has the tab Audio in an interactive run (one without `--frames` and
`--screenshot`): the output device, volume, mute, the levels of the buses, a sound file on a node of a glTF scene, and Record. The
library starts when the tab is opened for the first time, or at once with `--audio`; without a usable sound system the tab shows the
reason and the viewer goes on. The microphone opens only by a click on Record. While it is open a red mark is in the window, whichever
tab is shown; Stop, a failure, a switch of the backend, a minimised window and the end of the viewer close it, and the recording is
then a whole file. The sound goes on while the window is minimised. Recordings go to
`Saved/Recordings/<yyyymmdd-hhmmss>.wav` under the working directory. Four boxes, HRTF, echo, noise and gain, are the cvars
`au.Hrtf.Enable` and `au.Mic.*`; they work at any time, also during a recording. A box is grey when the program was built without its code,
and says so when the mouse is over it. A viewer that was built with `ENG_AUDIO=OFF` has neither the tab
nor the option.

**glTF.** No audio extension of glTF is read. `KHR_audio_graph` is still a proposal and `KHR_audio_emitter` only an open pull request;
both wait until one is ratified. Sounds are attached by the host, as above.

## In a browser

The web build (`docs/web.md`) has the same interface. The library brings its JavaScript with it: a program that links `engine::audio`
gets it at link time, there is no second file to serve. The sound goes through an AudioWorklet; there are no threads, no shared memory
and no special HTTP headers.

- **Gesture.** A browser plays nothing before the user has clicked or pressed a key. Until then `state()` is `Blocked` and the clock
  stands. The first click or key press on the page starts the sound by itself, or call `resume()` from a handler of your own; then
  `StateChanged` comes.
- **https.** Without https (or localhost) a browser has neither AudioWorklet nor microphone: `NoDevice`, and `openCapture` ends with
  `CaptureFailure::NotSecureContext`. A Content-Security-Policy must allow `blob:` in `script-src`, else the state is `NoDevice` too.
- **Calls that wait.** While an export of your program is suspended (JSPI), nothing else may enter it. Wrap each call that you await:
  `await Module.engAudioCall(() => Module._frame())`. The library then gives the sound its data right after the call. So a call that
  waits longer than the queue is a gap in the sound, counted in `Stats::underruns`; so is a page that is busy for that long.
- **Delay.** The queue holds 100 ms; a larger `bufferMs` raises it, up to 1 s.
- **Devices.** A browser gives no names before the microphone was allowed, and no default device in the list; it moves the sound to
  another device by itself. Firefox 162 cannot choose the output: `setOutputDevice` with an id is an error (exit code 3).
- **Processing.** What the browser does to the microphone (`echo`, `noise`, `gain`) is in `Capture::appliedProcessing()`, as the browser
  reports it. `setProcessing` and the cvars use `applyConstraints` on the open microphone; when the browser refuses or does not do it, the
  text stays as it was.
- **Recording** goes to the memory file system of the program; read it with `FS.readFile` and offer it as a download. It is lost with
  the page.
- **Hidden tabs.** Browsers do not call `requestAnimationFrame` in a hidden tab. Without `update` no stream is decoded, so a streamed
  sound falls silent; sounds in memory go on.
- **Your own graph.** `Module.engAudioSink = (context) => node` sends the sound to that node instead of the speakers.

Tested in Firefox 162 on Windows, with its fake microphone and without speakers. That microphone never reports any processing, so the change
of it was tested with a stand-in for the answer of the browser. **Not verified:** real processing in a browser, other browsers, phones, real
devices (M9), hidden tabs.

## Limits

- Formats: WAV (8, 16, 24, 32-bit and float), FLAC, MP3, Ogg Vorbis (no floor 0, no chained files), Ogg Opus. The content decides, not
  the file name.
- A streamed sound is decoded while it plays, but Ogg Vorbis keeps the whole encoded file in memory (up to 2 GB, one copy for all its
  voices).
- 1, 2, 6 or 8 output channels in the order FL FR FC LFE BL BR SL SR (6: FL FR FC LFE SL SR). 3D sound pans between the speakers;
  without HRTF (above) headphones do not tell front from back.
- At most 32 buses beside the master, 8 effects per bus. The kind of an effect cannot change.
- When all `virtualVoices` are in use, a new voice needs a higher priority than one that plays; that one ends.
- A filter and a delay work on each channel alone. A compressor and the limiter have one gain for all channels, taken from the loudest
  one, so the stereo image does not move. The reverb is one room: a sound on the left is heard on every channel except the LFE channel.
- When the ceiling of a limiter is lowered while it runs, the output may stay above the new ceiling for up to 240 frames (at 48 kHz)
  while the ceiling ramps down.
- `Stats::streamStarved` counts blocks in which a stream had too little data; a larger `au.Stream.BufferMs` helps.
- Without `update` for a long time, events and the ranking of the voices wait; the sound itself goes on.

## Tests and `audio_lab`

No automated test plays a sound or opens a microphone: the test programs hold no hardware backend. A program that does hold one
refuses devices while the environment variable `ENG_AUDIO_NO_HARDWARE=1` is set (`Error` with exit code 3); set it for programs under
test in your own CI too. For repeatable output use `Output::Offline` and `render`.

`audio_lab` (target `audio_lab`) tries the library with real devices. Without an option it prints its help and opens nothing.

```
audio_lab --list-devices
audio_lab --play <file> [--loop] [--3d-orbit] [--seconds <s>] [--device <id>]
audio_lab --tone <hz> [--seconds <s>]              -20 dB
audio_lab --render <file> --out <wav>              offline, no device
audio_lab --mic-status | --mic-request             opens no microphone
audio_lab --record <wav> | --level | --monitor     [--seconds <s>] [--device <id>]
  --hrtf                    with --play --3d-orbit
  --echo --noise --gain     with --record, --level, --monitor
  --switch <s>              turns the chosen steps off and on again every <s> seconds and prints each change
```

A program without the code of a step refuses its option (exit code 2) before it opens anything.

Exit codes: 0, 2 = wrong use or a file, 3 = device or permission. The three modes that use the microphone print `microphone: OPEN` and
`microphone: CLOSED`; the first line comes only when the microphone runs. No mode overwrites a file.

### Checks by hand

Lower the volume first. Recordings stay on this computer, in `Saved/Recordings/` (not in git), and can be deleted afterwards.

| # | Action | Expected |
|---|---|---|
| M1 | `--list-devices` | your outputs and microphones, one default each; the Windows microphone sign does not appear |
| M2 | `--tone 440 --seconds 3` | a clean quiet tone, no click at start and end |
| M3 | `--play <your file> --3d-orbit` | the sound circles around you |
| M4 | unplug the headphones during M3, plug them in again; then choose another output in the Windows sound settings; then let the computer sleep and wake while it plays, and unplug again | the sound moves to the other device each time, after about 1 s at most; no crash. Sleep and wake while playing, then unplug: no hang |
| M5 | `--record Saved/Recordings/test.wav --seconds 5`, then `--play` it | your voice, right speed; the Windows sign is on only during these 5 s |
| M6 | `--level`, speak | the meter follows |
| M7 | Windows Settings, Privacy, Microphone: turn "Let desktop apps access your microphone" off; `--mic-status`, then `--record` | a refusal with the settings hint, exit 3. If the file is silent instead, note it |
| M8 | with headphones: `--monitor` for 10 s | you hear yourself with a short delay, no crackling |
| M9 | web page: build `audio_page` (`docs/web.md`), `node tests/web/audio/serve.mjs`, open the address, click, allow, record; reload and refuse | sound only after the click; a clear text after the refusal |
| M10 | optional: Bluetooth headset during M5 | the recording works; the sound quality of the headset may drop (normal for Bluetooth) |
| M11 | `viewer --backend vulkan <a .gltf file>`, tab Audio: play a file on a node, orbit, choose another output; Record, look at another tab, Stop; Record again and minimise the window | the sound comes from the node's side; the red mark is there from the click on Record until Stop, also over the other tab; the file plays. Minimised: the Windows sign goes off, the sound goes on, the second file plays too |
| M12 | HRTF, with headphones on (not loudspeakers): `--play <your file> --loop --3d-orbit --hrtf --switch 5 --seconds 60`. Music or speech is best. The sound walks around your head, once in 8 seconds, and every 5 seconds the window prints `HRTF: off` or `HRTF: on` | With `on` the sound seems to be outside your head, and you can tell front from back; with `off` it only moves between the left and the right ear. The sound goes on at each change: no click, no gap, no start from the beginning. Write down whether you hear front and back apart |
| M13 | Noise suppression: switch on something that hums, a fan for example. `--record Saved/Recordings/noise.wav --seconds 20 --noise --switch 5`. Count aloud slowly, with pauses, for the whole time. Every 5 seconds the window prints `microphone processing: none` or `microphone processing: speexdsp: noise`. Then listen: `--play Saved/Recordings/noise.wav` | Seconds 0 to 5 and 10 to 15 are with noise suppression: in the pauses the fan is clearly quieter. In the other parts it is as loud as in the room. Your voice sounds the same everywhere, no number is missing, and there is no click at the changes. The window says `0 frames lost` |
