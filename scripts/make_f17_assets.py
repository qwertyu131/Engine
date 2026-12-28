"""F17 sound fixtures (plan F17 Task 3) under tests/assets/f17/. Every signal is computed; no recording, no file from elsewhere.

Usage:
    python scripts/make_f17_assets.py                   # (re)writes the WAV and FLAC files
    python scripts/make_f17_assets.py --check           # exit 1 if a committed file differs from what this writes, or an
                                                        # encoded file from its hash in ENCODED
    python scripts/make_f17_assets.py --encode <dll>    # writes the MP3, Vorbis and Opus files with a libsndfile DLL

Layout:
    values_{u8,s16,s24,s32,f32}.wav  mono, 48000 Hz, the four frames -1, -0.5, 0, 0.5, exact in each format
    tone.wav    stereo, 16 bit, 48000 Hz, 0.5 s: left 440 Hz with peak 0.5, right 660 Hz with peak 0.25
    tone.flac   the same samples: verbatim subframes, blocks of 4096 frames, no seek table
    tone.mp3    mono, 440 Hz with peak 0.5, 44100 Hz, 0.5 s
    tone.ogg    the same signal, Vorbis
    tone.opus   the same signal at 48000 Hz, Ogg Opus

The encoded files were made once (2026-12-27) with libsndfile 1.2.2, which holds LAME, libvorbis and libopus: the file
libsndfile_x64.dll of the Python package soundfile (SHA-256 22518c16f9d13eda5ae5adf999c4740d7d16cc2d6b178b36dd4ac2f759a38559):
    python scripts/make_f17_assets.py --encode libsndfile_x64.dll
The library only writes files; it opens no sound device. An Ogg stream has a random serial number, so a second run gives other
bytes: --encode prints the new hashes for ENCODED.
Stdlib only.
"""
from __future__ import annotations

import argparse
import ctypes
import hashlib
import math
import struct
import sys
from array import array
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "tests" / "assets" / "f17"

VALUES = (-1.0, -0.5, 0.0, 0.5)
SECONDS = 0.5
# name: (sample rate, SHA-256 of the committed file)
ENCODED = {
    "tone.mp3": (44100, "7e144bf18282907e1b8aabe2cecf67c5be372e060d2d8c527227042702bda8b3"),
    "tone.ogg": (44100, "793d1087258951f917d6a1eccb8d945daae6bd57691dd29afffc16e049a49785"),
    "tone.opus": (48000, "145ecbfe9eadc17e552f892921ffc8423d70c5b52566df662fe1f77c475670d2"),
}
SNDFILE_FORMAT = {"tone.mp3": 0x230082, "tone.ogg": 0x200060, "tone.opus": 0x200064}  # container | codec, sndfile.h


def sine(hz: float, peak: float, rate: int) -> list[float]:
    return [peak * math.sin(2 * math.pi * hz * i / rate) for i in range(round(SECONDS * rate))]


def tone() -> list[int]:
    """The interleaved 16-bit samples of tone.wav and tone.flac."""
    left, right = sine(440, 0.5, 48000), sine(660, 0.25, 48000)
    return [round(v * 32768) for pair in zip(left, right) for v in pair]


# --- WAV

def wav(tag: int, bits: int, channels: int, rate: int, data: bytes) -> bytes:
    align = channels * bits // 8
    fmt = struct.pack("<HHIIHH", tag, channels, rate, rate * align, align, bits)
    pad = b"\0" * (len(data) & 1)
    body = b"WAVEfmt " + struct.pack("<I", len(fmt)) + fmt + b"data" + struct.pack("<I", len(data)) + data + pad
    return b"RIFF" + struct.pack("<I", len(body)) + body


def values(bits: int) -> bytes:
    if bits == 8:
        return bytes(round(v * 128) + 128 for v in VALUES)
    return b"".join(round(v * 2 ** (bits - 1)).to_bytes(bits // 8, "little", signed=True) for v in VALUES)


# --- FLAC (RFC 9639)

def crc(data: bytes, bits: int, polynomial: int) -> int:
    value, top, mask = 0, 1 << (bits - 1), (1 << bits) - 1
    for byte in data:
        value ^= byte << (bits - 8)
        for _ in range(8):
            value = (value << 1 ^ polynomial if value & top else value << 1) & mask
    return value


def flac(samples: list[int], channels: int, rate: int, block: int = 4096) -> bytes:
    """16 bit, 48000 Hz only (the codes in the frame header). Each subframe holds the samples as they are."""
    assert rate == 48000 and block == 4096
    frames = len(samples) // channels
    md5 = hashlib.md5(struct.pack(f"<{len(samples)}h", *samples)).digest()
    info = struct.pack(">HH", block, block) + bytes(6) + \
        (rate << 44 | (channels - 1) << 41 | 15 << 36 | frames).to_bytes(8, "big") + md5
    out = b"fLaC" + bytes([0x80]) + len(info).to_bytes(3, "big") + info
    for number, start in enumerate(range(0, frames, block)):
        count = min(block, frames - start)
        assert number < 128  # one byte of the UTF-8 like coding
        size, extra = (0xC, b"") if count == block else (0x7, struct.pack(">H", count - 1))
        head = bytes([0xFF, 0xF8, size << 4 | 0xA, (channels - 1) << 4 | 0x4 << 1, number]) + extra
        frame = head + bytes([crc(head, 8, 0x07)])
        for c in range(channels):
            one = samples[start * channels + c:(start + count) * channels:channels]
            frame += b"\x02" + struct.pack(f">{count}h", *one)
        out += frame + struct.pack(">H", crc(frame, 16, 0x8005))
    return out


def fixtures() -> dict[str, bytes]:
    samples = tone()
    out = {f"values_{'u' if bits == 8 else 's'}{bits}.wav": wav(1, bits, 1, 48000, values(bits)) for bits in (8, 16, 24, 32)}
    out["values_f32.wav"] = wav(3, 32, 1, 48000, struct.pack("<4f", *VALUES))
    out["tone.wav"] = wav(1, 16, 2, 48000, struct.pack(f"<{len(samples)}h", *samples))
    out["tone.flac"] = flac(samples, 2, 48000)
    return out


# --- MP3, Vorbis, Opus

class SfInfo(ctypes.Structure):
    _fields_ = [("frames", ctypes.c_int64), ("samplerate", ctypes.c_int), ("channels", ctypes.c_int), ("format", ctypes.c_int),
                ("sections", ctypes.c_int), ("seekable", ctypes.c_int)]


def encode(dll: str) -> None:
    lib = ctypes.CDLL(str(Path(dll).resolve()))
    lib.sf_version_string.restype = ctypes.c_char_p
    lib.sf_open.restype = ctypes.c_void_p
    lib.sf_open.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.POINTER(SfInfo)]
    lib.sf_writef_float.restype = ctypes.c_int64
    lib.sf_writef_float.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_float), ctypes.c_int64]
    lib.sf_close.argtypes = [ctypes.c_void_p]
    print(lib.sf_version_string().decode())
    OUT.mkdir(parents=True, exist_ok=True)
    for name, (rate, _) in ENCODED.items():
        signal = array("f", sine(440, 0.5, rate))
        info = SfInfo(samplerate=rate, channels=1, format=SNDFILE_FORMAT[name])
        file = lib.sf_open(str(OUT / name).encode("utf-8"), 0x20, ctypes.byref(info))  # SFM_WRITE
        if not file:
            raise SystemExit(f"{name}: this library cannot write it")
        buffer = (ctypes.c_float * len(signal)).from_buffer(signal)
        written = lib.sf_writef_float(file, buffer, len(signal))
        lib.sf_close(file)
        if written != len(signal):
            raise SystemExit(f"{name}: {written} of {len(signal)} frames written")
        print(name, hashlib.sha256((OUT / name).read_bytes()).hexdigest())


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="F17 sound fixtures")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--encode", metavar="DLL")
    args = ap.parse_args(argv)
    if args.encode:
        encode(args.encode)
        return 0
    wanted = fixtures()
    if not args.check:
        OUT.mkdir(parents=True, exist_ok=True)
        for name, data in wanted.items():
            (OUT / name).write_bytes(data)
        print(f"{len(wanted)} files written to {OUT.relative_to(REPO).as_posix()}")
        return 0
    found = {f.name: f.read_bytes() for f in OUT.iterdir()} if OUT.is_dir() else {}
    bad = [f"{name}: differs or is missing" for name, data in wanted.items() if found.get(name) != data]
    bad += [f"{name}: not the file of ENCODED" for name, (_, digest) in ENCODED.items()
            if hashlib.sha256(found.get(name, b"")).hexdigest() != digest]
    bad += [f"{name}: not made by this script" for name in sorted(found.keys() - wanted.keys() - ENCODED.keys())]
    for line in bad:
        print(line, file=sys.stderr)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
