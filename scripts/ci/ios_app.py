#!/usr/bin/env python3
"""Check a built iOS app, and run it in simulators (plan F13 Task 10). macOS with Xcode; nothing is signed.

    python3 scripts/ci/ios_app.py check <app> --platform IOS|IOSSIMULATOR --min-os 16.3
    python3 scripts/ci/ios_app.py simulate <app> --family iPhone --family iPad

check: architecture, platform and oldest system of the binary, the Info.plist for iPhone and iPad, the bundled files.
simulate: per family, boots the first shut down device of the newest iOS, runs the app with the Metal API validation layer and
needs its lines `ios_smoke: audio` (the audio library answers) and `ios_smoke: PASS`, without a line `ios_smoke: FAIL`. It shuts down the devices that it booted and no other. An app
that ends with neither line is run once more to learn more: a PASS of the second run is reported as FLAKY and is not a pass. The
crash report, or else what the system logged about the end of the app, is in the result.
Exit code: 0 = all good, 1 = not. The results are annotations too: they can be read without a login.
"""
from __future__ import annotations

import argparse
import json
import os
import plistlib
import re
import subprocess
import sys
import time
from pathlib import Path

ORIENTATIONS = {f"UIInterfaceOrientation{o}" for o in ("Portrait", "PortraitUpsideDown", "LandscapeLeft", "LandscapeRight")}
FILES = ("msl.shaderpack", "scene.glb")
REPORTS = Path.home() / "Library/Logs/DiagnosticReports"
REPORT_SECONDS = 40  # the system writes a crash report some time after the crash
LAUNCH_SECONDS = 420  # the first use of the validation layer in a cold simulator took up to 52 s for one triangle


def run(cmd: list[str], timeout: float, env: dict[str, str] | None = None) -> tuple[int | None, str]:
    """(exit code, stdout and stderr); the code is None when the time was over."""
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout,
                           env={**os.environ, **(env or {})})
        return p.returncode, p.stdout.decode("utf-8", "replace")
    except subprocess.TimeoutExpired as e:
        return None, (e.stdout or b"").decode("utf-8", "replace")


def annotate(level: str, title: str, text: str) -> None:
    text = text[-3500:].replace("%", "%25").replace("\r", "").replace("\n", "%0A")
    print(f"::{level} title={title}::{text}", flush=True)


def check(app: Path, platform: str, min_os: str) -> int:
    with open(app / "Info.plist", "rb") as f:
        plist = plistlib.load(f)
    binary = str(app / plist["CFBundleExecutable"])
    archs = run(["xcrun", "lipo", "-info", binary], 60)[1].strip().rsplit(":", 1)[-1].split()
    build = run(["xcrun", "vtool", "-show-build", binary], 60)[1]
    built_for = re.findall(r"^\s*platform (\S+)", build, re.M)
    minos = re.findall(r"^\s*minos (\S+)", build, re.M)
    found = [("architecture", archs, ["arm64"]), ("platform", built_for, [platform]), ("minos", minos, [min_os]),
             ("UIDeviceFamily", sorted(plist.get("UIDeviceFamily", [])), [1, 2]),
             ("MinimumOSVersion", plist.get("MinimumOSVersion"), min_os),
             ("UISupportedInterfaceOrientations~ipad", sorted(plist.get("UISupportedInterfaceOrientations~ipad", [])),
              sorted(ORIENTATIONS)),
             ("UIRequiresFullScreen", plist.get("UIRequiresFullScreen", False), False),
             ("UILaunchScreen", "UILaunchScreen" in plist, True),
             ("NSMicrophoneUsageDescription", bool(plist.get("NSMicrophoneUsageDescription")), True)]  # plan F17 Task 12
    found += [(name, (app / name).is_file(), True) for name in FILES]
    wrong = [f"FAIL {name}: {got}, expected {want}" for name, got, want in found if got != want]
    if wrong:
        annotate("error", f"{app.name} {platform}", "\n".join(wrong + [build]))
        return 1
    annotate("notice", f"{app.name} {platform}",
             f"COMPILED: architecture arm64, platform {platform}, minos {min_os}, UIDeviceFamily [1, 2], 4 orientations on iPad")
    return 0


def choose(family: str) -> dict | None:
    """The first shut down device of the family on the newest iOS."""
    _, text = run(["xcrun", "simctl", "list", "devices", "available", "--json"], 300)  # 90 s were too few once
    try:
        devices = json.loads(text[text.index("{"):])["devices"]
    except (ValueError, KeyError):
        return None
    ios = {tuple(map(int, m.group(1).split("-"))): d for key, d in devices.items() if (m := re.search(r"\.iOS-([\d-]+)$", key))}
    for version in sorted(ios, reverse=True):
        for device in ios[version]:
            if device["name"].startswith(family) and device["state"] == "Shutdown":
                return device | {"ios": ".".join(map(str, version))}
    return None


def crash_report(seen: set[Path]) -> str:
    """The newest crash report of the app that is not in seen, in short; empty without one."""
    end = time.monotonic() + REPORT_SECONDS
    while not (new := [p for p in REPORTS.glob("ios_smoke*.ips") if p not in seen]):
        if time.monotonic() >= end:
            return ""
        time.sleep(2)
    seen.update(new)
    text = max(new, key=lambda p: p.stat().st_mtime).read_text(encoding="utf-8", errors="replace")
    try:
        report = json.loads(text.split("\n", 1)[1])  # the first line is a header
        images = report["usedImages"]
        thread = next(t for t in report["threads"] if t.get("triggered"))
        frames = [f"{images[f['imageIndex']].get('name', '?')} {f.get('symbol', '')} +{f.get('symbolLocation', f['imageOffset'])}"
                  for f in thread["frames"][:25]]
        return "\n".join([json.dumps(report.get(k)) for k in ("exception", "termination", "asi")] + frames)
    except (ValueError, KeyError, IndexError, StopIteration):
        return text[:2000]


def system_log(udid: str, bundle: str) -> str:
    """What the simulator's system says about the end of the app."""
    end = " OR ".join(f'eventMessage CONTAINS[c] "{w}"' for w in ("exited", "terminat", "watchdog", "jetsam", "killed"))
    text = run(["xcrun", "simctl", "spawn", udid, "log", "show", "--style", "compact", "--last", "10m", "--predicate",
                f'eventMessage CONTAINS "{bundle}" AND ({end})'], 120)[1]
    return "\n".join(line[:300] for line in text.splitlines()[-6:])


def simulate(app: Path, family: str, seen: set[Path]) -> bool:
    device = choose(family)
    if not device:
        annotate("error", f"ios_smoke {family}", f"NOT RUN {family}: no simulator is available")
        return False
    udid, name = device["udid"], f"{device['name']}, iOS {device['ios']}"
    with open(app / "Info.plist", "rb") as f:
        bundle = plistlib.load(f)["CFBundleIdentifier"]
    try:
        for step, cmd, limit in (("bootstatus", ["bootstatus", udid, "-b"], 420), ("install", ["install", udid, str(app)], 180)):
            code, text = run(["xcrun", "simctl", *cmd], limit)
            if code != 0:
                annotate("error", f"ios_smoke {family}", f"NOT RUN {name}: simctl {step} exit {code}\n{text}")
                return False
        launch = ["xcrun", "simctl", "launch", "--console", "--terminate-running-process", udid, bundle]
        for attempt in (1, 2):
            code, text = run(launch, LAUNCH_SECONDS, {"SIMCTL_CHILD_MTL_DEBUG_LAYER": "1"})
            print(text, flush=True)
            if code is None or re.search(r"^ios_smoke: (PASS|FAIL)", text, re.M):
                break
            why = crash_report(seen) or "no crash report\n" + system_log(udid, bundle)
            annotate("error", f"ios_smoke {family} run {attempt}", f"{name}: ended without a result\n{text[-1200:]}\n{why[:2200]}")
        passed = code is not None and all(re.search(rf"^ios_smoke: {w} ", text, re.M) for w in ("audio", "PASS")) and not re.search(r"^ios_smoke: FAIL", text, re.M)
        if passed and attempt == 2:
            annotate("error", f"ios_smoke {family}", f"FLAKY {name}: the second run passed, the first one did not")
            return False
        if passed:
            lines = "\n".join(line for line in text.splitlines() if line.startswith("ios_smoke:") or "API Validation" in line)
            annotate("notice", f"ios_smoke {family}", f"PASS (simulator, CI) {name}\n{lines}")
            return True
        reason = f"no end after {LAUNCH_SECONDS} s" if code is None else f"simctl launch exit {code}"
        annotate("error", f"ios_smoke {family}", f"FAIL {name}: {reason}\n{text}")
        return False
    finally:
        run(["xcrun", "simctl", "shutdown", udid], 120)


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="command", required=True)
    c = sub.add_parser("check")
    c.add_argument("app", type=Path)
    c.add_argument("--platform", choices=["IOS", "IOSSIMULATOR"], required=True)
    c.add_argument("--min-os", required=True)
    s = sub.add_parser("simulate")
    s.add_argument("app", type=Path)
    s.add_argument("--family", action="append", required=True)
    args = ap.parse_args(argv)
    if args.command == "check":
        return check(args.app, args.platform, args.min_os)
    seen = set(REPORTS.glob("ios_smoke*.ips"))
    return 0 if all([simulate(args.app, family, seen) for family in args.family]) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
