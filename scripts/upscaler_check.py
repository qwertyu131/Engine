#!/usr/bin/env python3
"""Compares the image of an upscaler SDK on real scenes with an image of four times the pixels (plan F9 Task 9).

Usage:
    python scripts/upscaler_check.py --build-dir build/win-msvc-sdk --config Release --mode DLSS [--backend d3d12]
                                     --out build/f9/dlss [--no-repeat] [--cases <json>]

For each scene, quality and backend of scripts/upscaler_cases.json, headless renders with the same frames and time step:
    ref   r.ScreenPercentage=200 (a box filter scales it down), TAA off
    up    the mode, twice: whether both images have equal bytes is reported and decides nothing (--no-repeat: once. Each start
          of DLSS makes NVIDIA's driver contact NVIDIA, docs/upscaler-sdks.md)
    base  no upscaler, TAA on, r.ScreenPercentage at the ratio of the quality

A case fails when
  - headless fails (a validation error is exit 4) or writes no image, or the upscaler stops during the run;
  - `up` is black, or black where `ref` is lit (a value that is not finite usually becomes black in the PNG);
  - flip(up, ref) is over the limit: 1.5 times the first reviewed value of the case ("reviewed" in the cases), at most 0.15. A
    reviewed value changes only with the cause in docs/worklist.md;
  - flip(up, ref) > 1.1 * flip(base, ref), and still so when each pixel within one level of `ref` counts as equal to it, in both
    images. FSR loses a part of a level in smooth areas, always downwards and more with every frame until about the 64th; nobody
    can see that, but FLIP adds it up over the whole image (measurements: plan F9 Task 9a). The limit above does count it.
    "worseThanBase" in the cases names a case of a mode that is not judged by this rule, with the cause.

On d3d12, `up` is rendered with the debug layer but without GPU-based validation, which would instrument the shaders of the SDK.

A mode that cannot run gives an image without an upscaler and exit 0 of headless. So the log of the renderer must name the
upscaler: UPSCALER_LINE below. Without such a line there is no result for the case.

The images of an SDK depend on its version and on the driver: they are neither goldens nor hashes. --out gets render/,
results.json and report.html; each case is there with its base ("<case>.base").

Exit code: 0 all PASS; 1 a case failed; 2 usage / IO error, or the mode is not available on a backend (its reason is printed; the
other backends are rendered all the same). Stdlib only.
"""
from __future__ import annotations

import argparse
import dataclasses
import json
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run_golden as rg  # noqa: E402

CASES = rg.REPO / "scripts" / "upscaler_cases.json"
MODES = ("FSR", "DLSS", "XeSS")
BACKENDS = ("vulkan", "d3d11", "d3d12")
# Output size / render size of r.Upscaler.Quality (engine/upscale/Resolve.cpp).
RATIOS = {"UltraPerformance": 3.0, "Performance": 2.0, "Balanced": 1.7, "Quality": 1.5, "UltraQuality": 1.3, "Native": 1.0}
# What the renderer logs on stderr (plan F9 Task 8, UpscalePass.cpp): info "<provider> is used" when it starts an SDK, warn
# "<reason>" once for a mode that cannot run (the reason of upscale::choose()) or that failed in a frame.
UPSCALER_LINE = re.compile(r"^\[(info|warn)\] r\.Upscaler\.Mode: (.+?)\s*$", re.MULTILINE)
USED = " is used"
FLIP_CAP = 0.15
REVIEWED_FACTOR = 1.5
BASE_FACTOR = 1.1
BLACK = 2                # the largest channel of a black image
LIT = 64                 # a pixel of `ref` with a channel this bright
HOLES_ALLOWED = 0.001    # share of the pixels that may be black where `ref` is lit: a dark line may move by a pixel
ONE_LEVEL = 1            # the largest difference of a channel that the second comparison with the base leaves out
BASE = ".base"


@dataclasses.dataclass
class Case:
    name: str
    scene: str
    quality: str
    backend: str
    reviewed: float | None
    worse: str | None = None  # why it may be worse than the base

    @property
    def limit(self) -> float:
        return FLIP_CAP if self.reviewed is None else min(FLIP_CAP, REVIEWED_FACTOR * self.reviewed)


class Unavailable(Exception):
    """The upscaler does not run on this backend: no image to judge."""


def load_cases(path: Path) -> dict:
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise rg.DriverError(f"cannot read '{path}': {e}") from e

    def check(ok: bool, what: str) -> None:
        if not ok:
            raise rg.DriverError(f"'{path}': {what}")

    def keys(o, required: set[str], optional: set[str], where: str) -> None:
        check(isinstance(o, dict) and required <= set(o) <= required | optional,
              f"{where} needs {sorted(required)} and may have {sorted(optional)}")

    keys(doc, {"width", "height", "frames", "timeStep", "cvars", "scenes", "modes"}, {"comment"}, "the document")
    for name, s in doc["scenes"].items():
        keys(s, {"scene", "qualities"}, {"cvars", "gltfCamera"}, f"scene '{name}'")
        check(bool(rg.CASE_NAME.match(name)) and "." not in name, f"bad scene name '{name}'")
        check(bool(s["qualities"]) and set(s["qualities"]) <= set(RATIOS), f"scene '{name}': qualities are {list(RATIOS)}")
    known = {f"{n}.{q}" for n, s in doc["scenes"].items() for q in s["qualities"]}
    for mode, m in doc["modes"].items():
        check(mode in MODES, f"mode '{mode}' is not one of {MODES}")
        keys(m, {"backends"}, {"reviewed", "worseThanBase"}, f"mode {mode}")
        check(bool(m["backends"]) and set(m["backends"]) <= set(BACKENDS), f"mode {mode}: backends are {BACKENDS}")
        for name, flip in m.get("reviewed", {}).items():
            check(name in known, f"mode {mode}: reviewed value of '{name}', which is no <scene>.<quality>")
            check(isinstance(flip, (int, float)) and flip > 0, f"mode {mode}: the reviewed value of '{name}' must be > 0")
        for name, why in m.get("worseThanBase", {}).items():
            check(name in known, f"mode {mode}: worseThanBase names '{name}', which is no <scene>.<quality>")
            check(isinstance(why, str) and bool(why.strip()), f"mode {mode}: worseThanBase of '{name}' needs the cause")
    return doc


def select(doc: dict, mode: str, backend: str | None) -> list[Case]:
    m = doc["modes"].get(mode)
    if m is None:
        raise rg.DriverError(f"no cases of {mode}")
    if backend is not None and backend not in m["backends"]:
        raise rg.DriverError(f"no cases of {mode} on {backend}")
    reviewed, worse = m.get("reviewed", {}), m.get("worseThanBase", {})
    return [Case(f"{s}.{q}.{b}", s, q, b, reviewed.get(f"{s}.{q}"), worse.get(f"{s}.{q}")) for b in ([backend] if backend else m["backends"])
            for s, scene in doc["scenes"].items() for q in scene["qualities"]]


def last_line(text: str) -> str:
    lines = [line for line in text.splitlines() if line.strip()]
    return lines[-1].strip() if lines else "no message"


class Renders:
    """The renders of one run, each at most once: `ref` serves every quality."""

    def __init__(self, headless: Path, out: Path, doc: dict):
        self.headless, self.out, self.doc = headless, out, doc
        self.failures: dict[Path, str] = {}  # why a render does not count

    def render(self, name: str, scene: str, backend: str, cvars: list[str], sdk: bool = False) -> tuple[Path, str]:
        """(the image, stderr). Headless exits 2 or 3 when it does not take the command or the backend: Unavailable."""
        s = self.doc["scenes"][scene]
        png = self.out / "render" / f"{name}.png"
        case = {"backend": backend, "pngChannels": 3, "scene": s["scene"], "gltfCamera": s.get("gltfCamera"),
                **{k: self.doc[k] for k in ("width", "height", "frames", "timeStep")},
                "cvars": self.doc["cvars"] + s.get("cvars", []) + cvars}
        command = rg.headless_command(self.headless, case, png) + ["--no-gpu-validation"] * (sdk and backend == "d3d12")
        p = subprocess.run(command, capture_output=True, text=True, encoding="utf-8",
                           errors="replace")
        if p.returncode in (2, 3):
            raise Unavailable(f"headless exited {p.returncode}: {last_line(p.stderr)}")
        if p.returncode != 0:
            self.failures[png] = f"headless exited {p.returncode}: {last_line(p.stderr)}"
        elif not png.is_file():
            self.failures[png] = "headless wrote no PNG"
        return png, p.stderr

    def plain(self, name: str, case: Case, taa: int, percentage: int) -> Path:
        png = self.out / "render" / f"{name}.png"
        if not png.is_file() and png not in self.failures:
            self.render(name, case.scene, case.backend,
                        ["r.Upscaler.Mode=None", f"r.TAA.Enable={taa}", f"r.ScreenPercentage={percentage}"])
        return png

    def ref(self, case: Case) -> Path:
        return self.plain(f"{case.scene}.{case.backend}.ref", case, 0, 200)

    def base(self, case: Case) -> Path:
        return self.plain(case.name + BASE, case, 1, round(100 / RATIOS[case.quality]))

    def up(self, case: Case, mode: str, suffix: str = "") -> tuple[Path, str]:
        """(the image, the provider that made it). The provider is empty when headless failed."""
        png, log = self.render(case.name + suffix, case.scene, case.backend,
                               ["r.TAA.Enable=1", "r.ScreenPercentage=100", f"r.Upscaler.Mode={mode}",
                                f"r.Upscaler.Quality={case.quality}"], sdk=True)
        if png in self.failures:
            return png, ""
        lines = UPSCALER_LINE.findall(log)
        used = [t.removesuffix(USED) for level, t in lines if level == "info" and t.startswith(mode + " ") and t.endswith(USED)]
        reasons = [t for level, t in lines if level == "warn"]
        if not used:
            raise Unavailable(reasons[0] if reasons else f"headless did not say that {mode} was used")
        if reasons:
            self.failures[png] = "; ".join(reasons)
        return png, used[-1]


def image_problem(up: Path, ref: Path) -> tuple[str, str] | None:
    """(reason, detail) when `up` cannot be the image of a working upscaler."""
    w, h, a = rg.read_rgba(up)
    if not a:
        return None  # golden reports it: missing-test
    rgb = [a[c::4] for c in range(3)]
    if max(map(max, rgb)) <= BLACK:
        return "black", f"no channel of the image is over {BLACK}"
    rw, rh, b = rg.read_rgba(ref)
    if (w, h) != (rw, rh):
        return None  # golden reports it: missing-reference or size-mismatch
    holes = sum(1 for p, q in zip(zip(*rgb), zip(*(b[c::4] for c in range(3)))) if not any(p) and max(q) >= LIT)
    if holes > HOLES_ALLOWED * w * h:
        return "black-pixels", f"{holes} of {w * h} pixels are black where the reference is lit"
    return None


def without_one_level(png: Path, ref: Path, out: Path) -> None:
    """Writes `png` with the pixel of `ref` wherever no channel differs by more than one level."""
    w, h, a = rg.read_rgba(png)
    _, _, b = rg.read_rgba(ref)
    rows = bytearray()
    for y in range(h):
        rows.append(0)
        for i in range(4 * w * y, 4 * w * (y + 1), 4):
            p, q = a[i:i + 3], b[i:i + 3]
            rows += p if p != q and any(abs(c - d) > ONE_LEVEL for c, d in zip(p, q)) else q
    data = b"\x89PNG\r\n\x1a\n"
    for kind, body in ((b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)), (b"IDAT", zlib.compress(bytes(rows), 1)), (b"IEND", b"")):
        data += struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    out.write_bytes(data)


def worse(up: float | None, base: float | None) -> bool:
    return up is not None and base is not None and up > BASE_FACTOR * base * (1 + 1e-6)


def compare_again(golden: Path, out: Path, phase: str, cases: list[tuple[Case, dict]]) -> dict[str, float]:
    """The FLIP values of `up` and `base` without the differences of one level."""
    folder = out / "one-level"
    folder.mkdir(exist_ok=True)
    manifest = []
    for case, info in cases:
        for name, png in ((case.name, info["up"]), (case.name + BASE, info["base"])):
            without_one_level(png, info["ref"], folder / f"{name}.png")
            manifest.append({"name": name, "test": str(folder / f"{name}.png"), "ref": str(info["ref"]), "thresholdFlip": 1.0})
    (folder / "batch_manifest.json").write_text(json.dumps({"phase": phase, "cases": manifest}, indent=2), encoding="utf-8")
    results = folder / "results.json"
    results.unlink(missing_ok=True)
    run_tool([str(golden), "batch", "--manifest", str(folder / "batch_manifest.json"), "--out", str(folder)], (0, 1), results)
    return {c["name"]: c["flipMean"] for c in json.loads(results.read_text(encoding="utf-8"))["cases"]}


def fail(result: dict, reason: str, detail: str) -> None:
    result["status"], result["reason"] = "FAIL", reason
    result["detail"] = "; ".join(filter(None, (result.get("detail"), detail)))


def judge(result: dict, base: dict, case: Case, info: dict, failures: dict[Path, str], again: dict[str, float]) -> None:
    """Adds to golden's verdict (missing or different images, the limit) the other rules. `again`: compare_again()."""
    result.update(backend=case.backend, scene=case.scene, provider=info["provider"], equalBytes=info["equal"],
                  thresholdReason="no reviewed value yet: the cap" if case.reviewed is None else
                  f"{REVIEWED_FACTOR} x the first reviewed value {case.reviewed}, at most {FLIP_CAP}")
    base.update(backend=case.backend, scene=case.scene, thresholdReason="shown only: TAA at the same render size")
    if info["base"] in failures:
        fail(base, "headless", failures[info["base"]])
    for png in (info["up"], info["again"], info["ref"]):
        if png in failures:
            fail(result, "upscaler-failed" if info["provider"] and png != info["ref"] else "headless", failures[png])
    if problem := image_problem(info["up"], info["ref"]):
        fail(result, *problem)
    notes = [info["provider"]]
    if worse(result.get("flipMean"), base.get("flipMean")):
        up, plain = again[case.name], again[base["name"]]
        text = (f"flipMean {result['flipMean']:.6f} > {BASE_FACTOR} x {base['flipMean']:.6f} of the base; "
                f"without the differences of one level {up:.6f} against {plain:.6f}")
        if worse(up, plain) and case.worse is None:
            fail(result, result["reason"] if result["status"] == "FAIL" else "worse-than-base", text)
        else:
            notes += [text] + ([f"allowed: {case.worse}"] if worse(up, plain) else [])
    if info["equal"] is not None:
        notes.append("two runs are equal" if info["equal"] else "two runs differ")
    result["detail"] = "; ".join(filter(None, (*notes, result.get("detail"))))


def run_tool(cmd: list[str], ok: tuple[int, ...], result: Path) -> None:
    p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if p.returncode not in ok or not result.is_file():
        raise rg.DriverError(f"'{Path(cmd[0]).name}' failed (exit {p.returncode}): {last_line(p.stderr)}")


def run(args: argparse.Namespace) -> int:
    doc = load_cases(Path(args.cases))
    cases = select(doc, args.mode, args.backend)
    build = Path(args.build_dir).resolve()
    headless = rg.find_exe(build, "apps/headless", "headless", args.config)
    golden = rg.find_exe(build, "tools/golden", "golden", args.config)
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    rg.clean_outputs(out, [{"name": c.name + s} for c in cases for s in ("", BASE)])
    (out / "render").mkdir()

    renders = Renders(headless, out, doc)
    rendered: dict[str, dict] = {}
    off: dict[str, str] = {}  # backend: reason
    for case in cases:
        if case.backend in off:
            continue
        try:
            up, provider = renders.up(case, args.mode)
            info = {"up": up, "provider": provider, "again": None, "equal": None}
            if args.repeat and up not in renders.failures:
                info["again"], _ = renders.up(case, args.mode, ".again")
                if info["again"] not in renders.failures:
                    info["equal"] = rg.file_sha256(up) == rg.file_sha256(info["again"])
            info.update(ref=renders.ref(case), base=renders.base(case))
        except Unavailable as e:
            off[case.backend] = str(e)
            continue
        rendered[case.name] = info

    manifest = []
    for case in cases:
        if info := rendered.get(case.name):
            for name, test, limit in ((case.name, info["up"], case.limit), (case.name + BASE, info["base"], 1.0)):
                manifest.append({"name": name, "test": str(test), "ref": str(info["ref"]), "thresholdFlip": limit})
    results = out / "results.json"
    phase = f"upscaler-{args.mode}"
    (out / "batch_manifest.json").write_text(json.dumps({"phase": phase, "cases": manifest}, indent=2), encoding="utf-8")
    run_tool([str(golden), "batch", "--manifest", str(out / "batch_manifest.json"), "--out", str(out)], (0, 1), results)
    try:
        by_name = {c["name"]: c for c in json.loads(results.read_text(encoding="utf-8"))["cases"]}
        second = [(c, rendered[c.name]) for c in cases if c.name in rendered and
                  worse(by_name[c.name].get("flipMean"), by_name[c.name + BASE].get("flipMean"))]
        again = compare_again(golden, out, phase, second) if second else {}
        for case in cases:
            if case.name in rendered:
                judge(by_name[case.name], by_name[case.name + BASE], case, rendered[case.name], renders.failures, again)
            else:
                by_name[case.name] = {"name": case.name, "status": "FAIL", "reason": "unavailable", "detail": off[case.backend],
                                      "backend": case.backend, "scene": case.scene}
    except (ValueError, KeyError) as e:
        raise rg.DriverError(f"'{results}' is not what golden writes: {e!r}") from e
    done = list(by_name.values())
    results.write_text(json.dumps({"phase": phase, "cases": done}, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    report = out / "report.html"
    run_tool([sys.executable, str(rg.REPO / "tools" / "golden" / "report.py"), "--results", str(results), "--out", str(report)],
             (0,), report)

    for c in done:
        flip = c.get("flipMean")
        print(f"upscaler_check: {c['name']}: {c['status']} {c['reason']}, "
              f"FLIP {'-' if flip is None else format(flip, '.6f')}" + (f"; {c['detail']}" if c.get("detail") else ""))
    unreviewed = sorted({c.name.rpartition(".")[0] for c in cases if c.reviewed is None})
    if unreviewed:
        print(f"upscaler_check: no reviewed value, the limit is {FLIP_CAP}: {', '.join(unreviewed)}")
    for backend, reason in off.items():
        print(f"upscaler_check: no result for {args.mode} on {backend}: {reason}", file=sys.stderr)
    code = rg.EXIT_ERROR if off else 1 if any(c["status"] == "FAIL" for c in done) else 0
    print(f"upscaler_check: {args.mode}: {'PASS' if code == 0 else 'FAIL'}; report: {report}")
    return code


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--build-dir", required=True, help="CMake binary dir with the SDKs, e.g. build/win-msvc-sdk")
    ap.add_argument("--config", default="Release", help="build configuration (default Release)")
    ap.add_argument("--mode", required=True, choices=MODES, help="value of r.Upscaler.Mode")
    ap.add_argument("--backend", choices=BACKENDS, help="only this backend (default: all of the mode)")
    ap.add_argument("--out", required=True, help="output directory")
    ap.add_argument("--cases", default=str(CASES), help="the cases (default scripts/upscaler_cases.json)")
    ap.add_argument("--no-repeat", dest="repeat", action="store_false", help="render each image of the upscaler once")
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return rg.EXIT_ERROR if e.code else 0
    try:
        return run(args)
    except (rg.DriverError, OSError) as e:
        print(f"upscaler_check: {e}", file=sys.stderr)
        return rg.EXIT_ERROR


if __name__ == "__main__":
    sys.exit(main())
