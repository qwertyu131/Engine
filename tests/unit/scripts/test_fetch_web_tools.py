"""Tests for scripts/fetch_web_tools.py (stdlib unittest; the network is replaced).

Run: python -m unittest tests/unit/scripts/test_fetch_web_tools.py
"""
from __future__ import annotations

import hashlib
import io
import json
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "scripts"))
from fetch_web_tools import EMSCRIPTEN_CONFIG, FetchError, default_root, fetch, main  # noqa: E402

LOCK = json.loads((REPO / "third_party" / "tools" / "tools.lock.json").read_text(encoding="utf-8"))


def make_zip(files: dict[str, str]) -> bytes:
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w") as z:
        for name, text in files.items():
            z.writestr(name, text)
    return data.getvalue()


def make_tar_gz(files: dict[str, str]) -> bytes:
    data = io.BytesIO()
    with tarfile.open(fileobj=data, mode="w:gz") as t:
        for name, text in files.items():
            info = tarfile.TarInfo(name)
            info.size = len(text)
            t.addfile(info, io.BytesIO(text.encode()))
    return data.getvalue()


DATA = make_zip({"install/bin/tool.txt": "tool", "install/lib/a.txt": "a"})


def entry(**change) -> dict:
    return {"url": "https://example.invalid/pkg/tool.zip", "size": len(DATA), "sha256": hashlib.sha256(DATA).hexdigest(),
            "licence": "MIT", "version": "1", "archive_root": "install", "dir": "sdk/upstream", **change}


def fake_download(data: bytes):
    def download(url, path):
        Path(path).write_bytes(data)
    return download


def forbidden(url, path):
    raise AssertionError(f"download of {url}")


class FetchWebToolsTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        self.good = entry()

    def test_wrong_hash_is_deleted_and_fails(self):
        with self.assertRaisesRegex(FetchError, "sha256 mismatch"):
            fetch(entry(sha256="0" * 64), root=self.tmp, download=fake_download(b"zip"))
        self.assertEqual([p for p in self.tmp.rglob("*") if p.is_file()], [])

    def test_unpacks_the_archive_root(self):
        fetch(self.good, root=self.tmp, download=fake_download(DATA))
        self.assertEqual((self.tmp / "sdk" / "upstream" / "bin" / "tool.txt").read_text(), "tool")
        self.assertFalse((self.tmp / "sdk" / "upstream" / "install").exists())

    def test_unpacks_a_tar_gz_archive(self):
        data = make_tar_gz({"Dawn-x/lib/webgpu.lib": "lib", "Dawn-x/include/webgpu.h": "h"})
        fetch(entry(url="https://example.invalid/Dawn-x.tar.gz", size=len(data), sha256=hashlib.sha256(data).hexdigest(),
                    archive_root="Dawn-x", dir="dawn-native"), root=self.tmp, download=fake_download(data))
        self.assertEqual((self.tmp / "dawn-native" / "lib" / "webgpu.lib").read_text(), "lib")

    def test_a_tar_archive_cannot_write_outside_its_directory(self):
        data = make_tar_gz({"Dawn-x/a.txt": "a", "../outside.txt": "x"})
        with self.assertRaises((tarfile.TarError, OSError)):
            fetch(entry(url="https://example.invalid/Dawn-x.tar.gz", sha256=hashlib.sha256(data).hexdigest(),
                        archive_root="Dawn-x", dir="tools/dawn-native"), root=self.tmp, download=fake_download(data))
        self.assertEqual(list(self.tmp.rglob("outside.txt")), [])

    def test_the_default_set_has_no_native_library(self):
        """The Dawn library is a test tool of the WebGPU backend: only --only dawn-native fetches it."""
        lock = self.tmp / "lock.json"
        lock.write_text(json.dumps({"emsdk": entry(dir="emsdk/upstream"), "emdawnwebgpu": entry(dir="port"),
                                    "dawn-native": entry(dir="dawn-native")}), encoding="utf-8")
        args = ["--root", str(self.tmp / "tools"), "--lock", str(lock)]
        self.assertEqual(main(args, download=fake_download(DATA)), 0)
        self.assertFalse((self.tmp / "tools" / "dawn-native").exists())
        self.assertEqual(main([*args, "--only", "dawn-native"], download=forbidden), 0) # the archive of the others
        self.assertTrue((self.tmp / "tools" / "dawn-native" / "bin" / "tool.txt").is_file())

    def test_second_run_is_offline(self):
        fetch(self.good, root=self.tmp, download=fake_download(DATA))
        fetch(self.good, root=self.tmp, download=forbidden)  # raises when called

    def test_an_unpacked_tool_does_not_need_its_archive(self):
        fetch(self.good, root=self.tmp, download=fake_download(DATA))
        (self.tmp / "archives" / "tool.zip").unlink()
        fetch(self.good, root=self.tmp, download=forbidden)

    def test_archive_dir_is_used_after_the_hash_check(self):
        kept = self.tmp / "kept"
        kept.mkdir()
        (kept / "tool.zip").write_bytes(DATA)
        fetch(self.good, root=self.tmp / "a", archive_dir=kept, download=forbidden)
        self.assertTrue((self.tmp / "a" / "sdk" / "upstream" / "bin" / "tool.txt").is_file())
        self.assertFalse((self.tmp / "a" / "archives").exists())
        (kept / "tool.zip").write_bytes(b"damaged")
        fetch(self.good, root=self.tmp / "b", archive_dir=kept, download=fake_download(DATA))
        self.assertEqual((kept / "tool.zip").read_bytes(), DATA)

    def test_a_new_pin_replaces_the_old_files(self):
        fetch(self.good, root=self.tmp, download=fake_download(DATA))
        new = make_zip({"install/bin/new.txt": "new"})
        fetch(entry(url="https://example.invalid/tool-2.zip", sha256=hashlib.sha256(new).hexdigest()), root=self.tmp,
              download=fake_download(new))
        self.assertEqual([p.name for p in (self.tmp / "sdk" / "upstream" / "bin").iterdir()], ["new.txt"])

    def test_lock_entries_are_complete(self):
        for name in ("emsdk", "emdawnwebgpu", "dawn-native"):
            self.assertLessEqual({"url", "size", "sha256", "licence"}, LOCK[name].keys())

    def test_command_line_writes_the_emscripten_config_and_keeps_the_archives(self):
        lock = self.tmp / "lock.json"
        lock.write_text(json.dumps({"emsdk": entry(dir="emsdk/upstream")}), encoding="utf-8")
        args = ["--root", str(self.tmp / "tools"), "--lock", str(lock), "--only", "emsdk"]
        self.assertEqual(main(args, download=fake_download(DATA)), 0)
        self.assertEqual((self.tmp / "tools" / "emsdk" / ".emscripten").read_text(encoding="utf-8"), EMSCRIPTEN_CONFIG)
        self.assertTrue((self.tmp / "tools" / "archives" / "tool.zip").is_file())
        lock.write_text(json.dumps({"emsdk": entry(dir="emsdk/upstream", sha256="0" * 64)}), encoding="utf-8")
        self.assertEqual(main(args, download=fake_download(b"zip")), 1)

    def test_root_is_the_shared_directory_when_it_is_set(self):
        self.assertEqual(default_root({}), REPO / "third_party" / "tools")
        self.assertEqual(default_root({"ENG_WEB_TOOLS_DIR": str(self.tmp)}), self.tmp)


if __name__ == "__main__":
    unittest.main()
