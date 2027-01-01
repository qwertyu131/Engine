#!/usr/bin/env python3
"""Packs the Android app (plan F11 Task 7) with the tools of the Android SDK and a JDK: no Gradle, nothing is downloaded.

    python3 scripts/build_apk.py --lib arm64-v8a=<libeng_viewer.so> [--lib x86_64=<...>]... --shaders <dir> --model <file.glb>
        --deps <build dir>/_deps --ndk <NDK> --sdk <ANDROID_HOME> --work <dir> --out engine-viewer.apk [--debuggable]

--lib         a library for one ABI; any number of them. Its debug information is left out. An ABI can have more than one
              library (CI adds the Vulkan validation layer to its own APK this way)
--shaders     the directory with the shader packs of Vulkan and OpenGL ES (spirv, glsl-es300, glsl-es320)
--model       what the app shows; the LICENSE.md next to it or one directory above goes into the APK too
--deps        the sources of the linked libraries, for their licence texts (cmake/licenses.json)
--work        a directory for this script's files; the signing key in it is used again by the next run
--debuggable  a debugger and the system's debug settings may attach

The APK is signed with a key that is made in --work: good for installing it by hand (adb install), not for a store.
A library whose segments are not aligned to 16 KB is refused: Android 15 devices with 16 KB pages cannot load it.
Exit code: 0 ok, 1 a tool failed or an input is not right, 2 usage.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
MACHINES = {"arm64-v8a": 183, "x86_64": 62}  # e_machine
MIN_SDK, TARGET_SDK = 29, 35  # decision D3
PAGE = 16384
NOT_ON_ANDROID = {"d3d12-memory-allocator"}  # linked on Windows only


class ApkError(Exception):
    pass


def check_library(path, abi):
    """A 64-bit library for this ABI with segments for 16 KB pages."""
    data = Path(path).read_bytes()
    if data[:6] != b"\x7fELF\x02\x01":
        raise ApkError(f"{path}: not a 64-bit little-endian ELF file")
    machine, = struct.unpack_from("<H", data, 18)
    if machine != MACHINES[abi]:
        raise ApkError(f"{path}: machine {machine}, not {abi}")
    offset, = struct.unpack_from("<Q", data, 32)
    size, count = struct.unpack_from("<HH", data, 54)
    for i in range(count):
        kind, = struct.unpack_from("<I", data, offset + i * size)
        align, = struct.unpack_from("<Q", data, offset + i * size + 48)
        if kind == 1 and align % PAGE:
            raise ApkError(f"{path}: a segment is aligned to {align} bytes, not to 16 KB")


def engine_version(header=REPO / "include" / "engine" / "Version.h"):
    text = header.read_text(encoding="utf-8")
    return tuple(int(re.search(rf"ENG_VERSION_{n} (\d+)", text)[1]) for n in ("MAJOR", "MINOR", "PATCH"))


def notices(deps, ndk, licences=REPO / "cmake" / "licenses.json"):
    """{file name: text} for every library that is linked into the app."""
    out = {}
    for d in json.loads(licences.read_text(encoding="utf-8"))["dependencies"]:
        if d["use"] != "linked" or d["name"] in NOT_ON_ANDROID:
            continue
        parts = [d["title"]]
        for f in d["files"]:
            path = (deps if f["root"] == "deps" else REPO) / f["path"]
            if not path.is_file():
                raise ApkError(f"{d['name']}: no licence text {path}")
            text = path.read_text(encoding="utf-8", errors="replace")
            if "from" in f:
                begin = text.find(f["from"])
                end = text.find(f["to"], begin)
                if begin < 0 or end < 0:
                    raise ApkError(f"{d['name']}: the licence is not where cmake/licenses.json says ({path})")
                text = text[begin:end + len(f["to"])]
            parts.append(text)
        out[f"{d['name']}.txt"] = "\n\n".join(parts)
    glue = (ndk / "sources/android/native_app_glue/android_native_app_glue.h").read_text(encoding="utf-8")
    out["android-native-app-glue.txt"] = glue[:glue.index("*/") + 2]
    return out


def stage_assets(assets, shaders, model, texts):
    """Fills the assets directory and writes files.txt, the list of what the app copies to its storage: a line that names the
    content, then one path per line."""
    files = {f"models/{model.name}": model}
    for target in ("spirv", "glsl-es300", "glsl-es320"):
        pack = shaders / f"{target}.shaderpack"
        if not pack.is_file():
            raise ApkError(f"no {pack}")
        files[f"shaders/{pack.name}"] = pack
    for f in sorted((REPO / "Config").rglob("*.ini")):
        rel = f.relative_to(REPO).as_posix()
        if not rel.startswith("Config/Windows/"):
            files[rel] = f
    digest = hashlib.sha256()
    for name in sorted(files):
        target = assets / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(files[name], target)
        digest.update(name.encode() + b"\0" + hashlib.sha256(target.read_bytes()).digest())
    (assets / "files.txt").write_text("\n".join([digest.hexdigest(), *sorted(files)]) + "\n", encoding="utf-8", newline="\n")
    texts = dict(texts)
    for place in (model.parent / "LICENSE.md", model.parent.parent / "LICENSE.md"):
        if place.is_file():
            texts[f"model-{model.stem}.md"] = place.read_text(encoding="utf-8", errors="replace")
            break
    (assets / "licenses").mkdir()
    for name, text in texts.items():
        (assets / "licenses" / name).write_text(text, encoding="utf-8", newline="\n")


def newest(directory, pattern):
    """The highest version of a component of the SDK that has a plain number."""
    found = []
    for p in directory.glob("*"):
        m = re.fullmatch(pattern, p.name)
        if m:
            found.append((tuple(int(x) for x in m[1].split(".")), p))
    if not found:
        raise ApkError(f"nothing like {pattern} in {directory}")
    return max(found)[1]


def build(o, run=subprocess.run):
    def tool(*args):
        args = [str(a) for a in args]
        p = run(args, capture_output=True, text=True)
        if p.returncode != 0:
            raise ApkError(f"{Path(args[0]).name} failed ({p.returncode}): {(p.stdout + p.stderr).strip()}")
        return p.stdout

    libraries = []
    for item in o.lib:
        abi, _, path = item.partition("=")
        if abi not in MACHINES or not Path(path).is_file():
            raise ApkError(f"--lib {item}: need <{'|'.join(MACHINES)}>=<file>")
        libraries.append((abi, Path(path)))
    tools = newest(o.sdk / "build-tools", r"(\d+\.\d+\.\d+)")
    platform = newest(o.sdk / "platforms", r"android-(\d+(?:\.\d+)?)")
    strip = next(iter(sorted((o.ndk / "toolchains/llvm/prebuilt").glob("*/bin/llvm-strip*"))), None)
    if not strip:
        raise ApkError(f"no llvm-strip in {o.ndk}")

    key = o.work / "debug.keystore"
    stage = o.work / "stage"
    shutil.rmtree(stage, ignore_errors=True)
    assets = stage / "assets"
    assets.mkdir(parents=True)
    stage_assets(assets, o.shaders, o.model, notices(o.deps, o.ndk))

    major, minor, patch = engine_version()
    base = stage / "base.apk"
    tool(tools / "aapt2", "link", "-o", base, "--manifest", REPO / "apps/android/AndroidManifest.xml", "-I", platform / "android.jar",
         "-A", assets, "--min-sdk-version", MIN_SDK, "--target-sdk-version", TARGET_SDK,
         "--version-code", major * 10000 + minor * 100 + patch, "--version-name", f"{major}.{minor}.{patch}",
         *(["--debug-mode"] if o.debuggable else []))
    classes = stage / "classes"
    classes.mkdir()
    tool("javac", "-source", "11", "-target", "11", "-Xlint:all,-options,-deprecation", "-Werror", "-classpath", platform / "android.jar",
         "-d", classes, *sorted((REPO / "apps/android/java").rglob("*.java")))
    tool(tools / ("d8.bat" if os.name == "nt" else "d8"), "--release", "--min-api", MIN_SDK, "--lib", platform / "android.jar",
         "--output", stage, *sorted(classes.rglob("*.class")))
    with zipfile.ZipFile(base, "a", zipfile.ZIP_STORED) as z:  # not compressed: loaded from the APK itself
        for abi, path in libraries:
            stripped = stage / abi / path.name
            stripped.parent.mkdir(exist_ok=True)
            tool(strip, "--strip-unneeded", "-o", stripped, path)
            check_library(stripped, abi)
            z.write(stripped, f"lib/{abi}/{path.name}")
        z.write(stage / "classes.dex", "classes.dex")
    aligned = stage / "aligned.apk"
    tool(tools / "zipalign", "-P", 16, "4", base, aligned)
    if not key.is_file():
        tool("keytool", "-genkeypair", "-keystore", key, "-storepass", "android", "-keypass", "android", "-alias", "debug",
             "-keyalg", "RSA", "-keysize", 2048, "-validity", 10000, "-dname", "CN=Android Debug")
    o.out.parent.mkdir(parents=True, exist_ok=True)
    tool(tools / "apksigner", "sign", "--ks", key, "--ks-pass", "pass:android", "--ks-key-alias", "debug", "--out", o.out, aligned)
    tool(tools / "apksigner", "verify", "--min-sdk-version", MIN_SDK, o.out)
    tool(tools / "zipalign", "-c", "-P", 16, "4", o.out)
    return tool(tools / "aapt2", "dump", "badging", o.out)


def main(argv):
    ap = argparse.ArgumentParser(prog="build_apk.py", allow_abbrev=False)
    ap.add_argument("--lib", action="append", required=True, metavar="ABI=FILE")
    for name in ("--shaders", "--model", "--deps", "--ndk", "--work", "--out"):
        ap.add_argument(name, type=Path, required=True)
    ap.add_argument("--sdk", type=Path, default=os.environ.get("ANDROID_HOME"))
    ap.add_argument("--debuggable", action="store_true")
    o = ap.parse_args(argv)
    if not o.sdk:
        ap.error("--sdk or ANDROID_HOME is needed")
    try:
        badging = build(o)
    except (ApkError, OSError) as e:
        print(f"build_apk: {e}", file=sys.stderr)
        return 1
    for line in badging.splitlines():
        if re.match(r"(package|sdkVersion|minSdkVersion|targetSdkVersion|uses-permission|native-code|application-debuggable)", line):
            print(line)
    print(f"build_apk: {o.out} ({o.out.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
