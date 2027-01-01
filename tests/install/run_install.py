"""Tests of `cmake --install` (plan F7 Task 8, Review Focus 5). ctest label `install`.

  run_install.py --check tree|headless|consumer|audio-consumer|licenses --build <dir> --config <cfg>
                 [--cmake <exe>] [--generator <name>] [--dumpbin <exe>]

The install goes to <build>/install_test/<cfg>/ç dist ü (made new by `tree`; `headless` and the consumers use it).
  tree      `cmake --install`; the file list equals expected_files(), nothing more (a dependency's own install rule would
            show here); every licence has text; no installed header includes a path that is not installed; every library
            merged into engine.lib is one of ours or belongs to a "linked" entry of cmake/licenses.json. No file has the name of
            a file of an upscaler SDK (plan F9 Task 10), and the licence of FSR1 is there.
            With ENG_AUDIO=ON in the build (plan F17 Task 9) also lib/engine_audio.lib, its headers and licences, and none of its
            libraries in engine.lib; with ENG_AUDIO=OFF nothing of it.
  headless  bin/headless.exe from another working directory, without any path option: builtin:triangle on the three backends
            and tests/assets/f04/fox-x10.gltf on d3d12, exit 0, with the data of the install (the logged install root).
  consumer  consumer/ is configured with find_package(Engine 1.0 REQUIRED CONFIG), built and run on the three backends. A
            consumer without the package's configuration gets a warning. Its executable (dumpbin /symbols) and its map file
            hold nothing of the audio library.
  audio-consumer  audio_consumer/ is configured with COMPONENTS audio, built, and run with ENG_AUDIO_NO_HARDWARE=1: it renders
            sound files offline. Its map file does hold the audio library, so the check above can find it. A component that the
            package does not have is refused with a clear text; with ENG_AUDIO=OFF that is `audio` itself.
  licenses  cmake/licenses.json names every dependency of cmake/Dependencies.cmake once, and nothing else.
Exit code 0 = pass, 1 = fail, 2 = usage.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BACKENDS = ("vulkan", "d3d11", "d3d12")
# The options of the build that change what is installed.
AUDIO, OPUS, VOICE, HRTF = "ENG_AUDIO", "ENG_AUDIO_OPUS", "ENG_AUDIO_VOICE", "ENG_AUDIO_HRTF"
OUR_LIBS = {"engine": re.compile(r"(engine(_(?!audio)\w+)?|golden_core)$"), "engine_audio": re.compile(r"engine_audio$")}
INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.M)


def fail(message: str) -> int:
    print(f"FAIL: {message}", flush=True)
    return 1


def run(cmd: list, cwd: Path, **env: str) -> tuple[int, str]:
    print("run:", subprocess.list2cmdline([str(c) for c in cmd]), f"(in {cwd})", flush=True)
    p = subprocess.run([str(c) for c in cmd], cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       env=dict(os.environ, **env))
    out = p.stdout.decode("utf-8", "replace")
    print(out, flush=True)
    return p.returncode, out


def licenses() -> list[dict]:
    return json.loads((REPO / "cmake" / "licenses.json").read_text(encoding="utf-8"))["dependencies"]


def declared_dependencies(text: str) -> list[str]:
    """The dependency names cmake/Dependencies.cmake declares (comments skipped)."""
    code = re.sub(r"#[^\n]*", "", text)
    names = []
    for call, arguments in re.findall(
            r"\b(FetchContent_Declare|ExternalProject_Add|find_package|pkg_check_modules)\s*\(\s*([^)]*)", code):
        words = arguments.split()
        if call == "pkg_check_modules":  # <prefix> [OPTION...] <module>[<op><version>]...
            names += [re.split("[<>=]", w)[0] for w in words[1:] if not re.fullmatch("[A-Z_]+", w)]
        else:
            names += re.findall(r"^[A-Za-z0-9_]+", arguments)
    return names


def in_engine_lib(e: dict) -> bool:
    """A linked entry without "package" is part of engine.lib or the apps."""
    return e["use"] == "linked" and "package" not in e


def in_audio_lib(e: dict, on: set[str]) -> bool:
    """"package": "audio" (plan F17) is part of engine_audio.lib when the build has it, and its "option" too."""
    return AUDIO in on and e["use"] == "linked" and e.get("package") == "audio" and ("option" not in e or e["option"] in on)


def audio_options(cache: str) -> set[str]:
    """Which of the audio options are ON in the text of a CMakeCache.txt."""
    return {o for o in (AUDIO, OPUS, VOICE, HRTF) if re.search(rf"^{o}:\w+=(ON|1|TRUE|YES)$", cache, re.M | re.I)}


def license_errors(entries: list[dict], declared: list[str]) -> list[str]:
    errors = []
    named = [d for e in entries for d in e["declares"]]
    errors += [f"'{d}' of Dependencies.cmake has no entry in licenses.json" for d in declared if d not in named]
    errors += [f"licenses.json names '{d}', which Dependencies.cmake does not declare" for d in named if d not in declared]
    errors += [f"'{d}' is in licenses.json more than once" for d in sorted(set(named)) if named.count(d) > 1]
    for e in entries:
        if e["use"] not in ("linked", "test", "tool", "system"):
            errors.append(f"{e['name']}: use '{e['use']}'")
        if e.get("package", "audio") != "audio":
            errors.append(f"{e['name']}: package '{e['package']}'")
        if e.get("option", OPUS) not in (OPUS, VOICE, HRTF):
            errors.append(f"{e['name']}: option '{e['option']}'")
        if e["use"] == "system" and (not e.get("title") or e.get("files")):
            errors.append(f"{e['name']}: a system library needs a title and has no licence file here")
        if e["use"] == "linked" and not (e.get("title") and e.get("files") and "libs" in e):
            errors.append(f"{e['name']}: a linked dependency needs title, libs and files")
        for f in e.get("files", []):  # <name>-src: the fetched source of FetchContent_Declare(<name>)
            source = f.get("path", "").split("/")[0]
            if e["declares"] and source.endswith("-src") and source[:-4] not in e["declares"]:
                errors.append(f"{e['name']}: {f['path']} is the licence file of another dependency")
    return errors


def expected_files(repo: Path, entries: list[dict], on: set[str] = frozenset()) -> set[str]:
    def below(directory: str) -> set[str]:
        return {f.relative_to(repo).as_posix() for f in (repo / directory).rglob("*") if f.is_file()}

    files = below("include/engine") | below("Config")
    files |= {"include/imgui.h", "include/imconfig.h", "lib/engine.lib", "bin/viewer.exe", "bin/headless.exe", "CHANGELOG.md"}
    files |= {f"lib/cmake/Engine/EngineConfig{v}.cmake" for v in ("", "Version")}
    files |= {f"shaders/{t}.shaderpack" for t in ("spirv", "dxbc", "dxil")}
    files |= {f"licenses/{e['name']}.txt" for e in entries if in_engine_lib(e) or in_audio_lib(e, on)}
    if AUDIO in on:
        files |= {f.removeprefix("engine/audio/") for f in below("engine/audio/include")} | {"lib/engine_audio.lib"}
    return files


SYSTEM_HEADERS = {"xlocale.h"}  # of an operating system, behind its #if: macOS (LayerSpec.h)


def header_errors(include: Path) -> list[str]:
    """Includes of installed headers that a user of the install could not resolve."""
    errors = []
    for h in sorted(include.rglob("*.h")):
        for kind, name in INCLUDE.findall(h.read_text(encoding="utf-8")):
            if h.parent == include: # Dear ImGui: its optional user headers are inside #ifdef
                continue
            standard = kind == "<" and ("/" not in name and "." not in name or name in SYSTEM_HEADERS)
            beside = kind == '"' and (h.parent / name).is_file()
            if not standard and not beside and not (include / name).is_file():
                errors.append(f"{h.relative_to(include).as_posix()}: #include {name} is not installed")
    return errors


def merged_lib_errors(rsp: str, entries: list[dict], on: set[str] | None = None) -> list[str]:
    """`rsp`: the libraries merged into engine.lib; with `on`, the options of the build, into engine_audio.lib."""
    name = "engine" if on is None else "engine_audio"
    known = {lib for e in entries if (in_engine_lib(e) if on is None else in_audio_lib(e, on)) for lib in e["libs"]}
    merged = {Path(line.strip().strip('"').replace("\\", "/")).stem for line in rsp.splitlines() if line.strip()}
    third = {m for m in merged if not OUR_LIBS[name].match(m)}
    return [f"{name}.lib holds {m}.lib, which no linked entry of licenses.json lists for it" for m in sorted(third - known)] + \
        [f"licenses.json lists {k}.lib, which is not merged into {name}.lib" for k in sorted(known - third)]


def audio_names(text: str) -> list[str]:
    """Names of the audio library in a map file or a symbol list: eng::audio (also decorated), miniaudio's C functions, and
    objects that the linker took from engine_audio.lib (among them those of Opus, Ogg and stb_vorbis)."""
    names = []
    for word in text.split(): # one pattern for the whole text goes back over each long name; a Debug map took 14 minutes
        if "@audio@eng@@" in word or re.search(r"\beng::audio\b", word):
            names.append(word)
        elif "ma_" in word or "engine_audio:" in word:
            names += re.findall(r"(?<!\w)ma_[a-z]\w*|(?<!\w)engine_audio:\S+", word)
    return names


def sdk_file_errors(have: set[str], lock: dict) -> list[str]:
    """Files of `have` that are named like a DLL, library or header of an upscaler SDK (scripts/upscaler_sdks.lock.json)."""
    names = set()
    for sdk in (v for v in lock.values() if isinstance(v, dict)):
        for f in sdk.get("files", []):
            names |= {Path(p).name.lower() for p in (f["dest"], *f.get("extract", {}).values())}
    names = {n for n in names if n.endswith((".dll", ".lib", ".h", ".hpp"))}
    return [f"{f} is a file of an upscaler SDK" for f in sorted(have) if Path(f).name.lower() in names]


def check_tree(a, dist: Path) -> int:
    if dist.exists():
        shutil.rmtree(dist)
    dist.parent.mkdir(parents=True, exist_ok=True)
    rc, _ = run([a.cmake, "--install", a.build, "--config", a.config, "--prefix", dist], a.build)
    if rc:
        return fail(f"cmake --install: exit {rc}")
    entries = licenses()
    have = {f.relative_to(dist).as_posix() for f in dist.rglob("*") if f.is_file()}
    want = expected_files(REPO, entries, a.options)
    errors = [f"missing: {f}" for f in sorted(want - have)] + [f"not expected: {f}" for f in sorted(have - want)]
    for e in (e for e in entries if in_engine_lib(e) or in_audio_lib(e, a.options)):
        f = dist / "licenses" / f"{e['name']}.txt"
        if f.is_file() and not re.search(r"copyright|licen[sc]e", f.read_text(encoding="utf-8", errors="replace")[200:], re.I):
            errors.append(f"licenses/{f.name} has no licence text")
    errors += sdk_file_errors(have, json.loads((REPO / "scripts" / "upscaler_sdks.lock.json").read_text(encoding="utf-8")))
    if "licenses/fsr1.txt" not in have:
        errors.append("no licence of FSR1, whose shaders are in the packs")
    errors += header_errors(dist / "include")
    rsp = a.build / "install" / a.config / "engine_libs.rsp"
    errors += merged_lib_errors(rsp.read_text(encoding="utf-8"), entries)
    if AUDIO in a.options:
        errors += merged_lib_errors(rsp.with_name("engine_audio_libs.rsp").read_text(encoding="utf-8"), entries, a.options)
    if not any((a.build / "install" / a.config / "licenses").glob("*.txt")):
        errors.append(f"the licences were not made in install/{a.config}: installs of two configurations could race")
    if not errors:
        sizes = [f"{f.name} {f.stat().st_size / 1e6:.1f} MB" for f in sorted((dist / "lib").glob("*.lib"))]
        print(f"{len(have)} files; {', '.join(sizes)}")
        return 0
    return fail("the install tree:\n  " + "\n  ".join(errors))


def check_headless(a, dist: Path) -> int:
    work = a.build / "install_test" / a.config / "work"
    work.mkdir(parents=True, exist_ok=True)
    cases = [(b, "builtin:triangle") for b in BACKENDS] + [("d3d12", str(REPO / "tests" / "assets" / "f04" / "fox-x10.gltf"))]
    for i, (backend, scene) in enumerate(cases):
        png = work / f"{i}_{backend}.png"
        png.unlink(missing_ok=True)
        rc, out = run([dist / "bin" / "headless.exe", "--backend", backend, "--scene", scene, "--width", "256", "--height",
                       "256", "--out", png], work)
        if rc or not png.is_file():
            return fail(f"{backend} {scene}: exit {rc}")
        root = re.search(r"\[info\] headless: install root (.+)", out)
        if not root or Path(root.group(1).strip()).resolve() != dist.resolve():
            return fail(f"{backend}: the installed headless did not use the data of {dist}")
        if "r.IBL.Environment = builtin" not in out:
            return fail(f"{backend}: no log line about the built-in environment")
    return 0


def configuration_warning(out: str) -> bool:
    """The EngineConfig.cmake warning; CMake wraps its text."""
    return "is for the configuration" in " ".join(out.split())


def configure_consumer(a, dist: Path, project: Path | str) -> list:
    return [a.cmake, "-S", REPO / "tests" / "install" / project, "-G", a.generator, f"-DCMAKE_PREFIX_PATH={dist.as_posix()}"]


def fresh(directory: Path) -> Path:
    if directory.exists():
        shutil.rmtree(directory)
    return directory


def unused_audio_errors(a, exe: Path) -> list[str]:
    """A program that does not ask for the audio library has nothing of it."""
    rc, symbols = run([a.dumpbin, "/nologo", "/symbols", exe], exe.parent) # often empty: MSVC keeps a program's names in the .pdb
    if rc:
        return [f"dumpbin: exit {rc}"]
    text = exe.with_suffix(".map").read_text(encoding="utf-8", errors="replace")
    if "?create@Renderer@eng@@" not in text:
        return ["the map file does not name eng::Renderer::create: the pattern is wrong"]
    return [f"{exe.name} holds {name}" for name in sorted(set(audio_names(text) + audio_names(symbols)))[:20]]


def check_consumer(a, dist: Path) -> int:
    build = a.build / "install_test" / a.config / "consumer"
    if build.exists():
        shutil.rmtree(build)
    configure = [*configure_consumer(a, dist, "consumer"), "-DCMAKE_EXE_LINKER_FLAGS_INIT=/MAP"]
    rc, out = run([*configure, "-B", build], a.build)
    if rc or configuration_warning(out):
        return fail(f"the consumer does not configure: exit {rc}, or a warning about its configurations")
    other = "Release" if a.config == "Debug" else "Debug"
    mismatch = build.with_name("consumer_mismatch")
    if mismatch.exists():
        shutil.rmtree(mismatch)
    rc, out = run([*configure, "-B", mismatch, f"-DCMAKE_CONFIGURATION_TYPES={other}"], a.build)
    if rc or not configuration_warning(out):
        return fail(f"a consumer with the configuration {other} only: exit {rc}, or no warning about the {a.config} package")
    rc, _ = run([a.cmake, "--build", build, "--config", a.config], a.build)
    if rc:
        return fail(f"the consumer does not build: exit {rc}")
    exe = next(iter(sorted(build.rglob("consumer.exe"))), None)
    if not exe:
        return fail("consumer.exe was not built")
    if errors := unused_audio_errors(a, exe):
        return fail("the consumer without audio:\n  " + "\n  ".join(errors))
    for backend in BACKENDS:
        rc, out = run([exe, backend, dist / "shaders", REPO / "tests" / "assets" / "f04" / "fox-x10.gltf"], build)
        if rc or "consumer: ok" not in out:
            return fail(f"consumer {backend}: exit {rc}")
    return 0


def refusal_errors(a, dist: Path, source: Path, component: str) -> list[str]:
    """`source` asks for a component that this package does not have."""
    rc, out = run([*configure_consumer(a, dist, source), "-B", fresh(a.build / "install_test" / a.config / "refused")], a.build)
    text = f"this Engine package has no component '{component}'"
    return [] if rc and text in " ".join(out.split()) else [f"COMPONENTS {component}: exit {rc}, or not the text: {text}"]


def check_audio_consumer(a, dist: Path) -> int:
    source = REPO / "tests" / "install" / "audio_consumer"
    if AUDIO not in a.options:
        return fail("\n  ".join(errors)) if (errors := refusal_errors(a, dist, source, "audio")) else 0
    other = fresh(a.build / "install_test" / a.config / "other_component")
    other.mkdir()
    (other / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.28)\nproject(other LANGUAGES CXX)\n"
        "find_package(Engine 1.0 CONFIG QUIET OPTIONAL_COMPONENTS video)\n"
        "if(NOT Engine_FOUND OR Engine_video_FOUND OR TARGET engine::audio)\n    message(FATAL_ERROR \"optional component\")\nendif()\n"
        "find_package(Engine 1.0 REQUIRED CONFIG COMPONENTS audio video)\n", encoding="utf-8")
    if errors := refusal_errors(a, dist, other, "video"):
        return fail("\n  ".join(errors))

    build = fresh(a.build / "install_test" / a.config / "audio_consumer")
    rc, _ = run([*configure_consumer(a, dist, source), "-DCMAKE_EXE_LINKER_FLAGS_INIT=/MAP", "-B", build], a.build)
    if rc:
        return fail(f"the audio consumer does not configure: exit {rc}")
    rc, _ = run([a.cmake, "--build", build, "--config", a.config], a.build)
    exe = next(iter(sorted(build.rglob("audio_consumer.exe"))), None)
    if rc or not exe:
        return fail(f"the audio consumer does not build: exit {rc}")
    names = audio_names(exe.with_suffix(".map").read_text(encoding="utf-8", errors="replace"))
    for part in ("@audio@eng@@", "ma_", "engine_audio:"): # what `consumer` looks for can be found
        if not any(part in name for name in names):
            return fail(f"the map file of the audio consumer has no {part}")
    sounds = [REPO / "tests" / "assets" / "f17" / f"tone.{t}" for t in ("wav", "flac", "mp3", "ogg", *(["opus"] * (OPUS in a.options)))]
    rc, out = run([exe, *sounds], build, ENG_AUDIO_NO_HARDWARE="1")
    if rc or "audio consumer: ok" not in out:
        return fail(f"audio consumer: exit {rc}")
    return 0


def check_licenses(_a, _dist: Path) -> int:
    declared = declared_dependencies((REPO / "cmake" / "Dependencies.cmake").read_text(encoding="utf-8"))
    errors = license_errors(licenses(), declared)
    if len(declared) < 20:
        errors.append(f"only {len(declared)} dependencies found in Dependencies.cmake: the pattern is wrong")
    return fail("\n  ".join(errors)) if errors else 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", required=True, choices=["tree", "headless", "consumer", "audio-consumer", "licenses"])
    ap.add_argument("--build", required=True, type=Path)
    ap.add_argument("--config", required=True)
    ap.add_argument("--cmake", default="cmake")
    ap.add_argument("--generator", default="Visual Studio 18 2026")
    ap.add_argument("--dumpbin", default="dumpbin")
    a = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    a.build = a.build.resolve()
    a.options = audio_options((a.build / "CMakeCache.txt").read_text(encoding="utf-8"))
    dist = a.build / "install_test" / a.config / "ç dist ü"
    return {"tree": check_tree, "headless": check_headless, "consumer": check_consumer,
            "audio-consumer": check_audio_consumer, "licenses": check_licenses}[a.check](a, dist)


if __name__ == "__main__":
    sys.exit(main())
