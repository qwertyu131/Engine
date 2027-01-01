# Changelog of the audio interface

The public headers of the audio library (`engine/audio/include/engine/audio/*.h`, target `engine::audio`) have a version of their own,
`<engine/audio/Version.h>`, apart from the renderer facade (`docs/facade-changelog.md`). Every version has an entry `## <x.y.z>`
here, the newest first.

The rule is that of the facade: MAJOR when a declaration was removed or changed, MINOR when declarations were only added, PATCH when no
declaration differs. Before 1.0.0 a MINOR step may also change or remove a declaration. The interface becomes 1.0.0 with the final gate
of plan F17 (Task 18).

To change a header: edit it, raise `Version.h`, add the entry here, change the version in `docs/audio.md`, then run

```
python scripts/facade_api.py --update --headers engine/audio/include --snapshot docs/audio-api.txt
```

which refuses a version that is too low. `tests/unit/scripts/test_facade_api.py` fails until all of them agree.

## 0.12.0 (plan F17 Task 14): Android

A new header, `<engine/audio/Android.h>`, for apps on Android: `struct AndroidContext`, which `AudioDesc::nativeContext` points to there, and the function
`engAudioPermissionResult(int)`, which takes the answer of the Activity. Nothing else changed.

## 0.11.0 (plan F17 Task 16b): switches while the microphone is open

`struct MicProcessing` and `Capture::setProcessing(const MicProcessing&)` turn echo cancellation, noise suppression and automatic gain
on and off without closing the microphone. `Capture::appliedProcessing()` can therefore change while a capture runs. The cvars
`au.Mic.EchoCancellation`, `au.Mic.NoiseSuppression` and `au.Mic.AutoGain` do the same. Nothing was removed.

With plan F17 Task 12 the library is built for iOS too, without a change of its interface: `DeviceState::Suspended` also stands for an
interruption, and `MicPermission::UsageDescriptionMissing` comes there as on macOS.

## 0.10.0 (plan F17 Task 12): macOS

`MicPermission::UsageDescriptionMissing`: the program has no `NSMicrophoneUsageDescription` in its `Info.plist`, so it can neither ask
for the microphone nor open it. Only macOS gives it. `openCapture` then refuses with the text of
`CaptureFailure::UsageDescriptionMissing`. A `switch` over `MicPermission` needs the new case.

## 0.9.0 (plan F17): the first version

`Audio` (devices, sounds, voices, buses, effects, offline rendering), `Capture` (microphone, recording, level, monitoring),
`SceneAudio` (sounds on scene nodes), and the cvars `au.*`. Windows only so far.
