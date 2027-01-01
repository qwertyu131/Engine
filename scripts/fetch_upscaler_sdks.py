"""Fetch the optional upscaler SDKs (plan F9 Task 1): AMD FSR SDK, NVIDIA DLSS, Intel XeSS.

Usage:
    python scripts/fetch_upscaler_sdks.py --list
    python scripts/fetch_upscaler_sdks.py --sdk fsr|dlss|xess --accept-license <licence id> [--with-dev-dll]
    python scripts/fetch_upscaler_sdks.py --pin --sdk <name> --accept-license <licence id> [--with-dev-dll]
    python scripts/fetch_upscaler_sdks.py --verify [--sdk <name>]

The SDKs are not part of this repository and their licences are accepted by a person, one by one. Without
--accept-license <licence id> the script prints the address of the licence and the size, downloads nothing and exits 2.
docs/upscaler-sdks.md says what each licence asks for.

Everything is pinned in scripts/upscaler_sdks.lock.json; the files go to the git-ignored
third_party/tools/upscalers/{fsr,dlss,xess}/{include,lib,bin}, the licence text next to them. Per SDK:
    files[]     url (at a commit; XeSS: the release asset), size, blob (git blob id), sha256, dest. sha256 null = not pinned
                yet, a fetch refuses it. "dev": only with --with-dev-dll. "extract": a zip, member (a file, a pattern, or
                a directory with a final "/") -> dest.
    listings[]  only before the pin: GitHub directory listings at the commit (url), the address of the files in them (raw),
                dest, and names (name -> size or null; null = every .h and .hpp, subdirectories included).
--pin replaces the listings by files, downloads every file without sha256, checks size and blob id, installs the files and
writes the sha256 values into the lock file, which is then committed. After any failure the lock file is unchanged.
--verify hashes the installed files, without network access. It fails when an SDK is missing, incomplete or changed;
cmake/Upscalers.cmake asks this script, so "verified" means the same there.

Other options: --root <dir>, --lock <file> (tests).
Exit codes: 0 ok, 1 fetch / verify failure, 2 usage error or licence not accepted. Stdlib only.
"""
from __future__ import annotations

import argparse
import fnmatch
import hashlib
import json
import os
import sys
import zipfile
from pathlib import Path, PurePosixPath
from urllib.error import URLError

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fetch_assets import FetchError, http_download, sha256_file  # noqa: E402

REPO = Path(__file__).resolve().parents[1]
DEFAULT_ROOT = REPO / "third_party" / "tools" / "upscalers"
DEFAULT_LOCK = REPO / "scripts" / "upscaler_sdks.lock.json"
SDKS = ("fsr", "dlss", "xess")


class NotFetched(FetchError):
    pass


def lock_text(lock: dict) -> str:
    return json.dumps(lock, indent=2, ensure_ascii=False) + "\n"


def git_blob_id(path: Path) -> str:
    data = path.read_bytes()
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def zip_members(archive: Path, rules: dict[str, str]) -> dict[str, str]:
    """Member name -> dest for the members that `rules` name. One directory around the whole archive is ignored."""
    with zipfile.ZipFile(archive) as z:
        names = [n for n in z.namelist() if not n.endswith("/")]
    tops = {n.split("/", 1)[0] + "/" for n in names}
    skip = len(tops.copy().pop()) if len(tops) == 1 and all("/" in n for n in names) else 0
    found: dict[str, str] = {}
    for rule, dest in rules.items():
        if rule.endswith("/"):
            hits = {n: dest + n[skip + len(rule):] for n in names if n[skip:].startswith(rule)}
        else:
            hits = {n: dest + PurePosixPath(n).name if dest.endswith("/") else dest for n in names
                    if n[skip:].count("/") == rule.count("/") and fnmatch.fnmatchcase(n[skip:], rule)}
        if not hits:
            raise FetchError(f"archive '{archive.name}' has no {rule}")
        found.update(hits)
    return found


class SdkFetcher:
    def __init__(self, root: Path = DEFAULT_ROOT, lock_path: Path = DEFAULT_LOCK, download=http_download, log=print):
        self.root = Path(root)
        self.lock_path = Path(lock_path)
        self.download = download
        self.log = log
        try:
            self.lock = json.loads(self.lock_path.read_text(encoding="utf-8"))
        except (OSError, ValueError) as e:
            raise FetchError(f"cannot read lock file '{self.lock_path}': {e}") from e

    def files(self, sdk: str, dev: bool) -> list[dict]:
        return [f for f in self.lock[sdk]["files"] if dev or not f.get("dev")]

    def path(self, sdk: str, dest: str) -> Path:
        parts = dest.split("/")
        if parts[0] != sdk or len(parts) < 2 or any(p in ("", ".", "..") or "\\" in p or ":" in p for p in parts):
            raise FetchError(f"{sdk}: unsafe path '{dest}'")
        return self.root.joinpath(*parts)

    def size_text(self, sdk: str, dev: bool) -> str:
        text = f"{sum(f['size'] for f in self.files(sdk, dev))} bytes"
        return text + " and a few small text files (headers, licence)" if self.lock[sdk].get("listings") else text

    def _download(self, sdk: str, f: dict) -> Path:
        """The file as <dest>.part, checked against every pin the entry has."""
        dest = self.path(sdk, f["dest"])
        part = dest.with_name(dest.name + ".part")
        dest.parent.mkdir(parents=True, exist_ok=True)
        self.log(f"{sdk}: downloading {f['url']}")
        try:
            try:
                self.download(f["url"], part)
            except (URLError, OSError) as e:
                raise FetchError(f"{sdk}: {f['url']}: {e}") from e
            for what, expected, actual in (("sha256", f.get("sha256"), lambda: sha256_file(part)),
                                           ("size", f.get("size"), lambda: part.stat().st_size),
                                           ("blob id", f.get("blob"), lambda: git_blob_id(part))):
                if expected is not None and (got := actual()) != expected:
                    raise FetchError(f"{sdk}: {what} mismatch for '{f['dest']}': expected {expected}, got {got}")
        except BaseException:
            part.unlink(missing_ok=True)
            raise
        return part

    # --- fetch ------------------------------------------------------------------------------------

    def _file_ok(self, sdk: str, f: dict) -> bool:
        path = self.path(sdk, f["dest"])
        return path.is_file() and sha256_file(path) == f["sha256"]

    def _changed_members(self, sdk: str, f: dict) -> dict[str, Path]:
        """Members of the archive `f` whose extracted file is missing or different."""
        archive = self.path(sdk, f["dest"])
        members = {m: self.path(sdk, d) for m, d in zip_members(archive, f["extract"]).items()}
        with zipfile.ZipFile(archive) as z:
            return {m: p for m, p in members.items() if not p.is_file() or p.read_bytes() != z.read(m)}

    def fetch(self, sdk: str, dev: bool = False) -> None:
        files = self.files(sdk, dev)
        for f in files:
            self.path(sdk, f["dest"])
        self._require_pins(sdk, files)
        news = 0
        for f in files:
            if not self._file_ok(sdk, f):
                self.path(sdk, f["dest"]).unlink(missing_ok=True)
                os.replace(self._download(sdk, f), self.path(sdk, f["dest"]))
                news += 1
            if "extract" in f:
                changed = self._changed_members(sdk, f)
                with zipfile.ZipFile(self.path(sdk, f["dest"])) as z:
                    for member, path in changed.items():
                        path.parent.mkdir(parents=True, exist_ok=True)
                        path.write_bytes(z.read(member))
                news += len(changed)
        self.log(f"{sdk}: {'fetched' if news else 'up to date'} ({self.lock[sdk]['version']}, {self.root / sdk})")

    def _require_pins(self, sdk: str, files: list[dict]) -> None:
        missing = [f["dest"] for f in files if not f.get("sha256")]
        missing += [entry["dest"] for entry in self.lock[sdk].get("listings", [])]
        if missing:
            raise FetchError(f"{sdk}: no sha256 in '{self.lock_path.name}' for {', '.join(missing)}: run once with --pin")

    # --- verify -----------------------------------------------------------------------------------

    def verify(self, sdk: str) -> None:
        if not any(p.is_file() for p in (self.root / sdk).rglob("*")):
            raise NotFetched(f"{sdk}: not fetched")
        files = [f for f in self.files(sdk, True) if not f.get("dev") or self.path(sdk, f["dest"]).exists()]
        self._require_pins(sdk, files)
        for f in files:
            path = self.path(sdk, f["dest"])
            if not path.is_file():
                raise FetchError(f"{sdk}: '{f['dest']}' is missing")
            if (got := sha256_file(path)) != f["sha256"]:
                raise FetchError(f"{sdk}: sha256 mismatch for '{f['dest']}': expected {f['sha256']}, got {got}")
            if "extract" in f and (changed := self._changed_members(sdk, f)):
                raise FetchError(f"{sdk}: missing or changed: {', '.join(sorted(p.name for p in changed.values()))}")
        self.log(f"{sdk}: verified ({self.lock[sdk]['version']})")

    # --- pin --------------------------------------------------------------------------------------

    def _listed(self, sdk: str, listing: dict) -> list[dict]:
        """The file entries that a directory listing of the GitHub contents API gives."""
        tmp = self._download(sdk, {"url": listing["url"], "dest": f"{sdk}/listing.json"})
        try:
            items = json.loads(tmp.read_text(encoding="utf-8"))
        except ValueError as e:
            raise FetchError(f"{sdk}: {listing['url']}: {e}") from e
        finally:
            tmp.unlink()
        if not isinstance(items, list):
            raise FetchError(f"{sdk}: {listing['url']} is not a directory listing")
        names, found = listing["names"], []
        for item in items:
            name = item["name"]
            if item["type"] == "dir" and names is None:
                url, query = listing["url"].split("?", 1)
                found += self._listed(sdk, {"url": f"{url}/{name}?{query}", "raw": f"{listing['raw']}{name}/",
                                            "dest": f"{listing['dest']}{name}/", "names": None})
            elif item["type"] == "file" and (name in names if names is not None else name.endswith((".h", ".hpp"))):
                size = (names or {}).get(name)
                if size is not None and size != item["size"]:
                    raise FetchError(f"{sdk}: size mismatch for '{name}': expected {size}, listed {item['size']}")
                found.append({"url": listing["raw"] + name, "size": item["size"], "blob": item["sha"], "sha256": None,
                              "dest": listing["dest"] + name})
        missing = set(names or {}) - {PurePosixPath(f["dest"]).name for f in found}
        if missing or not found:
            raise FetchError(f"{sdk}: {listing['url']} does not list {', '.join(sorted(missing)) or 'any header'}")
        return found

    def pin(self, sdk: str, dev: bool = False) -> None:
        entry = self.lock[sdk]
        listed = [f for listing in entry.get("listings", []) for f in self._listed(sdk, listing)]
        pending = [f for f in self.files(sdk, dev) + listed if not f["sha256"]]
        if not pending:
            self.log(f"{sdk}: nothing to pin")
            return
        for f in pending:
            self.path(sdk, f["dest"])
        parts: list[tuple[Path, dict]] = []
        try:
            for f in pending:
                parts.append((self._download(sdk, f), f))
            for part, f in parts:
                f["sha256"] = sha256_file(part)
            for part, f in parts:
                os.replace(part, self.path(sdk, f["dest"]))
        finally:
            for part, _ in parts:
                part.unlink(missing_ok=True)
        entry["files"] += listed
        entry.pop("listings", None)
        tmp = self.lock_path.with_name(self.lock_path.name + ".tmp")
        tmp.write_text(lock_text(self.lock), encoding="utf-8", newline="\n")
        os.replace(tmp, self.lock_path)
        self.log(f"{sdk}: pinned {len(pending)} files in '{self.lock_path}'")


def list_sdks(fetcher: SdkFetcher) -> None:
    fetcher_log, fetcher.log = fetcher.log, lambda _: None
    for sdk in SDKS:
        entry = fetcher.lock[sdk]
        try:
            fetcher.verify(sdk)
            state = "fetched"
        except FetchError as e:
            state = str(e).removeprefix(f"{sdk}: ")
        fetcher_log(f"{sdk}  {entry['version']}  licence {entry['licence']}  {entry['licenceUrl']}  "
                    f"{fetcher.size_text(sdk, False)}  [{state}]")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Fetch the optional upscaler SDKs. See the head of this file.")
    action = ap.add_mutually_exclusive_group()
    action.add_argument("--list", action="store_true", help="versions, licences, sizes and state")
    action.add_argument("--verify", action="store_true", help="hash the installed files, no network")
    action.add_argument("--pin", action="store_true", help="download once and write the sha256 values into the lock file")
    ap.add_argument("--sdk", choices=SDKS)
    ap.add_argument("--accept-license", metavar="ID", help="you have read this licence and accept it")
    ap.add_argument("--with-dev-dll", action="store_true", help="dlss: also the development DLL (it has a watermark)")
    ap.add_argument("--root", type=Path, default=DEFAULT_ROOT, help=argparse.SUPPRESS)
    ap.add_argument("--lock", type=Path, default=DEFAULT_LOCK, help=argparse.SUPPRESS)
    args = ap.parse_args(argv)
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="backslashreplace")
    if not (args.list or args.verify or args.sdk):
        ap.error("--sdk, --list or --verify is needed")
    if args.with_dev_dll and args.sdk != "dlss":
        ap.error("--with-dev-dll is for --sdk dlss")
    try:
        fetcher = SdkFetcher(args.root, args.lock)
        if args.list:
            list_sdks(fetcher)
            return 0
        if args.verify:
            failed = False
            for sdk in (args.sdk,) if args.sdk else SDKS:
                try:
                    fetcher.verify(sdk)
                except FetchError as e:
                    failed = True
                    print(e, file=sys.stderr)
            return 1 if failed else 0
        entry = fetcher.lock[args.sdk]
        if args.accept_license != entry["licence"]:
            print(f"{args.sdk} {entry['version']}: nothing was downloaded. Read the licence first:\n"
                  f"  {entry['licenceUrl']}\n"
                  f"  size: {fetcher.size_text(args.sdk, args.with_dev_dll)}\n"
                  f"If you accept it, add: --accept-license {entry['licence']}")
            return 2
        print(f"{args.sdk}: licence '{entry['licence']}' accepted with --accept-license")
        (fetcher.pin if args.pin else fetcher.fetch)(args.sdk, args.with_dev_dll)
        return 0
    except (FetchError, OSError, zipfile.BadZipFile) as e:
        print(f"fetch_upscaler_sdks: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
