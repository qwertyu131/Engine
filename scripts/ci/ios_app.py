#!/usr/bin/env python3
"""Check a built iOS app, and run it in simulators (plan F13 Task 10). macOS with Xcode; nothing is signed.

    python3 scripts/ci/ios_app.py check <app> --platform IOS|IOSSIMULATOR --min-os 16.3
    python3 scripts/ci/ios_app.py simulate <app> --family iPhone --family iPad

check: architecture, platform and oldest system of the binary, the Info.plist for iPhone and iPad, the bundled files.
simulate: per family, boots the first shut down device of the newest iOS, runs the app with the Metal API validation layer and
needs its line `ios_smoke: PASS`, without a line `ios_smoke: FAIL`. It shuts down the devices that it booted and no other.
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
from pathlib import Path

ORIENTATIONS = {f"UIInterfaceOrientation{o}" for o in ("Portrait", "PortraitUpsideDown", "LandscapeLeft", "LandscapeRight")}
FILES = ("msl.shaderpack", "scene.glb")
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
             ("UILaunchScreen", "UILaunchScreen" in plist, True)]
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


def simulate(app: Path, family: str) -> bool:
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
        code, text = run(["xcrun", "simctl", "launch", "--console", "--terminate-running-process", udid, bundle], LAUNCH_SECONDS,
                         {"SIMCTL_CHILD_MTL_DEBUG_LAYER": "1"})
        print(text, flush=True)
        passed = code is not None and re.search(r"^ios_smoke: PASS ", text, re.M) and not re.search(r"^ios_smoke: FAIL", text, re.M)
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
    return 0 if all([simulate(args.app, family) for family in args.family]) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
