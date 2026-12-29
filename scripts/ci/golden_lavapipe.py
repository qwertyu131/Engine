#!/usr/bin/env python3
"""Runs the committed golden images on lavapipe in CI (plan F12 Task 8) and writes the results as annotations.

    python3 scripts/ci/golden_lavapipe.py --build-dir build/linux-clang --out-dir golden-out --smoke
    python3 scripts/ci/golden_lavapipe.py --build-dir build/linux-clang --out-dir golden-out --phase f03 --part 1/2

--smoke: the "smoke" list of tests/golden/f12/lavapipe.json, every case must be PASS. --phase <p> (may be repeated): all Vulkan
cases of the phase, --part k/n takes every n-th of them, starting with the k-th; XFAIL (the case's own mark) and RENDERED (a
hashOnly case) are no failure there, and both are counted on their own.

The comparison is that of scripts/run_golden.py. This script only selects the cases and checks that every selected one has a
result and that the adapter is the one of the rule file. The log and the artifacts of a job need a GitHub login, its annotations
do not. So these are annotations: the mean FLIP of every case, the sha256 of the smoke renders with the CPU model, the numbers of
the difference to the reference for a failed case and for one with an override, and a small picture of a failure that is more
than rounding (GitHub keeps 10 annotations per kind and step, 50 per job, 4096 characters each).
Exit code: 0 ok, 1 a case failed or is missing, 2 usage error.
"""
from __future__ import annotations

import argparse
import base64
import collections
import fnmatch
import json
import platform
import re
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "scripts"))
import run_golden  # noqa: E402

RULES = REPO / "tests" / "golden" / "f12" / "lavapipe.json"
CHUNK = 3500          # characters of one annotation before the escapes
PICTURE_CHARS = 3200  # base64 of a difference picture
MAX_PICTURES = 10


def vulkan_cases(phase: str) -> list[dict]:
    manifest = run_golden.load_manifest(run_golden.manifest_path(run_golden.GOLDEN_DIR, phase))
    return [c for c in manifest["cases"] if c.get("backend") == "vulkan"]


def smoke_plan(rules: dict) -> dict[str, list[str]]:
    plan: dict[str, list[str]] = {}
    for key in rules["smoke"]:
        phase, _, name = key.partition(":")
        plan.setdefault(phase, []).append(name)
    return plan


def needs(case: dict) -> set[str]:
    """The cases that the rules of `case` read."""
    return {n for n in (case.get("sameAs"), (case.get("differsFrom") or {}).get("case")) if n}


def phase_part(phase: str, part: str) -> list[str]:
    m = re.fullmatch(r"(\d+)/(\d+)", part)
    k, n = (int(m[1]), int(m[2])) if m else (0, 0)
    if not 1 <= k <= n:
        raise ValueError(f"--part {part}: expected k/n with 1 <= k <= n")
    cases = {c["name"]: c for c in vulkan_cases(phase)}
    groups: list[set[str]] = []  # a case and what its rules need stay together
    for name, case in cases.items():
        group = {name} | needs(case)
        for other in [g for g in groups if g & group]:
            groups.remove(other)
            group |= other
        groups.append(group)
    chosen = set().union(*groups[k - 1::n])
    return [name for name in cases if name in chosen]


def problems(phase: str, names: list[str], results: dict, caps: dict, adapter: str, smoke: bool) -> list[str]:
    """What makes the job fail, apart from the exit code of run_golden.py."""
    out = []
    if not fnmatch.fnmatchcase(str(caps.get("adapterName")), adapter):
        out.append(f"the adapter is '{caps.get('adapterName')}', not {adapter}")
    status = {c["name"]: c for c in results.get("cases", [])}
    missing = [n for n in names if n not in status]
    if missing:
        out.append(f"{len(missing)} of {len(names)} cases have no result: {', '.join(missing[:20])}")
    good = ("PASS",) if smoke else ("PASS", "XFAIL", "RENDERED")
    out += [f"{n}: {c['status']}, mean FLIP {c.get('flipMean')} (threshold {c.get('thresholdFlip')}): {c.get('detail')}"
            for n, c in status.items() if c["status"] not in good]
    return out


def annotations(kind: str, title: str, lines: list[str]) -> list[str]:
    """`lines` in as few annotations as fit."""
    chunks: list[str] = []
    for line in lines:
        line = line[:CHUNK].replace("%", "%25").replace("\r", "").replace("\n", "%0A")
        if chunks and len(chunks[-1]) + len(line) + 3 <= CHUNK:
            chunks[-1] += "%0A" + line
        else:
            chunks.append(line)
    return [f"::{kind} title={title}::{c}" for c in chunks]


def png(w: int, h: int, px: bytes, channels: int) -> bytes:
    """An 8-bit gray (1), RGB (3) or RGBA (4) PNG."""
    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    raw = b"".join(b"\0" + px[y * w * channels:(y + 1) * w * channels] for y in range(h))
    header = struct.pack(">IIBBBBB", w, h, 8, {1: 0, 3: 2, 4: 6}[channels], 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


def difference(w: int, h: int, test: bytes, ref: bytes) -> str:
    """The numbers of test - ref (RGBA8)."""
    counts, largest, sums = [0, 0, 0], 0, [0, 0, 0]
    common: collections.Counter = collections.Counter()
    x0, y0, x1, y1 = w, h, -1, -1
    for i in range(w * h):
        p = i * 4
        if test[p:p + 4] == ref[p:p + 4]:
            continue
        d = [test[p + c] - ref[p + c] for c in range(4)]
        common[(*d, *ref[p:p + 4])] += 1
        for c in range(3):
            sums[c] += d[c]
        m = max(map(abs, d))
        largest = max(largest, m)
        for k, limit in enumerate((2, 16, 64)):
            counts[k] += m > limit
        if m > 2:
            x, y = i % w, i // w
            x0, y0, x1, y1 = min(x0, x), min(y0, y), max(x1, x), max(y1, y)
    top = "; ".join(f"{' '.join(f'{v:+d}' if v else '0' for v in key[:4])} on {' '.join(map(str, key[4:]))} ({n})"
                    for key, n in common.most_common(2))
    box = f", box x {x0}..{x1}, y {y0}..{y1}" if counts[0] else ""
    return (f"{w}x{h}, {counts[0]} pixels differ by more than 2, {counts[1]} by more than 16, {counts[2]} by more than 64, "
            f"largest {largest}, mean RGB {' '.join(f'{s / (w * h):+.3f}' for s in sums)}{box}, most common: {top}")


def difference_picture(w: int, h: int, test: bytes, ref: bytes) -> str:
    """test - ref as a small base64 PNG: per block the signed difference that is largest, 128 = none, 2 = one step."""
    diff = [0 if test[p:p + 4] == ref[p:p + 4] else max((test[p + c] - ref[p + c] for c in range(4)), key=abs)
            for p in range(0, w * h * 4, 4)]
    for size in (96, 80, 64, 48, 32, 16):
        step = -(-max(w, h) // size)
        gw, gh = -(-w // step), -(-h // step)
        px = bytearray()
        for gy in range(gh):
            for gx in range(gw):
                block = (diff[y * w + x] for y in range(gy * step, min(h, (gy + 1) * step))
                         for x in range(gx * step, min(w, (gx + 1) * step)))
                px.append(max(0, min(255, 128 + 2 * max(block, key=abs))))
        picture = base64.b64encode(png(gw, gh, bytes(px), 1)).decode()
        if len(picture) <= PICTURE_CHARS:
            break
    return f"signed difference {gw}x{gh}: {picture}"


def without_one_step(test: bytes, ref: bytes) -> bytes:
    """`test` with the reference's pixel wherever no channel differs by more than one step of 255."""
    out = bytearray(test)
    for p in range(0, len(test), 4):
        if test[p:p + 4] != ref[p:p + 4] and all(abs(test[p + c] - ref[p + c]) <= 1 for c in range(4)):
            out[p:p + 4] = ref[p:p + 4]
    return bytes(out)


def describe(case: dict, out_dir: Path, golden: Path) -> tuple[str, str | None]:
    """(numbers, picture) of the difference to the reference. The numbers include the mean FLIP of the render without its one-step differences:
    a value near 0 says that rounding is the whole difference. No picture then."""
    name = case["name"]
    try:
        images = [run_golden.decode_png((out_dir / case[key]).read_bytes()) for key in ("test", "ref")]
    except (OSError, KeyError, TypeError, ValueError, zlib.error) as e:
        return f"{name}: no picture ({e})", None
    (w, h, test), (rw, rh, ref) = images
    if (w, h) != (rw, rh):
        return f"{name}: {w}x{h}, reference {rw}x{rh}", None
    rest = None
    with tempfile.TemporaryDirectory() as tmp:
        t, r, diff, result = (str(Path(tmp, f)) for f in ("test.png", "ref.png", "diff.png", "result.json"))
        Path(t).write_bytes(png(w, h, without_one_step(test, ref), 4))
        Path(r).write_bytes(png(w, h, ref, 4))
        subprocess.run([str(golden), "compare", "--test", t, "--ref", r, "--out-diff", diff, "--json", result],
                       stdout=subprocess.DEVNULL)
        if Path(result).is_file():
            rest = json.loads(Path(result).read_text(encoding="utf-8")).get("flipMean")
    text = f"{name}: mean FLIP without one-step differences {rest}; {difference(w, h, test, ref)}"
    rounding = rest is not None and rest <= (case.get("thresholdFlip") or 0.0)
    return text, None if rounding else f"{name}: {difference_picture(w, h, test, ref)}"


def cpu_model() -> str:
    try:
        text = Path("/proc/cpuinfo").read_text(encoding="utf-8")
    except OSError:
        return platform.processor() or "unknown"
    model = re.search(r"^model name\s*: (.*)$", text, re.M)
    vectors = [f for f in ("avx2", "avx512f") if re.search(rf"\b{f}\b", text)]
    return f"{model[1] if model else 'unknown'} ({' '.join(vectors) or 'no avx2'})"


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(prog="golden_lavapipe.py", allow_abbrev=False)
    ap.add_argument("--build-dir", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--config", default="Debug")
    ap.add_argument("--jobs", type=int, default=4)
    what = ap.add_mutually_exclusive_group(required=True)
    what.add_argument("--smoke", action="store_true")
    what.add_argument("--phase", action="append")
    ap.add_argument("--part", default="1/1")
    args = ap.parse_args(argv)
    rules = json.loads(RULES.read_text(encoding="utf-8"))
    try:
        plan = smoke_plan(rules) if args.smoke else {p: phase_part(p, args.part) for p in args.phase}
    except (ValueError, run_golden.DriverError) as e:
        print(f"golden_lavapipe: {e}", file=sys.stderr)
        return 2

    ok, passed, table, hashes, described, seconds = True, 0, [], [], [], 0.0
    for phase, names in plan.items():
        out_dir = Path(args.out_dir) / phase
        cmd = [sys.executable, str(REPO / "scripts" / "run_golden.py"), "--phase", phase, "--build-dir", args.build_dir,
               "--config", args.config, "--out-dir", str(out_dir), "--jobs", str(args.jobs), "--backends", "vulkan",
               "--adapter-overrides", str(RULES)]
        for n in names:
            cmd += ["--only", n]
        start = time.monotonic()
        with tempfile.TemporaryFile() as err:
            rc = subprocess.run(cmd, stderr=err).returncode
            err.seek(0)
            errors = err.read().decode("utf-8", errors="replace").splitlines()
        print("\n".join(errors), file=sys.stderr)
        took = time.monotonic() - start
        seconds += took
        try:
            results = json.loads((out_dir / "results.json").read_text(encoding="utf-8"))
            caps = json.loads((out_dir / "caps_vulkan.json").read_text(encoding="utf-8"))
        except (OSError, ValueError) as e:
            results, caps = {}, {}
            print(f"golden_lavapipe: {phase}: {e}", file=sys.stderr)
        found = problems(phase, names, results, caps, rules["adapter"], args.smoke)
        if rc != 0 or found:
            ok = False
            print("\n".join(annotations("error", f"golden {phase}", [f"run_golden.py exited {rc}: {['', *errors][-1]}", *found])[:3]))
        cases = results.get("cases", [])
        count = {s: sum(c["status"] == s for c in cases) for s in ("PASS", "XFAIL", "RENDERED", "XPASS", "FAIL")}
        passed += sum(c["status"] == "PASS" and c["name"] in names for c in cases)
        pairs = len(cases) - sum(c["name"] in names for c in cases)
        table.append(f"{phase}: {len(names)} selected and {pairs} pairs of them, {', '.join(f'{n} {s}' for s, n in count.items())}, "
                     f"{results.get('notRun')} not run, {took:.0f} s, {caps.get('adapterName')} {caps.get('apiVersion')}")
        for c in cases:
            flip = c.get("flipMean")
            table.append(f"{c['status']} {'-' if flip is None else format(flip, '.5f')} / {c.get('thresholdFlip')} {c['name']}")
        for n in names:
            sha = run_golden.file_sha256(out_dir / "render" / f"{n}.png")
            hashes.append(f"{sha}  {phase}:{n}")
        described += [(c, out_dir) for c in cases if c["status"] == "FAIL" or f"{phase}:{c['name']}" in rules["overrides"]]

    total = sum(len(names) for names in plan.values())
    title = "golden smoke" if args.smoke else f"golden {' '.join(plan)} {args.part}"
    print("\n".join(annotations("notice", title, [f"{passed} of {total} PASS in {seconds:.0f} s on {cpu_model()}", *table])[:4]))
    (Path(args.out_dir) / "render_hashes.txt").write_text("\n".join([f"# cpu: {cpu_model()}", *hashes]) + "\n", encoding="utf-8")
    if args.smoke:
        print("\n".join(annotations("notice", "golden render hashes", [f"cpu: {cpu_model()}", *hashes])))
    if described:
        golden = run_golden.find_exe(Path(args.build_dir), "tools/golden", "golden", args.config)
        described.sort(key=lambda d: -(d[0].get("flipMean") or 1.0))
        texts = [(case, *describe(case, out_dir, golden)) for case, out_dir in described]
        print("\n".join(annotations("notice", "golden differences", [text for _, text, _ in texts])[:5]))
        pictures = [p for case, _, p in texts if p and case["status"] == "FAIL"]
        for picture in pictures[:MAX_PICTURES]:
            print("\n".join(annotations("warning", "golden picture", [picture])[:1]))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace", line_buffering=True)
    sys.exit(main(sys.argv[1:]))
