#!/usr/bin/env python3
"""Runs android_probe on the device and collects its answers, or checks a collected file (plan F11 Task 2).

    python3 tests/tools/android_probe/check.py --run <android_probe> --out probe.json [--only gles]
    python3 tests/tools/android_probe/check.py probe.json --require vulkan.device,vulkan.layer,gles

Exit code of a check: 0 = every required answer is there without an error, 1 = not, 2 = usage.
"""
import argparse
import json
import sys
from pathlib import Path

CHECKS = ("vulkan.device", "vulkan.formats", "vulkan.layer", "vulkan.surface", "gles")


def missing(answers, required):
    out = []
    for name in required:
        a = answers.get(name)
        if a is None:
            out.append(f"missing: {name}")
        elif "error" in a:
            out.append(f"{name}: {a['error']}")
    return out


def collect(program, checks):
    sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "scripts"))
    import android_run
    device = android_run.Device(android_run.find_adb())
    answers = {}
    for name in checks:
        code, text = device.run(program, [name], timeout=120)
        try:
            answers[name] = json.loads(text)
        except ValueError:
            answers[name] = {"error": f"exit {code}: {text.strip()[-500:]}"}
    return answers


def main(argv):
    ap = argparse.ArgumentParser(prog="check.py")
    ap.add_argument("file", nargs="?")
    ap.add_argument("--require", default="")
    ap.add_argument("--run")
    ap.add_argument("--out")
    ap.add_argument("--only", choices=CHECKS)
    o = ap.parse_args(argv)
    if o.run and o.out:
        Path(o.out).write_text(json.dumps(collect(o.run, [o.only] if o.only else CHECKS), indent=1) + "\n", encoding="utf-8")
        return 0
    if not o.file:
        ap.error("a file, or --run and --out")
    found = missing(json.loads(Path(o.file).read_text(encoding="utf-8")), [r for r in o.require.split(",") if r])
    print("\n".join(found) or "android_probe: every required answer is there")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
