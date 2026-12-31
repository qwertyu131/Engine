"""Tests of `cmake --install` (plan F7 Task 8, Review Focus 5). ctest label `install`.

  run_install.py --check tree|headless|consumer|licenses --build <dir> --config <cfg> [--cmake <exe>] [--generator <name>]

The install goes to <build>/install_test/<cfg>/ç dist ü (made new by `tree`; `headless` and `consumer` use it).
  tree      `cmake --install`; the file list equals expected_files(), nothing more (a dependency's own install rule would
            show here); every licence has text; no installed header includes a path that is not installed; every library
            merged into engine.lib is one of ours or belongs to a "linked" entry of cmake/licenses.json. No file has the name of
            a file of an upscaler SDK (plan F9 Task 10), and the licence of FSR1 is there.
  headless  bin/headless.exe from another working directory, without any path option: builtin:triangle on the three backends
            and tests/assets/f04/fox-x10.gltf on d3d12, exit 0, with the data of the install (the logged install root).
  consumer  consumer/ is configured with find_package(Engine 1.0 REQUIRED CONFIG), built and run on the three backends. A
            consumer without the package's configuration gets a warning.
  licenses  cmake/licenses.json names every dependency of cmake/Dependencies.cmake once, and nothing else.
Exit code 0 = pass, 1 = fail, 2 = usage.
"""
from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BACKENDS = ("vulkan", "d3d11", "d3d12")
OUR_LIBS = re.compile(r"(engine(_\w+)?|golden_core)$")
INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.M)


def fail(message: str) -> int:
    print(f"FAIL: {message}", flush=True)
    return 1


def run(cmd: list, cwd: Path) -> tuple[int, str]:
    print("run:", subprocess.list2cmdline([str(c) for c in cmd]), f"(in {cwd})", flush=True)
    p = subprocess.run([str(c) for c in cmd], cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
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


def license_errors(entries: list[dict], declared: list[str]) -> list[str]:
    errors = []
    named = [d for e in entries for d in e["declares"]]
    errors += [f"'{d}' of Dependencies.cmake has no entry in licenses.json" for d in declared if d not in named]
    errors += [f"licenses.json names '{d}', which Dependencies.cmake does not declare" for d in named if d not in declared]
    errors += [f"'{d}' is in licenses.json more than once" for d in sorted(set(named)) if named.count(d) > 1]
    for e in entries:
        if e["use"] not in ("linked", "test", "tool", "system"):
            errors.append(f"{e['name']}: use '{e['use']}'")
        if e["use"] == "system" and (not e.get("title") or e.get("files")):
            errors.append(f"{e['name']}: a system library needs a title and has no licence file here")
        if e["use"] == "linked" and not (e.get("title") and e.get("files") and "libs" in e):
            errors.append(f"{e['name']}: a linked dependency needs title, libs and files")
        for f in e.get("files", []):  # <name>-src: the fetched source of FetchContent_Declare(<name>)
            source = f.get("path", "").split("/")[0]
            if e["declares"] and source.endswith("-src") and source[:-4] not in e["declares"]:
                errors.append(f"{e['name']}: {f['path']} is the licence file of another dependency")
    return errors


def expected_files(repo: Path, entries: list[dict]) -> set[str]:
    def below(directory: str) -> set[str]:
        return {f.relative_to(repo).as_posix() for f in (repo / directory).rglob("*") if f.is_file()}

    files = below("include/engine") | below("Config")
    files |= {"include/imgui.h", "include/imconfig.h", "lib/engine.lib", "bin/viewer.exe", "bin/headless.exe", "CHANGELOG.md"}
    files |= {f"lib/cmake/Engine/EngineConfig{v}.cmake" for v in ("", "Version")}
    files |= {f"shaders/{t}.shaderpack" for t in ("spirv", "dxbc", "dxil")}
    files |= {f"licenses/{e['name']}.txt" for e in entries if e["use"] == "linked"}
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


def merged_lib_errors(rsp: str, entries: list[dict]) -> list[str]:
    known = {lib for e in entries if e["use"] == "linked" for lib in e["libs"]}
    merged = {Path(line.strip().strip('"').replace("\\", "/")).stem for line in rsp.splitlines() if line.strip()}
    third = {m for m in merged if not OUR_LIBS.match(m)}
    return [f"engine.lib holds {m}.lib, which no linked entry of licenses.json lists" for m in sorted(third - known)] + \
        [f"licenses.json lists {k}.lib, which is not merged into engine.lib" for k in sorted(known - third)]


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
    want = expected_files(REPO, entries)
    errors = [f"missing: {f}" for f in sorted(want - have)] + [f"not expected: {f}" for f in sorted(have - want)]
    for e in (e for e in entries if e["use"] == "linked"):
        f = dist / "licenses" / f"{e['name']}.txt"
        if f.is_file() and not re.search(r"copyright|licen[sc]e", f.read_text(encoding="utf-8", errors="replace")[200:], re.I):
            errors.append(f"licenses/{f.name} has no licence text")
    errors += sdk_file_errors(have, json.loads((REPO / "scripts" / "upscaler_sdks.lock.json").read_text(encoding="utf-8")))
    if "licenses/fsr1.txt" not in have:
        errors.append("no licence of FSR1, whose shaders are in the packs")
    errors += header_errors(dist / "include")
    rsp = a.build / "install" / a.config / "engine_libs.rsp"
    errors += merged_lib_errors(rsp.read_text(encoding="utf-8"), entries)
    if not any((a.build / "install" / a.config / "licenses").glob("*.txt")):
        errors.append(f"the licences were not made in install/{a.config}: installs of two configurations could race")
    if not errors:
        print(f"{len(have)} files; engine.lib {(dist / 'lib' / 'engine.lib').stat().st_size / 1e6:.1f} MB")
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


def check_consumer(a, dist: Path) -> int:
    build = a.build / "install_test" / a.config / "consumer"
    if build.exists():
        shutil.rmtree(build)
    configure = [a.cmake, "-S", REPO / "tests" / "install" / "consumer", "-G", a.generator,
                 f"-DCMAKE_PREFIX_PATH={dist.as_posix()}"]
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
    for backend in BACKENDS:
        rc, out = run([exe, backend, dist / "shaders", REPO / "tests" / "assets" / "f04" / "fox-x10.gltf"], build)
        if rc or "consumer: ok" not in out:
            return fail(f"consumer {backend}: exit {rc}")
    return 0


def check_licenses(_a, _dist: Path) -> int:
    declared = declared_dependencies((REPO / "cmake" / "Dependencies.cmake").read_text(encoding="utf-8"))
    errors = license_errors(licenses(), declared)
    if len(declared) < 20:
        errors.append(f"only {len(declared)} dependencies found in Dependencies.cmake: the pattern is wrong")
    return fail("\n  ".join(errors)) if errors else 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", required=True, choices=["tree", "headless", "consumer", "licenses"])
    ap.add_argument("--build", required=True, type=Path)
    ap.add_argument("--config", required=True)
    ap.add_argument("--cmake", default="cmake")
    ap.add_argument("--generator", default="Visual Studio 18 2026")
    a = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    a.build = a.build.resolve()
    dist = a.build / "install_test" / a.config / "ç dist ü"
    return {"tree": check_tree, "headless": check_headless, "consumer": check_consumer,
            "licenses": check_licenses}[a.check](a, dist)


if __name__ == "__main__":
    sys.exit(main())
