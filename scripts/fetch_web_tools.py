"""Fetch the pinned web toolchain (plan F10 Task 11): Emscripten and the emdawnwebgpu port. Windows.

Usage:
    python scripts/fetch_web_tools.py [--only emsdk|emdawnwebgpu|dawn-native] [--root <dir>] [--archive-dir <dir>]

    emsdk         -> <root>/emsdk/upstream (compiler, emscripten, its cache) and <root>/emsdk/.emscripten
    emdawnwebgpu  -> <root>/emdawnwebgpu_pkg (webgpu.h for the browser: emcc --use-port=<that>/emdawnwebgpu.port.py)
    dawn-native   -> <root>/dawn-native (webgpu.h natively: the test library of the WebGPU backend, ENG_WEBGPU_DAWN_DIR in
                     cmake/Dependencies.cmake). Only with --only: a web build does not need it.

<root> is --root, else the environment variable ENG_WEB_TOOLS_DIR (one copy for several trees: 1.9 GB unpacked, and more
with the cache), else third_party/tools. cmake/Web.cmake and the web presets look in the same places.

Pins: third_party/tools/tools.lock.json. The archives stay in --archive-dir (default <root>/archives): an archive there with
the pinned SHA-256 is used and nothing is downloaded. A download with another hash is deleted. A tool that is already unpacked
from the pinned archive is "up to date", without network access.

The emsdk repository is not used: its installer would also fetch Node and Python. Emscripten takes `node` and `python` from
PATH (measured: Node 26.13, Python 3.14).

Exit codes: 0 ok, 1 fetch failure, 2 usage error. Stdlib only.
"""
from __future__ import annotations

import argparse
import json
import os
import sys
import tarfile
import zipfile
from pathlib import Path
from typing import Callable, Mapping

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fetch_assets import FetchError, http_download, sha256_file  # noqa: E402  (reused F0 helpers)
from fetch_shader_tools import rmtree_force  # noqa: E402

REPO = Path(__file__).resolve().parents[1]
DEFAULT_LOCK = REPO / "third_party" / "tools" / "tools.lock.json"
TOOLS = ("emsdk", "emdawnwebgpu") # the default set
NATIVE_TOOLS = ("dawn-native",)   # only by name
MARKER = ".archive-sha256"

# Emscripten finds this file by its place, two directories above its own. NODE_JS is left out: `node` from PATH.
EMSCRIPTEN_CONFIG = """\
import os
_emsdk = os.path.dirname(os.path.abspath(__file__)).replace(os.sep, '/')
LLVM_ROOT = _emsdk + '/upstream/bin'
BINARYEN_ROOT = _emsdk + '/upstream'
"""


def default_root(env: Mapping[str, str] = os.environ) -> Path:
    return Path(env.get("ENG_WEB_TOOLS_DIR") or REPO / "third_party" / "tools")


def fetch(entry: dict, root: Path, archive_dir: Path | None = None, download: Callable[[str, Path], None] = http_download,
          log: Callable[[str], None] = print) -> None:
    """Unpacks the directory entry["archive_root"] of the pinned archive to <root>/entry["dir"]."""
    sha = entry["sha256"]
    target = Path(root) / entry["dir"]
    marker = target / MARKER
    if marker.is_file() and marker.read_text(encoding="utf-8").strip() == sha:
        log(f"up to date: {target}")
        return

    archive = Path(archive_dir or Path(root) / "archives") / entry["url"].rsplit("/", 1)[-1]
    if not archive.is_file() or sha256_file(archive) != sha:
        archive.parent.mkdir(parents=True, exist_ok=True)
        part = archive.with_name(archive.name + ".part")
        log(f"downloading {entry['size'] / 1e6:.1f} MB: {entry['url']}")
        try:
            download(entry["url"], part)
            if (actual := sha256_file(part)) != sha:
                raise FetchError(f"sha256 mismatch for {entry['url']}: expected {sha}, got {actual}")
            os.replace(part, archive)
        finally:
            part.unlink(missing_ok=True)

    log(f"unpacking {archive}")
    tmp = target.with_name(target.name + ".tmp")
    rmtree_force(tmp)
    if archive.name.endswith(".tar.gz"):
        with tarfile.open(archive, "r:gz") as t:
            t.extractall(tmp, filter="data") # refuses a member outside of tmp
    else:
        with zipfile.ZipFile(archive) as z:
            z.extractall(tmp)
    rmtree_force(target)
    os.replace(tmp / entry["archive_root"], target)
    rmtree_force(tmp)
    marker.write_text(sha + "\n", encoding="utf-8") # last: an interrupted run unpacks again


def main(argv: list[str] | None = None, download: Callable[[str, Path], None] = http_download) -> int:
    ap = argparse.ArgumentParser(description="Fetch the pinned web toolchain", allow_abbrev=False)
    ap.add_argument("--only", choices=TOOLS + NATIVE_TOOLS)
    ap.add_argument("--root", type=Path, default=default_root())
    ap.add_argument("--archive-dir", type=Path)
    ap.add_argument("--lock", type=Path, default=DEFAULT_LOCK)
    args = ap.parse_args(argv)
    try:
        lock = json.loads(args.lock.read_text(encoding="utf-8"))
        for name in [args.only] if args.only else TOOLS:
            fetch(lock[name], args.root, args.archive_dir, download)
            if name == "emsdk":
                (args.root / "emsdk" / ".emscripten").write_text(EMSCRIPTEN_CONFIG, encoding="utf-8")
    except (FetchError, OSError, zipfile.BadZipFile, tarfile.TarError) as e:
        print(f"fetch_web_tools: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
