#!/usr/bin/env python3
"""Runs a program of an Android build on a device or emulator, as on the build machine (plan F11 Task 4).

    python scripts/android_run.py [--serial S] [--timeout SEC] [--push PATH]... [--pull FILE]... [--sync DIR]
        [--env N=V]... -- PROGRAM ARG...

Every host path inside the repository has one place on the device (ROOT/repo/<relative path>), and arguments that name such a
path are rewritten to it. The program and every --push (a file or a directory) are copied with `adb push --sync`, so an
unchanged file is not sent twice. Each --pull is an output: its old copy is removed on both sides before the run and fetched
after it. --sync is a scratch directory of the program: the device gets the host's content before the run and the host the
device's after it. The program starts in the current directory when that is inside the repository.

CMAKE_CROSSCOMPILING_EMULATOR of an Android build is this script. The paths compiled into the tests are those of the build
machine, so the repository must be at ROOT/repo there too (.github/workflows/android-gpu.yml).

Exit code: the program's; 128 + n when signal n ended it. 2 usage error or more than one device without --serial, 3 no device,
124 time limit. adb comes from the PATH or $ANDROID_HOME/platform-tools.
"""
import argparse
import os
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
ROOT = "/data/local/tmp/eng"
EXIT_USAGE, EXIT_NO_DEVICE, EXIT_TIMEOUT = 2, 3, 124


class RunError(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


def find_adb():
    home = os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT")
    adb = shutil.which("adb") or (str(Path(home) / "platform-tools" / "adb") if home else None)
    if not adb or not Path(adb).exists():
        raise RunError(EXIT_NO_DEVICE, "adb not found (PATH, ANDROID_HOME)")
    return adb


def device_path(path):
    """The place of a repository file or directory on the device."""
    try:
        rel = Path(os.path.abspath(path)).relative_to(REPO)
    except ValueError:
        raise RunError(EXIT_USAGE, f"'{path}' is not inside the repository {REPO}") from None
    return f"{ROOT}/repo" + ("" if rel == Path(".") else f"/{rel.as_posix()}")


def map_argument(arg):
    """An absolute path inside the repository becomes its device path; everything else stays."""
    return device_path(arg) if os.path.isabs(arg) and Path(arg).is_relative_to(REPO) else arg


class Device:
    def __init__(self, adb, serial=None, run=subprocess.run):
        self.adb, self.run_process = adb, run
        self.serial = serial or self._only_device()

    def _only_device(self):
        out = self.run_process([self.adb, "devices"], capture_output=True, text=True, timeout=60).stdout
        rows = [line.split() for line in out.splitlines()[1:] if line.strip()]
        ready = [r[0] for r in rows if len(r) > 1 and r[1] == "device"]
        if not ready:
            raise RunError(EXIT_NO_DEVICE, f"no Android device is ready ({', '.join(' '.join(r) for r in rows) or 'none listed'})")
        if len(ready) > 1:
            raise RunError(EXIT_USAGE, f"more than one device: {', '.join(ready)}; name one with --serial")
        return ready[0]

    def call(self, *args, timeout=600, check=True):
        p = self.run_process([self.adb, "-s", self.serial, *args], capture_output=True, text=True, encoding="utf-8",
                             errors="replace", timeout=timeout)
        if check and p.returncode != 0:
            raise RunError(1, f"adb {args[0]} failed ({p.returncode}): {(p.stderr or p.stdout).strip()}")
        return p

    def push(self, path):
        path = Path(os.path.abspath(path))
        if not path.exists():
            raise RunError(EXIT_USAGE, f"'{path}' does not exist")
        target = device_path(path)
        parent = target.rsplit("/", 1)[0]
        self.call("shell", f"mkdir -p {shlex.quote(parent)}")
        # A directory goes into the parent: pushing it onto an existing directory would nest it.
        self.call("push", "--sync", str(path), parent + "/" if path.is_dir() else target)

    def run(self, program, args, push=(), pull=(), env=(), timeout=600, sync=None):
        """(exit code, output). The output is stdout and stderr together, in their order."""
        for p in (program, *push):
            self.push(p)
        exe = device_path(program)
        for p in pull:
            Path(p).unlink(missing_ok=True)
            d = device_path(p)
            self.call("shell", f"mkdir -p {shlex.quote(d.rpartition('/')[0])} && rm -f {shlex.quote(d)}")
        if sync:
            d = shlex.quote(device_path(sync))
            self.call("shell", f"rm -rf {d} && mkdir -p {d}")
            Path(sync).mkdir(parents=True, exist_ok=True)
            self.call("push", f"{Path(sync)}/.", device_path(sync))
        cwd = shlex.quote(device_path(os.getcwd()) if Path.cwd().is_relative_to(REPO) else ROOT)
        words = [f"{n}={shlex.quote(v)}" for n, _, v in (e.partition("=") for e in ("TMPDIR=" + ROOT, *env))]
        words += [shlex.quote(exe), *(shlex.quote(map_argument(a)) for a in args)]
        self.call("shell", f"chmod 755 {shlex.quote(exe)}")
        try:
            p = self.call("shell", f"mkdir -p {cwd} && cd {cwd} && {' '.join(words)} 2>&1", timeout=timeout, check=False)
        except subprocess.TimeoutExpired as e:
            text = e.stdout.decode("utf-8", "replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
            return EXIT_TIMEOUT, text + f"android_run: no end after {timeout} s\n"
        if sync:
            self.call("pull", device_path(sync) + "/.", str(sync))
        for out in pull:
            Path(out).parent.mkdir(parents=True, exist_ok=True)
            self.call("pull", device_path(out), str(out), check=False)  # a missing output is the caller's finding
        return p.returncode, p.stdout


def main(argv):
    if "--" not in argv:
        print(__doc__, file=sys.stderr)
        return EXIT_USAGE
    cut = argv.index("--")
    ap = argparse.ArgumentParser(prog="android_run.py", allow_abbrev=False)
    ap.add_argument("--serial")
    ap.add_argument("--timeout", type=float, default=600)
    ap.add_argument("--push", action="append", default=[])
    ap.add_argument("--pull", action="append", default=[])
    ap.add_argument("--sync", metavar="DIR")
    ap.add_argument("--env", action="append", default=[], metavar="NAME=VALUE")
    o = ap.parse_args(argv[:cut])
    program, *args = argv[cut + 1:] or [None]
    if not program:
        ap.error("a program is needed after --")
    try:
        code, out = Device(find_adb(), o.serial).run(program, args, o.push, o.pull, o.env, o.timeout, o.sync)
    except RunError as e:
        print(f"android_run: {e}", file=sys.stderr)
        return e.code
    sys.stdout.write(out)
    return code


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main(sys.argv[1:]))
