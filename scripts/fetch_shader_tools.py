"""Fetch / build the pinned offline shader toolchain (plan F1 Task 1).

Usage:
    python scripts/fetch_shader_tools.py [--only dxc|tint|all] [--verify] [--build-dir <dir>]

Everything is pinned in third_party/tools/tools.lock.json (committed; the rest of third_party/tools/
is git-ignored):
    dxc          official DirectXShaderCompiler release zip (tag + url + sha256)
                 -> third_party/tools/dxc/bin/x64/{dxc.exe,dxcompiler.dll,dxil.dll}
    dxc-linux    the Linux archive of the same release, used on Linux instead of "dxc" (plan F12 Task 3)
                 -> third_party/tools/dxc-linux/{bin/dxc,lib/libdxcompiler.so,lib/libdxil.so}
    dawn         Dawn repo + exact commit. Tint's CLI is built from it with only the SPIR-V reader and
                 the WGSL writer/reader (the WGSL reader is what lets `tint` validate WGSL). Dawn's own
                 sub-dependencies are taken from the DEPS file of that exact commit (only the ones the
                 Tint CLI build needs), so the Dawn commit pins them transitively.
                 -> third_party/tools/tint/tint.exe
    spirv-cross  commit used by cmake/Dependencies.cmake (FetchContent, library); not fetched here.

Not downloaded (found on the machine): spirv-val + glslangValidator from $VULKAN_SDK/Bin, fxc.exe from
Windows SDK 10.0.26100 (bin/x64).

Linux: shaderc compiles the spirv and msl targets only, so the tools are dxc-linux and spirv-val (from $VULKAN_SDK/bin or
PATH; Ubuntu package spirv-tools). Tint is not built there: --only tint is a usage error.

MAX_PATH (plan F2 Task 1): Dawn's source tree and MSBuild intermediates exceed 260 characters under a
deep checkout (MSB6003 DirectoryNotFoundException). The Dawn checkout + build therefore go to
--build-dir <dir> when given, or, when the repo path is longer than 40 characters, to the short
%LOCALAPPDATA%\\eng-tint-<sha8> (sha8 = sha256 of "<repo path>|<Dawn commit>", so every clone and pin has
its own CMake cache); the directory is printed. The built tint.exe is still copied to
third_party/tools/tint/. A failing step prints every output line matching "error" (case-insensitive),
then the last 30 lines, plus the path of the full log.

Idempotent:
  * dxc zip present with the pinned sha256 and extracted -> "up to date", no download;
  * a leftover .part download is deleted; a freshly downloaded zip with the wrong sha256 is deleted and
    the run fails with "sha256 mismatch";
  * tint.exe present and built from the pinned Dawn commit (marker file) -> "up to date", no git, no build.
--verify checks the pins and every tool without network access or building.

Exit codes: 0 ok, 1 fetch / verify failure, 2 usage error or a tool not found
("tool not found: <name> (run scripts/fetch_shader_tools.py)"). Stdlib only; needs git and CMake.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import zipfile
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Mapping, TextIO

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fetch_assets import FetchError, http_download, run_git, sha256_file  # noqa: E402  (reused F0 helpers)

REPO = Path(__file__).resolve().parents[1]
DEFAULT_ROOT = REPO / "third_party" / "tools"
WINDOWS_SDK_VERSION = "10.0.26100.0"
CMAKE_GENERATOR = "Visual Studio 18 2026"

# Dawn sub-dependencies needed by a Tint-CLI-only build (everything else in DEPS is skipped).
DAWN_DEPS = [
    "third_party/abseil-cpp",
    "third_party/spirv-headers/src",
    "third_party/spirv-tools/src",
    "third_party/jinja2",
    "third_party/markupsafe",
    "third_party/webgpu-headers/src",
]

# Tint CLI: SPIR-V reader + WGSL writer (+ WGSL reader for validation). Every Dawn backend, test,
# sample and other Tint reader/writer is off.
TINT_CMAKE_OPTIONS = [
    "-DCMAKE_CXX_FLAGS_INIT=/MP",  # parallel cl.exe inside each project; MSVC defaults are appended to _INIT
    "-DCMAKE_C_FLAGS_INIT=/MP",
    "-DTINT_BUILD_CMD_TOOLS=ON",
    "-DTINT_BUILD_SPV_READER=ON",
    "-DTINT_BUILD_WGSL_WRITER=ON",
    "-DTINT_BUILD_WGSL_READER=ON",
    "-DTINT_BUILD_SPV_WRITER=OFF",
    "-DTINT_BUILD_HLSL_WRITER=OFF",
    "-DTINT_BUILD_MSL_WRITER=OFF",
    "-DTINT_BUILD_GLSL_WRITER=OFF",
    "-DTINT_BUILD_GLSL_VALIDATOR=OFF",
    "-DTINT_BUILD_NULL_WRITER=OFF",
    "-DTINT_BUILD_IR_BINARY=OFF",
    "-DTINT_BUILD_TESTS=OFF",
    "-DTINT_BUILD_BENCHMARKS=OFF",
    "-DDAWN_FETCH_DEPENDENCIES=OFF",
    "-DDAWN_BUILD_SAMPLES=OFF",
    "-DDAWN_BUILD_TESTS=OFF",
    "-DDAWN_BUILD_BENCHMARKS=OFF",
    "-DDAWN_BUILD_PROTOBUF=OFF",
    "-DDAWN_BUILD_MONOLITHIC_LIBRARY=OFF",
    "-DDAWN_ENABLE_D3D11=OFF",
    "-DDAWN_ENABLE_D3D12=OFF",
    "-DDAWN_ENABLE_METAL=OFF",
    "-DDAWN_ENABLE_NULL=OFF",
    "-DDAWN_ENABLE_DESKTOP_GL=OFF",
    "-DDAWN_ENABLE_OPENGLES=OFF",
    "-DDAWN_ENABLE_VULKAN=OFF",
    "-DDAWN_ENABLE_WEBGPU_ON_WEBGPU=OFF",
    "-DDAWN_ENABLE_SPIRV_VALIDATION=OFF",
    "-DDAWN_USE_GLFW=OFF",
    "-DDAWN_USE_WINDOWS_UI=OFF",
]
TINT_TARGET = "tint_cmd_tint_cmd"


@dataclass(frozen=True)
class DxcBuild:
    name: str  # key in tools.lock.json and directory under third_party/tools
    exe: str
    files: tuple[str, ...]  # must be in the archive


DXC_BUILDS = {  # by sys.platform
    "win32": DxcBuild("dxc", "bin/x64/dxc.exe", ("bin/x64/dxc.exe", "bin/x64/dxcompiler.dll", "bin/x64/dxil.dll")),
    "linux": DxcBuild("dxc-linux", "bin/dxc", ("bin/dxc", "lib/libdxcompiler.so", "lib/libdxil.so")),
}
TOOL_NAMES = {"win32": ["dxc", "tint", "spirv-val", "glslangValidator", "fxc"], "linux": ["dxc", "spirv-val"]}

Runner = Callable[[list[str], Path], str]


class ToolNotFound(FetchError):
    def __init__(self, name: str, how: str = "run scripts/fetch_shader_tools.py"):
        super().__init__(f"tool not found: {name} ({how})")
        self.name = name


SHORT_PATH_LIMIT = 40  # repo paths longer than this build Dawn outside the repo (MAX_PATH)
_ERROR_LINE = re.compile("error", re.IGNORECASE)


def default_build_dir(repo: Path, dawn_commit: str, env: Mapping[str, str]) -> Path | None:
    """Short Dawn work dir for a long repo path, else None (in-repo layout). One dir per (repo, commit)."""
    if len(str(repo)) <= SHORT_PATH_LIMIT:
        return None
    base = env.get("LOCALAPPDATA") or env.get("TEMP") or env.get("TMP")
    if not base:
        raise FetchError("repo path is long (MAX_PATH) and LOCALAPPDATA is not set: pass --build-dir <short dir>")
    sha8 = hashlib.sha256(f"{Path(repo).resolve()}|{dawn_commit}".encode("utf-8")).hexdigest()[:8]
    return Path(base) / f"eng-tint-{sha8}"


def _log_name(args: list[str]) -> str:
    step = "build" if "--build" in args else "configure" if "-S" in args else "run"
    return f"{Path(args[0]).stem}-{step}.log"


def run_cmd(args: list[str], cwd: Path, log_path: Path | None = None, proc_run=subprocess.run) -> str:
    """Runs a build step; the full output always goes to `log_path` (default <cwd>/logs/<exe>-<step>.log).
    On failure the error lists every line matching 'error', then the last 30 lines and the log path."""
    log_path = Path(log_path) if log_path else Path(cwd) / "logs" / _log_name(args)
    proc = proc_run(args, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    output = (proc.stdout or "") + (proc.stderr or "")
    log_path.parent.mkdir(parents=True, exist_ok=True)
    log_path.write_text(output, encoding="utf-8")
    if proc.returncode != 0:
        lines = output.strip().splitlines()
        errors = [line for line in lines if _ERROR_LINE.search(line)]
        msg = f"{Path(args[0]).name} {' '.join(args[1:3])} ... failed ({proc.returncode})"
        if errors:
            msg += f"\nlines matching 'error' ({len(errors)}):\n" + "\n".join(errors)
        msg += "\nlast 30 lines:\n" + "\n".join(lines[-30:]) + f"\nfull log: {log_path}"
        raise FetchError(msg)
    return proc.stdout or ""


def find_cmake() -> str:
    # Prefer the official CMake install over other cmake.exe copies on PATH (e.g. Strawberry Perl's).
    official = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "CMake" / "bin" / "cmake.exe"
    if official.is_file():
        return str(official)
    found = shutil.which("cmake")
    if not found:
        raise ToolNotFound("cmake")
    return found


def _on_rm_error(func, path, exc) -> None:
    # Git pack/idx files are read-only on Windows: clear the flag and retry once.
    os.chmod(path, stat.S_IWRITE | stat.S_IREAD)
    func(path)


def rmtree_force(path: Path) -> None:
    """shutil.rmtree that also deletes read-only files (git objects on Windows). Missing path = no-op."""
    path = Path(path)
    if not path.exists():
        return
    if sys.version_info >= (3, 12):
        shutil.rmtree(path, onexc=_on_rm_error)
    else:  # pragma: no cover
        shutil.rmtree(path, onerror=lambda f, p, e: _on_rm_error(f, p, e[1]))


_DEP_RE = re.compile(r"'(?P<path>[^']+)'\s*:\s*\{\s*'url'\s*:\s*'(?P<url>[^'@]+)@(?P<sha>[0-9a-f]{40})'")


def parse_deps(deps_text: str, names: list[str]) -> dict[str, tuple[str, str]]:
    """Read pinned (url, commit) for `names` from a Dawn DEPS file (text parsing only; DEPS is never
    executed). `{var}` placeholders are expanded from its `vars` block."""
    variables = dict(re.findall(r"'(\w+)'\s*:\s*'(https?://[^']+)'", deps_text))
    found: dict[str, tuple[str, str]] = {}
    for m in _DEP_RE.finditer(deps_text):
        url = re.sub(r"\{(\w+)\}", lambda v: variables.get(v.group(1), v.group(0)), m.group("url"))
        found[m.group("path")] = (url, m.group("sha"))
    missing = [n for n in names if n not in found]
    if missing:
        raise FetchError(f"Dawn DEPS has no pinned entry for: {', '.join(missing)}")
    return {n: found[n] for n in names}


class ShaderToolsFetcher:
    def __init__(self, root: Path = DEFAULT_ROOT, lock_path: Path | None = None, git=run_git,
                 download=http_download, run: Runner = run_cmd, log: Callable[[str], None] = print,
                 env: Mapping[str, str] | None = None, cmake: str | None = None,
                 build_dir: Path | None = None, host: str = sys.platform):
        if host not in DXC_BUILDS:
            raise FetchError(f"no shader tools for the host '{host}' (only {', '.join(DXC_BUILDS)})")
        self.host = host
        self.dxc_build = DXC_BUILDS[host]
        self.root = Path(root)
        # Dawn checkout + build location (None: <root>/src/dawn and <root>/build/dawn).
        self.build_dir = Path(build_dir) if build_dir else None
        self.lock_path = Path(lock_path) if lock_path else self.root / "tools.lock.json"
        try:
            self.lock = json.loads(self.lock_path.read_text(encoding="utf-8"))
        except (OSError, ValueError) as e:
            raise FetchError(f"cannot read lock file '{self.lock_path}': {e}") from e
        self.git = git
        self.download = download
        self.run = run
        self.log = log
        self.env = os.environ if env is None else env
        self._cmake = cmake

    # --- DXC ------------------------------------------------------------------------------------

    @property
    def dxc_dir(self) -> Path:
        return self.root / self.dxc_build.name

    @property
    def dxc_exe(self) -> Path:
        return self.dxc_dir / self.dxc_build.exe

    def _dxc_paths(self) -> tuple[Path, Path]:
        url = self.lock[self.dxc_build.name]["url"]
        archive = self.root / "downloads" / url.rsplit("/", 1)[-1]
        return archive, archive.with_name(archive.name + ".part")

    def _dxc_extracted_ok(self, sha: str) -> bool:
        try:
            ok = (self.dxc_dir / ".archive-sha256").read_text(encoding="utf-8").strip() == sha
        except OSError:
            return False
        return ok and all((self.dxc_dir / n).is_file() for n in self.dxc_build.files)

    def _dxc_extract(self, archive: Path, sha: str) -> None:
        tmp = self.dxc_dir.with_name(self.dxc_build.name + ".tmp")
        rmtree_force(tmp)
        tmp.mkdir(parents=True)
        is_tar = archive.name.endswith(".tar.gz")
        with (tarfile.open(archive, "r:gz") if is_tar else zipfile.ZipFile(archive)) as z:
            names = z.getnames() if is_tar else z.namelist()
            missing = [n for n in self.dxc_build.files if n not in {name.removeprefix("./") for name in names}]
            if missing:
                rmtree_force(tmp)
                raise FetchError(f"dxc: archive '{archive.name}' has no {', '.join(missing)}")
            for name in names:
                target = (tmp / name).resolve()
                if not target.is_relative_to(tmp.resolve()):
                    raise FetchError(f"dxc: unsafe path in archive: {name}")
            if is_tar:
                z.extractall(tmp, filter="data")  # also refuses links that leave tmp; keeps the executable bit
            else:
                z.extractall(tmp)
        (tmp / ".archive-sha256").write_text(sha + "\n", encoding="utf-8")
        rmtree_force(self.dxc_dir)
        os.replace(tmp, self.dxc_dir)

    def dxc(self, verify: bool = False) -> None:
        entry = self.lock[self.dxc_build.name]
        tag, url, sha = entry["tag"], entry["url"], entry["sha256"].lower()
        archive, part = self._dxc_paths()
        if part.exists() and not verify:
            self.log(f"dxc: removing partial download '{part.name}'")
            part.unlink()
        if archive.exists():
            actual = sha256_file(archive)
            if actual == sha:
                if self._dxc_extracted_ok(sha):
                    self.log(f"dxc: up to date ({tag}, {self.dxc_exe})")
                    return
                if verify:
                    raise FetchError(f"dxc: archive ok but not extracted in '{self.dxc_dir}'")
                self._dxc_extract(archive, sha)
                self.log(f"dxc: extracted {tag}")
                return
            if verify:
                raise FetchError(f"dxc: sha256 mismatch for '{archive.name}': expected {sha}, got {actual}")
            self.log(f"dxc: '{archive.name}' has sha256 {actual}, expected {sha}; downloading again")
            archive.unlink()
        elif verify:
            raise FetchError(f"dxc: '{archive}' missing")

        archive.parent.mkdir(parents=True, exist_ok=True)
        self.log(f"dxc: downloading {url}")
        try:
            self.download(url, part)
        except Exception:
            part.unlink(missing_ok=True)
            raise
        actual = sha256_file(part)
        if actual != sha:
            part.unlink()
            raise FetchError(f"dxc: sha256 mismatch for '{archive.name}': expected {sha}, got {actual}")
        os.replace(part, archive)
        self._dxc_extract(archive, sha)
        self.log(f"dxc: {tag} -> {self.dxc_exe}")

    # --- Tint (built from Dawn) -----------------------------------------------------------------

    @property
    def tint_dir(self) -> Path:
        return self.root / "tint"

    @property
    def dawn_src(self) -> Path:
        return self.build_dir / "dawn" if self.build_dir else self.root / "src" / "dawn"

    @property
    def dawn_build(self) -> Path:
        return self.build_dir / "b" if self.build_dir else self.root / "build" / "dawn"

    def _tint_marker(self) -> Path:
        return self.tint_dir / ".dawn-commit"

    def _tint_ok(self, commit: str) -> bool:
        try:
            marker = self._tint_marker().read_text(encoding="utf-8").strip()
        except OSError:
            return False
        return marker == commit and (self.tint_dir / "tint.exe").is_file()

    def _checkout(self, d: Path, repo: str, commit: str) -> None:
        """Shallow checkout of exactly `commit` into `d` (reused when already there)."""
        def head() -> str | None:
            if not (d / ".git").exists():
                return None
            try:
                top = self.git(["rev-parse", "--show-toplevel"], d).strip()
                if Path(top).resolve() != d.resolve():
                    return None
                return self.git(["rev-parse", "HEAD"], d).strip()
            except FetchError:
                return None

        if head() == commit:
            return
        if d.exists():
            rmtree_force(d)
        d.mkdir(parents=True)
        self.git(["init", "-q"], d)
        self.git(["remote", "add", "origin", repo], d)
        self.git(["fetch", "-q", "--depth", "1", "origin", commit], d)
        self.git(["checkout", "-q", "--force", "--detach", "FETCH_HEAD"], d)
        got = head()
        if got != commit:
            raise FetchError(f"checkout of {repo} ended at {got}, expected {commit}")

    def tint(self, verify: bool = False) -> None:
        entry = self.lock["dawn"]
        repo, commit = entry["repo"], entry["commit"]
        if self._tint_ok(commit):
            self.log(f"tint: up to date (Dawn {commit}, {self.tint_dir / 'tint.exe'})")
            return
        if verify:
            raise FetchError(f"tint: '{self.tint_dir / 'tint.exe'}' not built from Dawn {commit}")

        if self.build_dir:
            self.log(f"tint: Dawn work dir (short path, MAX_PATH): {self.build_dir}")
        self.log(f"tint: checking out Dawn {commit} (shallow) ...")
        self._checkout(self.dawn_src, repo, commit)
        deps = parse_deps((self.dawn_src / "DEPS").read_text(encoding="utf-8"), DAWN_DEPS)
        for path, (url, sha) in deps.items():
            self.log(f"tint: dependency {path} @ {sha}")
            self._checkout(self.dawn_src / path, url, sha)

        cmake = self._cmake or find_cmake()
        self.log("tint: configuring (Tint CLI only) ...")
        work = self.dawn_build.parent
        work.mkdir(parents=True, exist_ok=True)
        self.run([cmake, "-S", str(self.dawn_src), "-B", str(self.dawn_build), "-G", CMAKE_GENERATOR,
                  "-A", "x64", *TINT_CMAKE_OPTIONS], work)
        self.log("tint: building Release (takes a while) ...")
        self.run([cmake, "--build", str(self.dawn_build), "--config", "Release", "--target", TINT_TARGET,
                  "--parallel"], work)
        built = self.dawn_build / "Release" / "tint.exe"
        if not built.is_file():
            raise FetchError(f"tint: build finished but '{built}' does not exist")
        self.tint_dir.mkdir(parents=True, exist_ok=True)
        shutil.copy2(built, self.tint_dir / "tint.exe")
        self._tint_marker().write_text(commit + "\n", encoding="utf-8")
        self.log(f"tint: Dawn {commit} -> {self.tint_dir / 'tint.exe'}")

    # --- tool lookup ----------------------------------------------------------------------------

    def tool(self, name: str) -> Path:
        """Absolute path of a toolchain executable, or ToolNotFound. dxc and tint come only from
        third_party/tools (never the Vulkan SDK's dxc.exe)."""
        candidates: list[Path] = []
        if name not in TOOL_NAMES[self.host]:
            raise ToolNotFound(name, f"not used on {self.host}")
        if name == "dxc":
            candidates = [self.dxc_exe]
        elif name == "tint":
            candidates = [self.tint_dir / "tint.exe"]
        elif name == "spirv-val" and self.host == "linux":
            sdk = self.env.get("VULKAN_SDK")
            found = shutil.which(name, path=self.env.get("PATH", ""))
            candidates = [Path(sdk) / "bin" / name] if sdk else []
            candidates += [Path(found)] if found else []
        elif name in ("spirv-val", "glslangValidator"):
            sdk = self.env.get("VULKAN_SDK")
            if sdk:
                candidates = [Path(sdk) / "Bin" / f"{name}.exe", Path(sdk) / "bin" / name]
        elif name == "fxc":
            kits = self.env.get("ENG_WINDOWS_KITS",
                                str(Path(self.env.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Windows Kits" / "10"))
            candidates = [Path(kits) / "bin" / WINDOWS_SDK_VERSION / "x64" / "fxc.exe"]
        else:
            raise ToolNotFound(name)
        for c in candidates:
            if c.is_file():
                return c
        if name == "spirv-val" and self.host == "linux":
            raise ToolNotFound(name, "install the package spirv-tools, or set VULKAN_SDK")
        raise ToolNotFound(name)


def main(argv: list[str] | None = None, fetcher_factory: Callable[..., ShaderToolsFetcher] | None = None,
         stderr: TextIO | None = None) -> int:
    err = stderr or sys.stderr
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--only", choices=["dxc", "tint", "all"], default="all", help="fetch/build only one item")
    ap.add_argument("--verify", action="store_true", help="check pins and tools only; no network, no build")
    ap.add_argument("--build-dir", type=Path,
                    help="Dawn checkout + build directory (default: in-repo, or %%LOCALAPPDATA%%\\eng-tint-<sha8> "
                         f"when the repo path is longer than {SHORT_PATH_LIMIT} characters)")
    try:
        args = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    try:
        build_dir = args.build_dir
        if build_dir is None and fetcher_factory is None and sys.platform == "win32":
            lock = json.loads((DEFAULT_ROOT / "tools.lock.json").read_text(encoding="utf-8"))
            build_dir = default_build_dir(REPO, lock["dawn"]["commit"], os.environ)
        f = (fetcher_factory or ShaderToolsFetcher)(build_dir=build_dir)
        if args.only == "tint" and "tint" not in TOOL_NAMES[f.host]:
            print(f"fetch_shader_tools: tint is not built on {f.host} (shaderc compiles spirv and msl only there)", file=err)
            return 2
        names = TOOL_NAMES[f.host] if args.only == "all" else [args.only]
        if args.verify:  # presence first: a missing tool is "tool not found" (exit 2), not a pin error
            for name in names:
                f.tool(name)
        if "dxc" in names:
            f.dxc(verify=args.verify)
        if "tint" in names:
            f.tint(verify=args.verify)
        for name in names:
            f.log(f"{name}: {f.tool(name)}")
    except ToolNotFound as e:
        print(f"fetch_shader_tools: {e}", file=err)
        return 2
    except FetchError as e:
        print(f"fetch_shader_tools: {e}", file=err)
        return 1
    except (OSError, ValueError, KeyError) as e:
        print(f"fetch_shader_tools: IO / network / lock error: {e}", file=err)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
