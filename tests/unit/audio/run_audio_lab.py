#!/usr/bin/env python3
"""The tests of apps/audio_lab (plan F17 Task 8).

usage: run_audio_lab.py --exe <program> --case <name> [--has hrtf] [--has voice]

Nothing here may play a sound or open a microphone. There are two programs from one source:
  audio_lab       the real one, with the hardware backends. It is run only in its offline, help and list modes, and always with
                  ENG_AUDIO_NO_HARDWARE=1, which this script sets itself.
  audio_lab_test  linked with engine_audio_test: it holds no hardware backend, only the silent null device of miniaudio. The
                  cases that need a device run with it, and this script refuses to run them with another program.
On macOS (plan F17 Task 12) audio_lab_test has no usage description for the microphone, so it cannot make the system ask for the
permission. A third program does have one, audio_lab_plist_test: audio_lab_test with the Info.plist of audio_lab. This script
asks it for the state of the permission only, which shows no prompt.
--has: the program was built with ENG_AUDIO_HRTF, ENG_AUDIO_VOICE. Without it the options of that code must be refused.
Exit code: 0 = passed, 1 = failed.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

ASSETS = Path(__file__).resolve().parents[2] / "assets" / "f17"
TONE = ASSETS / "tone.wav"  # 24000 frames, 48000 Hz, stereo
BLOCKED = "audio: hardware is blocked by ENG_AUDIO_NO_HARDWARE"
OPEN, CLOSED = "microphone: OPEN", "microphone: CLOSED"
NO_USAGE = "usage description missing"
HANG_SECONDS = 300  # catches a hang only: the machine may be busy


class Lab:
    def __init__(self, exe: Path, has: list[str]):
        self.exe = exe
        self.has = has

    def run(self, *args: object, blocked: bool = True) -> tuple[int, str]:
        env = dict(os.environ, ENG_AUDIO_NO_HARDWARE="1")
        if not blocked:
            allowed = self.exe.stem == "audio_lab_test" or (self.exe.stem == "audio_lab_plist_test" and args == ("--mic-status",))
            assert allowed, "only the program without a hardware backend may open a device"
            del env["ENG_AUDIO_NO_HARDWARE"]
        done = subprocess.run([str(self.exe), *map(str, args)], env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, timeout=HANG_SECONDS)
        text = done.stdout.decode("utf-8").replace("\r\n", "\n")
        print(f"$ {self.exe.name} {' '.join(map(str, args))}\n{text}exit {done.returncode}", flush=True)
        return done.returncode, text


def check(condition: bool, what: str) -> None:
    if not condition:
        raise AssertionError(what)


def wav_shape(path: Path) -> tuple[int, int, int, int]:  # frames, channels, rate, peak
    with wave.open(str(path), "rb") as w:
        data = w.readframes(w.getnframes())
        check(w.getsampwidth() == 2, "16-bit samples")
        peak = max((abs(int.from_bytes(data[i:i + 2], "little", signed=True)) for i in range(0, len(data), 2)), default=0)
        return w.getnframes(), w.getnchannels(), w.getframerate(), peak


# ------------------------------------------------------------------------------------- without any device

def render(lab: Lab, out: Path) -> None:
    code, _ = lab.run("--render", TONE, "--out", out / "tone çıktı.wav")
    check(code == 0, "exit 0")
    frames, channels, rate, peak = wav_shape(out / "tone çıktı.wav")
    check((frames, channels, rate) == (24000, 2, 48000), f"the length of the sound, not {frames} frames, {channels}, {rate}")
    check(12000 < peak < 32768, f"the tone is in the file, peak {peak}")
    code, text = lab.run("--render", TONE, "--out", out / "tone çıktı.wav")
    check(code == 2 and "exists" in text, "an existing file stays")
    code, text = lab.run("--render", out / "none.wav", "--out", out / "x.wav")
    check(code == 2 and not (out / "x.wav").exists(), "no sound, no file")
    for name in ("tone.flac", "tone.ogg", "tone.mp3"):  # a file whose length the decoder may not know exactly
        code, _ = lab.run("--render", ASSETS / name, "--out", out / f"{name}.wav")
        check(code == 0 and wav_shape(out / f"{name}.wav")[0] > 20000, name)


def no_option(lab: Lab, _: Path) -> None:
    code, text = lab.run()
    check(code == 0, "exit 0")
    check("--list-devices" in text and "--record" in text, "the help")
    check(OPEN not in text, "no microphone")
    code, help_text = lab.run("--help")
    check(code == 0 and help_text == text, "--help gives the same")


def usage(lab: Lab, _: Path) -> None:
    assert lab.exe.stem == "audio_lab_test"
    for args in (["--nonsense"], ["--play"], ["--tone", "440x"], ["--tone", "440", "--seconds", "0"], ["--loop"],
                 ["--tone", "440", "--level"], ["--render", TONE], ["--tone", "nan"], ["--record", "a.wav", "--loop"],
                 ["--level", "--hrtf"], ["--play", TONE, "--noise"], ["--play", TONE, "--hrtf"], ["--level", "--switch", "1"],
                 ["--play", TONE, "--3d-orbit", "--switch", "1"], ["--record", "a.wav", "--noise", "--switch", "0"],
                 ["--mic-status", "--device", "x"], ["--level", "--seconds", "1", "--seconds", "2"]):
        code, text = lab.run(*args)
        check(code == 2 and text.startswith("audio_lab: "), f"{args}: exit 2 and a line that says why")
        check(OPEN not in text and BLOCKED not in text, f"{args}: nothing is opened")


def list_blocked(lab: Lab, _: Path) -> None:
    code, text = lab.run("--list-devices")
    check(code == 3 and BLOCKED in text, "exit 3 and the text of the block")


# --------------------------------------------------------------------- audio_lab_test: no hardware backend

def play_blocked(lab: Lab, out: Path) -> None:
    assert lab.exe.stem == "audio_lab_test"
    for args in (["--play", TONE], ["--tone", "440", "--seconds", "1"], ["--record", out / "a.wav"], ["--monitor"], ["--level"],
                 ["--mic-status"], ["--mic-request"]):
        code, text = lab.run(*args)
        check(code == 3 and BLOCKED in text, f"{args[0]}: exit 3 and the text of the block")
        check(OPEN not in text and not (out / "a.wav").exists(), f"{args[0]}: no microphone, no file")


def null_play(lab: Lab, _: Path) -> None:
    code, text = lab.run("--list-devices", blocked=False)
    check(code == 0 and "null:" in text, "the null device is listed")
    device = next(word for word in text.split() if word.startswith("null:"))
    for args in (["--play", TONE], ["--play", TONE, "--3d-orbit"], ["--play", TONE, "--loop", "--seconds", "0.7"],
                 ["--tone", "440", "--seconds", "0.3"], ["--tone", "440.5", "--seconds", "0.2", "--device", device]):
        code, text = lab.run(*args, blocked=False)
        check(code == 0 and OPEN not in text, f"{args}: exit 0 without a microphone")
    code, text = lab.run("--play", TONE, "--3d-orbit", "--loop", "--seconds", "1", "--hrtf", "--switch", "0.3", blocked=False)
    if "hrtf" in lab.has:
        turns = [line for line in text.splitlines() if line.startswith("HRTF: ")]
        check(code == 0 and turns == ["HRTF: on", "HRTF: off", "HRTF: on", "HRTF: off"], f"on and off in turns: {turns}")
    else:
        check(code == 2 and "built without ENG_AUDIO_HRTF" in text and "playing" not in text, "a clear refusal")
    code, text = lab.run("--tone", "440", "--device", "null:77", blocked=False)
    check(code == 2, "an unknown device is an error")


def null_microphone(lab: Lab, out: Path) -> None:
    code, status = lab.run("--mic-status", blocked=False)
    check(code == 0 and "microphone permission: " in status and OPEN not in status, "the state opens nothing")
    missing = NO_USAGE in status
    check(missing == (sys.platform == "darwin"), "this program has no Info.plist, which matters on macOS only")
    refused = missing or "permission: denied" in status or "permission: restricted" in status  # a setting of this PC
    hint = "NSMicrophoneUsageDescription" if missing else "ms-settings:privacy-microphone"
    code, text = lab.run("--mic-request", blocked=False)
    check(code == (3 if refused else 0) and OPEN not in text, "the request opens nothing")

    target = out / "new folder" / "kayıt.wav"
    for args in (["--record", target, "--seconds", "0.5"], ["--level", "--seconds", "0.3"], ["--monitor", "--seconds", "0.3"]):
        code, text = lab.run(*args, blocked=False)
        if refused:
            check(code == 3 and OPEN not in text and hint in text and not target.exists(), f"{args[0]}: refused")
            continue
        check(code == 0, f"{args[0]}: exit 0")
        check(text.count(OPEN) == 1 and text.count(CLOSED) == 1 and text.index(OPEN) < text.index(CLOSED),
              f"{args[0]}: opened and closed once")
    if not refused:
        check(wav_shape(target) == (24000, 1, 48000, 0), "exactly 0.5 s of silence")
        code, text = lab.run("--record", target, "--seconds", "0.1", blocked=False)
        check(code == 2 and OPEN not in text, "an existing file: refused before the microphone opens")
    if not refused:
        target = out / "switched.wav"
        code, text = lab.run("--record", target, "--seconds", "1", "--noise", "--switch", "0.3", blocked=False)
        if "voice" in lab.has:
            turns = [line.removeprefix("microphone processing: ") for line in text.splitlines() if "microphone processing" in line]
            check(code == 0 and turns[:3] == ["speexdsp: noise", "none", "speexdsp: noise"], f"on and off in turns: {turns}")
            check(wav_shape(target) == (48000, 1, 48000, 0) and "0 frames lost" in text, "exactly 1 s, no gap")
        else:
            check(code == 2 and "built without ENG_AUDIO_VOICE" in text and OPEN not in text and not target.exists(), "a clear refusal")
    code, text = lab.run("--level", "--device", "null:77", blocked=False)
    check(code == 2 and OPEN not in text, "an unknown microphone is an error")


# --------------------------------------------------------------------------------------------- macOS only

def usage_string(lab: Lab, out: Path) -> None:  # reads the real program, does not run it
    plist = out / "Info.plist"
    subprocess.run(["xcrun", "segedit", str(lab.exe), "-extract", "__TEXT", "__info_plist", str(plist)], check=True)
    subprocess.run(["plutil", "-lint", str(plist)], check=True)
    text = subprocess.run(["plutil", "-extract", "NSMicrophoneUsageDescription", "raw", str(plist)], check=True,
                          stdout=subprocess.PIPE).stdout.decode("utf-8").strip()
    print(f"usage description of {lab.exe.name}: {text}")
    check(len(text) > 10, "a sentence for the user")


def mic_status_with_usage(lab: Lab, _: Path) -> None:  # the system finds the Info.plist in a program without a bundle
    assert lab.exe.stem == "audio_lab_plist_test"
    code, text = lab.run("--mic-status", blocked=False)
    check(code == 0 and "microphone permission: " in text and NO_USAGE not in text and OPEN not in text, "the state of the system")


CASES = {f.__name__: f for f in (render, no_option, usage, list_blocked, play_blocked, null_play, null_microphone, usage_string,
                                 mic_status_with_usage)}


def main() -> int:
    ap = argparse.ArgumentParser(allow_abbrev=False)
    ap.add_argument("--exe", type=Path, required=True)
    ap.add_argument("--case", choices=CASES, required=True)
    ap.add_argument("--has", choices=["hrtf", "voice"], action="append", default=[])
    args = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    with tempfile.TemporaryDirectory() as directory:
        try:
            CASES[args.case](Lab(args.exe, args.has), Path(directory))
        except AssertionError as e:
            print(f"FAILED {args.case}: {e}")
            return 1
    print(f"passed {args.case}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
