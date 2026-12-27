"""Tests for scripts/fetch_upscaler_sdks.py and cmake/Upscalers.cmake (plan F9 Task 1).

Everything runs against made-up files on a local HTTP server; no file of a real SDK is touched and there is no network.
"""
from __future__ import annotations

import hashlib
import http.server
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SCRIPT = REPO / "scripts" / "fetch_upscaler_sdks.py"
LOCK = REPO / "scripts" / "upscaler_sdks.lock.json"
sys.path.insert(0, str(REPO / "scripts"))

import fetch_upscaler_sdks as fus  # noqa: E402
from fetch_shader_tools import find_cmake  # noqa: E402

COMMIT = "1" * 40
FSR, DLSS, XESS = "amd-fidelityfx-sdk-2.4", "nvidia-rtx-sdks-2024-03-14", "intel-simplified-2022-10"
DLSS_DLL, DLSS_DEV, DLSS_LIB, DLSS_LIB_DBG = b"rel dll", b"dev dll", b"lib", b"dbg lib"
HEADERS = {"nvsdk_ngx.h": b"// ngx\n", "nvsdk_ngx_defs.h": b"// defs\n", "extra.txt": b"not asked for"}


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def blob(data: bytes) -> str:
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def make_zip(prefix: str = "") -> bytes:
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        for name, data in {"inc/xess/xess.h": b"// xess", "inc/xess/xess_vk.h": b"// vk", "inc/xell/xell.h": b"no",
                           "bin/libxess.dll": b"xess dll", "bin/libxess_fg.dll": b"no", "LICENSE.txt": b"terms"}.items():
            z.writestr(prefix + name, data)
    return buf.getvalue()


class Server(http.server.ThreadingHTTPServer):
    """Serves `files` (path without the query -> bytes) and records every request."""

    def __init__(self):
        self.files: dict[str, bytes] = {}
        self.requests: list[str] = []
        super().__init__(("127.0.0.1", 0), Handler)
        self.base = f"http://127.0.0.1:{self.server_address[1]}"
        self.thread = threading.Thread(target=self.serve_forever, daemon=True)
        self.thread.start()

    def close(self) -> None:
        self.shutdown()
        self.thread.join()
        self.server_close()


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):  # noqa: N802
        self.server.requests.append(self.path)
        data = self.server.files.get(self.path.split("?")[0])
        self.send_response(200 if data is not None else 404)
        self.send_header("Content-Length", str(len(data or b"")))
        self.end_headers()
        self.wfile.write(data or b"")

    def log_message(self, *args):
        pass


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix="eng-ups-")) / "ç ğ test"
        self.tmp.mkdir()
        self.addCleanup(shutil.rmtree, self.tmp.parent, ignore_errors=True)
        self.server = Server()
        self.addCleanup(self.server.close)
        self.root = self.tmp / "upscalers"
        self.lock_path = self.tmp / "lock.json"
        self.write_lock(self.lock())

    def file(self, path: str, data: bytes, dest: str, pinned: bool = True, **extra) -> dict:
        self.server.files["/" + path] = data
        return {"url": f"{self.server.base}/{path}", "size": len(data), "blob": blob(data),
                "sha256": sha256(data) if pinned else None, "dest": dest, **extra}

    def lock(self, pinned: bool = True) -> dict:
        entry = {"version": "9", "commit": COMMIT, "licence": DLSS, "licenceUrl": "https://example.invalid/LICENSE.txt"}
        dlss = {**entry, "files": [
            self.file("rel/nvngx_dlss.dll", DLSS_DLL, "dlss/bin/nvngx_dlss.dll", pinned),
            self.file("lib/nvsdk_ngx_d.lib", DLSS_LIB, "dlss/lib/nvsdk_ngx_d.lib", pinned),
            self.file("lib/nvsdk_ngx_d_dbg.lib", DLSS_LIB_DBG, "dlss/lib/nvsdk_ngx_d_dbg.lib", pinned),
            self.file("dev/nvngx_dlss.dll", DLSS_DEV, "dlss/bin/dev/nvngx_dlss.dll", pinned, dev=True)]}
        fsr = {**entry, "licence": FSR, "files": [
            self.file(f"signedbin/{n}", n.encode(), f"fsr/bin/{n}", pinned) for n in
            ("amd_fidelityfx_upscaler_dx12.dll", "amd_fidelityfx_upscaler_vk.dll", "amd_fidelityfx_loader_dx12.dll",
             "amd_fidelityfx_loader_vk.dll")]}
        data = make_zip()
        self.server.files["/xess.zip"] = data
        xess = {**entry, "licence": XESS, "files": [
            {"url": f"{self.server.base}/xess.zip", "size": len(data), "sha256": sha256(data),
             "dest": "xess/downloads/xess.zip",
             "extract": {"inc/xess/": "xess/include/xess/", "bin/libxess.dll": "xess/bin/libxess.dll",
                         "LICENSE*": "xess/"}}]}
        return {"fsr": fsr, "dlss": dlss, "xess": xess}

    def add_listing(self, lock: dict) -> None:
        """The headers of DLSS as an entry that only --pin can resolve, as in the real lock file before the pin."""
        for name, data in HEADERS.items():
            self.server.files[f"/raw/include/{name}"] = data
        self.set_listing("include", HEADERS)
        lock["dlss"]["listings"] = [{
            "url": f"{self.server.base}/api/include?ref={COMMIT}", "raw": f"{self.server.base}/raw/include/",
            "dest": "dlss/include/", "names": {"nvsdk_ngx.h": None, "nvsdk_ngx_defs.h": len(HEADERS["nvsdk_ngx_defs.h"])}}]

    def set_listing(self, path: str, files: dict[str, bytes], dirs: tuple[str, ...] = ()) -> None:
        items = [{"name": n, "type": "file", "size": len(d), "sha": blob(d)} for n, d in files.items()]
        items += [{"name": n, "type": "dir", "size": 0, "sha": "0" * 40} for n in dirs]
        self.server.files[f"/api/{path}"] = json.dumps(items).encode()

    def write_lock(self, lock: dict) -> None:
        self.lock_path.write_bytes(fus.lock_text(lock).encode())

    def run_script(self, *args: str) -> subprocess.CompletedProcess:
        return subprocess.run([sys.executable, str(SCRIPT), "--lock", str(self.lock_path), "--root", str(self.root), *args],
                              capture_output=True, text=True, encoding="utf-8", env={**os.environ, "PYTHONIOENCODING": "utf-8"})

    def check(self, code: int, *args: str) -> str:
        r = self.run_script(*args)
        self.assertEqual(r.returncode, code, r.stdout + r.stderr)
        return r.stdout + r.stderr

    def installed(self) -> list[str]:
        return sorted(p.relative_to(self.root).as_posix() for p in self.root.rglob("*") if p.is_file())


class FetchTest(Base):
    def test_no_download_without_consent(self):
        r = self.run_script("--sdk", "dlss")
        self.assertEqual(r.returncode, 2)
        self.assertIn("LICENSE.txt", r.stdout)
        self.assertIn(DLSS, r.stdout)
        self.assertIn(f"{len(DLSS_DLL + DLSS_LIB + DLSS_LIB_DBG)} bytes", r.stdout)
        self.assertEqual(self.server.requests, [])
        self.check(2, "--pin", "--sdk", "dlss")
        self.assertEqual(self.server.requests, [])

    def test_wrong_licence_id_is_refused(self):
        self.assertIn(DLSS, self.check(2, "--sdk", "dlss", "--accept-license", XESS))
        self.assertEqual(self.server.requests, [])
        self.assertFalse(self.root.exists())

    def test_usage_errors(self):
        for args in ((), ("--accept-license", DLSS), ("--sdk", "nope"), ("--pin",), ("--list", "--verify"),
                     ("--sdk", "xess", "--accept-license", XESS, "--with-dev-dll")):
            with self.subTest(args=args):
                self.check(2, *args)
        self.assertEqual(self.server.requests, [])

    def test_fetch_and_fetch_again(self):
        self.check(0, "--sdk", "dlss", "--accept-license", DLSS)
        self.assertEqual(self.installed(), ["dlss/bin/nvngx_dlss.dll", "dlss/lib/nvsdk_ngx_d.lib",
                                            "dlss/lib/nvsdk_ngx_d_dbg.lib"])
        self.assertEqual((self.root / "dlss/bin/nvngx_dlss.dll").read_bytes(), DLSS_DLL)
        self.server.requests.clear()
        self.assertIn("up to date", self.check(0, "--sdk", "dlss", "--accept-license", DLSS))
        self.assertEqual(self.server.requests, [])

    def test_a_changed_file_is_fetched_again(self):
        self.check(0, "--sdk", "dlss", "--accept-license", DLSS)
        (self.root / "dlss/bin/nvngx_dlss.dll").write_bytes(b"old")
        self.server.requests.clear()
        self.check(0, "--sdk", "dlss", "--accept-license", DLSS)
        self.assertEqual(self.server.requests, ["/rel/nvngx_dlss.dll"])
        self.assertEqual((self.root / "dlss/bin/nvngx_dlss.dll").read_bytes(), DLSS_DLL)

    def test_dev_dll_only_on_request_and_beside_the_release_one(self):
        self.check(0, "--sdk", "dlss", "--accept-license", DLSS, "--with-dev-dll")
        self.assertEqual((self.root / "dlss/bin/nvngx_dlss.dll").read_bytes(), DLSS_DLL)
        self.assertEqual((self.root / "dlss/bin/dev/nvngx_dlss.dll").read_bytes(), DLSS_DEV)
        self.check(0, "--verify", "--sdk", "dlss")
        (self.root / "dlss/bin/dev/nvngx_dlss.dll").write_bytes(b"x")
        self.check(1, "--verify", "--sdk", "dlss")

    def test_hash_mismatch_removes_the_file(self):
        self.server.files["/rel/nvngx_dlss.dll"] = b"REL DLL"  # same size
        self.assertIn("sha256 mismatch", self.check(1, "--sdk", "dlss", "--accept-license", DLSS))
        self.assertFalse((self.root / "dlss/bin/nvngx_dlss.dll").exists())
        self.assertEqual(list(self.root.rglob("*.part")), [])

    def test_missing_on_the_server(self):
        del self.server.files["/rel/nvngx_dlss.dll"]
        self.assertIn("404", self.check(1, "--sdk", "dlss", "--accept-license", DLSS))
        self.assertEqual(list(self.root.rglob("*.part")), [])

    def test_dest_outside_the_sdk_directory_is_refused(self):
        lock = self.lock()
        for dest in ("../evil.dll", "dlss/../../evil.dll", "fsr/bin/x.dll", "C:/evil.dll"):
            with self.subTest(dest=dest):
                lock["dlss"]["files"][0]["dest"] = dest
                self.write_lock(lock)
                self.assertIn("unsafe path", self.check(1, "--sdk", "dlss", "--accept-license", DLSS))
        self.assertEqual(self.server.requests, [])


class PinTest(Base):
    def test_entry_without_sha256_is_refused(self):
        lock = self.lock(pinned=False)
        self.write_lock(lock)
        self.assertIn("--pin", self.check(1, "--sdk", "dlss", "--accept-license", DLSS))
        self.assertEqual(self.server.requests, [])

        lock["dlss"]["files"][1]["blob"] = "0" * 40
        self.write_lock(lock)
        before = self.lock_path.read_bytes()
        self.assertIn("blob id mismatch", self.check(1, "--pin", "--sdk", "dlss", "--accept-license", DLSS))
        self.assertEqual(self.lock_path.read_bytes(), before)
        self.assertEqual(self.installed(), [])

    def test_wrong_size_is_refused(self):
        lock = self.lock(pinned=False)
        lock["dlss"]["files"][0]["size"] += 1
        self.write_lock(lock)
        self.assertIn("size mismatch", self.check(1, "--pin", "--sdk", "dlss", "--accept-license", DLSS))

    def test_pin_writes_the_hashes(self):
        lock = self.lock(pinned=False)
        self.add_listing(lock)
        self.write_lock(lock)
        self.assertIn("--pin", self.check(1, "--sdk", "dlss", "--accept-license", DLSS))
        self.assertEqual(self.server.requests, [])
        self.check(0, "--pin", "--sdk", "dlss", "--accept-license", DLSS)
        self.assertNotIn("/dev/nvngx_dlss.dll", self.server.requests)
        self.assertNotIn("/raw/include/extra.txt", self.server.requests)

        new = json.loads(self.lock_path.read_text(encoding="utf-8"))
        self.assertEqual(self.lock_path.read_bytes(), fus.lock_text(new).encode())
        self.assertEqual((new["fsr"], new["xess"]), (lock["fsr"], lock["xess"]))
        self.assertNotIn("listings", new["dlss"])
        files = {f["dest"]: f for f in new["dlss"]["files"]}
        self.assertEqual(files["dlss/bin/nvngx_dlss.dll"]["sha256"], sha256(DLSS_DLL))
        self.assertIsNone(files["dlss/bin/dev/nvngx_dlss.dll"]["sha256"])
        data = HEADERS["nvsdk_ngx.h"]
        self.assertEqual(files["dlss/include/nvsdk_ngx.h"], {
            "url": f"{self.server.base}/raw/include/nvsdk_ngx.h", "size": len(data), "blob": blob(data),
            "sha256": sha256(data), "dest": "dlss/include/nvsdk_ngx.h"})
        self.server.requests.clear()
        self.check(0, "--verify", "--sdk", "dlss")
        self.assertIn("up to date", self.check(0, "--sdk", "dlss", "--accept-license", DLSS))
        self.assertIn("nothing to pin", self.check(0, "--pin", "--sdk", "dlss", "--accept-license", DLSS))
        self.assertEqual(self.server.requests, [])
        self.assertIn("--pin", self.check(1, "--sdk", "dlss", "--accept-license", DLSS, "--with-dev-dll"))
        self.check(0, "--pin", "--sdk", "dlss", "--accept-license", DLSS, "--with-dev-dll")
        self.assertEqual(self.server.requests, ["/dev/nvngx_dlss.dll"])

    def test_pin_of_a_directory_takes_its_headers(self):
        lock = self.lock(pinned=False)
        self.set_listing("inc", {"ffx_api.h": b"a", "readme.md": b"r"}, dirs=("dx12",))
        self.set_listing("inc/dx12", {"ffx_api_dx12.hpp": b"b"})
        self.server.files.update({"/raw/inc/ffx_api.h": b"a", "/raw/inc/dx12/ffx_api_dx12.hpp": b"b"})
        lock["fsr"]["listings"] = [{"url": f"{self.server.base}/api/inc?ref={COMMIT}",
                                    "raw": f"{self.server.base}/raw/inc/", "dest": "fsr/include/", "names": None}]
        self.write_lock(lock)
        self.check(0, "--pin", "--sdk", "fsr", "--accept-license", FSR)
        self.assertEqual([n for n in self.installed() if "include" in n],
                         ["fsr/include/dx12/ffx_api_dx12.hpp", "fsr/include/ffx_api.h"])

    def test_bad_listing_leaves_the_lock_file(self):
        for listing in ([], [{"name": "../nvsdk_ngx.h", "type": "file", "size": 1, "sha": "0" * 40}], {"message": "x"}):
            with self.subTest(listing=listing):
                lock = self.lock(pinned=False)
                self.add_listing(lock)
                self.server.files["/api/include"] = json.dumps(listing).encode()
                self.write_lock(lock)
                before = self.lock_path.read_bytes()
                self.check(1, "--pin", "--sdk", "dlss", "--accept-license", DLSS)
                self.assertEqual(self.lock_path.read_bytes(), before)


class ArchiveTest(Base):
    EXPECTED = ["xess/LICENSE.txt", "xess/bin/libxess.dll", "xess/downloads/xess.zip", "xess/include/xess/xess.h",
                "xess/include/xess/xess_vk.h"]

    def use_zip(self, data: bytes) -> None:
        lock = self.lock()
        self.server.files["/xess.zip"] = data
        lock["xess"]["files"][0].update(size=len(data), sha256=sha256(data))
        self.write_lock(lock)

    def test_only_the_named_members(self):
        for prefix in ("", "XeSS_SDK_9/"):  # with and without one directory around everything
            with self.subTest(prefix=prefix):
                self.use_zip(make_zip(prefix))
                self.check(0, "--sdk", "xess", "--accept-license", XESS)
                self.assertEqual(self.installed(), self.EXPECTED)
                self.check(0, "--verify", "--sdk", "xess")

    def test_changed_member_is_found_and_restored(self):
        self.check(0, "--sdk", "xess", "--accept-license", XESS)
        (self.root / "xess/bin/libxess.dll").write_bytes(b"patched")
        self.assertIn("libxess.dll", self.check(1, "--verify", "--sdk", "xess"))
        self.server.requests.clear()
        self.check(0, "--sdk", "xess", "--accept-license", XESS)
        self.assertEqual(self.server.requests, [])
        self.assertEqual((self.root / "xess/bin/libxess.dll").read_bytes(), b"xess dll")

    def test_missing_or_unsafe_member(self):
        for name, text in (("other.txt", "has no"), ("inc/xess/../../../../evil.h", "unsafe path")):
            with self.subTest(name=name):
                buf = io.BytesIO(make_zip() if ".." in name else b"")
                with zipfile.ZipFile(buf, "a") as z:
                    z.writestr(name, b"x")
                self.use_zip(buf.getvalue())
                self.assertIn(text, self.check(1, "--sdk", "xess", "--accept-license", XESS))
                self.assertFalse((self.root / "xess/bin").exists())


class VerifyTest(Base):
    def test_verify_is_offline(self):
        for sdk, licence in (("fsr", FSR), ("dlss", DLSS), ("xess", XESS)):
            self.check(0, "--sdk", sdk, "--accept-license", licence)
        self.server.requests.clear()
        self.check(0, "--verify")
        self.assertIn("fetched", self.check(0, "--list"))
        self.assertEqual(self.server.requests, [])

    def test_missing_files(self):
        out = self.check(1, "--verify")
        for sdk in ("fsr", "dlss", "xess"):
            self.assertIn(f"{sdk}: not fetched", out)
        self.check(0, "--sdk", "dlss", "--accept-license", DLSS)
        self.check(1, "--verify")
        self.check(0, "--verify", "--sdk", "dlss")
        (self.root / "dlss/lib/nvsdk_ngx_d.lib").unlink()
        out = self.check(1, "--verify", "--sdk", "dlss")
        self.assertIn("nvsdk_ngx_d.lib", out)
        self.assertNotIn("not fetched", out)


class LockFileTest(unittest.TestCase):
    """The committed lock file."""

    def setUp(self):
        self.text = LOCK.read_bytes().decode("utf-8")
        self.lock = json.loads(self.text)

    def test_every_url_names_a_commit(self):
        for sdk in ("fsr", "dlss", "xess"):
            entry = self.lock[sdk]
            self.assertRegex(entry["commit"], r"^[0-9a-f]{40}$")
            for f in entry["files"]:
                if "extract" in f:  # a release asset: pinned by its hash
                    self.assertRegex(f["sha256"], r"^[0-9a-f]{64}$")
                    continue
                self.assertIn(f"/{entry['commit']}/", f["url"])
                self.assertRegex(f["blob"], r"^[0-9a-f]{40}$")
            for listing in entry.get("listings", []):
                self.assertTrue(listing["url"].endswith(f"?ref={entry['commit']}"), listing["url"])
                self.assertIn(f"/{entry['commit']}/", listing["raw"])

    def test_licence_ids(self):
        self.assertEqual({k: self.lock[k]["licence"] for k in ("fsr", "dlss", "xess")},
                         {"fsr": FSR, "dlss": DLSS, "xess": XESS})

    def test_dests_are_safe_and_unique(self):
        dests = [f["dest"] for k in ("fsr", "dlss", "xess") for f in self.lock[k]["files"]]
        self.assertEqual(len(dests), len(set(dests)))
        for sdk in ("fsr", "dlss", "xess"):
            for f in self.lock[sdk]["files"]:
                self.assertTrue(f["dest"].startswith(sdk + "/") and ".." not in f["dest"], f["dest"])

    def test_format_is_what_pin_writes(self):
        self.assertEqual(self.text.replace("\r\n", "\n"), fus.lock_text(self.lock))

    def test_git_ignores_the_sdk_directory(self):
        r = subprocess.run(["git", "check-ignore", "-q", "third_party/tools/upscalers/dlss/bin/nvngx_dlss.dll"], cwd=REPO)
        self.assertEqual(r.returncode, 0)


@unittest.skipUnless(sys.platform == "win32", "the SDKs are for Windows")
class CMakeTest(Base):
    """cmake/Upscalers.cmake in a project of its own, so that no real build directory is touched."""

    AUTO = tuple(f"-DENG_UPSCALE_{sdk}=AUTO" for sdk in ("FSR", "DLSS", "XESS"))  # as the preset win-msvc-sdk

    def configure(self, *args: str) -> tuple[int, str]:
        src = self.tmp / "src"
        src.mkdir(exist_ok=True)
        (src / "CMakeLists.txt").write_text(f'''cmake_minimum_required(VERSION 3.28)
project(x NONE)
include("{(REPO / "cmake" / "Upscalers.cmake").as_posix()}")
foreach(sdk fsr dlss xess)
    if(TARGET eng_sdk_${{sdk}})
        get_target_property(dlls eng_sdk_${{sdk}} ENG_DLLS)
        get_target_property(inc eng_sdk_${{sdk}} INTERFACE_INCLUDE_DIRECTORIES)
        message(STATUS "target ${{sdk}} [${{dlls}}] [${{inc}}]")
    endif()
endforeach()
add_custom_target(app)
eng_copy_upscaler_dlls(app)
get_target_property(copied app ENG_COPIED_DLLS)
message(STATUS "copied [${{copied}}]")
''', encoding="utf-8")
        r = subprocess.run([find_cmake(), "-S", str(src), "-B", str(self.tmp / "b"), f"-DENG_UPSCALER_SDK_ROOT={self.root.as_posix()}",
                            f"-DENG_UPSCALER_SDK_LOCK={self.lock_path.as_posix()}", *args], capture_output=True, text=True,
                           encoding="utf-8", errors="replace")
        return r.returncode, re.sub(r"\s+", " ", r.stdout + r.stderr)

    def test_the_default_is_off_also_with_files(self):
        """A build directory that was configured before the options existed must not take up a fetched SDK."""
        for sdk, licence in (("dlss", DLSS), ("xess", XESS)):
            self.check(0, "--sdk", sdk, "--accept-license", licence)
        code, out = self.configure()
        self.assertEqual(code, 0, out)
        self.assertIn("upscalers: fsr OFF, dlss OFF, xess OFF", out)
        self.assertNotRegex(out, "target (fsr|dlss|xess)")
        self.assertIn("copied []", out)

    def test_without_files(self):
        code, out = self.configure(*self.AUTO)
        self.assertEqual(code, 0, out)
        self.assertIn("upscalers: fsr not fetched, dlss not fetched, xess not fetched", out)
        self.assertNotRegex(out, "target (fsr|dlss|xess)")
        self.assertIn("copied []", out)
        code, out = self.configure("-DENG_UPSCALE_DLSS=ON")
        self.assertNotEqual(code, 0)
        self.assertIn(f"python scripts/fetch_upscaler_sdks.py --sdk dlss --accept-license {DLSS}", out)
        code, out = self.configure("-DENG_UPSCALE_DLSS=maybe")
        self.assertNotEqual(code, 0)
        self.assertIn("ENG_UPSCALE_DLSS", out)

    def test_with_files(self):
        for sdk, licence in (("dlss", DLSS), ("xess", XESS)):
            self.check(0, "--sdk", sdk, "--accept-license", licence)
        code, out = self.configure(*self.AUTO, "-DENG_UPSCALE_DLSS=ON")
        self.assertEqual(code, 0, out)
        self.assertIn("upscalers: fsr not fetched, dlss ON, xess ON", out)
        self.assertRegex(out, r"target dlss \[[^]]*dlss/bin/nvngx_dlss\.dll\] \[[^]]*dlss/include\]")
        self.assertRegex(out, r"copied \[[^];]*nvngx_dlss\.dll;[^];]*libxess\.dll\]")
        code, out = self.configure("-DENG_UPSCALE_DLSS=OFF", "-DENG_UPSCALE_FSR=OFF", "-DENG_UPSCALE_XESS=OFF")
        self.assertEqual(code, 0, out)
        self.assertIn("upscalers: fsr OFF, dlss OFF, xess OFF", out)
        self.assertNotRegex(out, "target (fsr|dlss|xess)")

        (self.root / "dlss/bin/nvngx_dlss.dll").write_bytes(b"patched")
        code, out = self.configure(*self.AUTO)
        self.assertEqual(code, 0, out)
        self.assertIn("dlss not verified, xess ON", out)
        self.assertIn("nvngx_dlss.dll", out)

    def test_dlls_are_copied_next_to_the_program(self):
        self.check(0, "--sdk", "xess", "--accept-license", XESS)
        src = self.tmp / "exe"
        src.mkdir()
        (src / "main.cpp").write_text("int main() {}", encoding="utf-8")
        (src / "CMakeLists.txt").write_text(f'''cmake_minimum_required(VERSION 3.28)
project(x CXX)
include("{(REPO / "cmake" / "Upscalers.cmake").as_posix()}")
add_executable(app main.cpp)
eng_copy_upscaler_dlls(app)
''', encoding="utf-8")
        for args in (["-S", str(src), "-B", str(self.tmp / "e"), f"-DENG_UPSCALER_SDK_ROOT={self.root.as_posix()}",
                      f"-DENG_UPSCALER_SDK_LOCK={self.lock_path.as_posix()}", *self.AUTO],
                     ["--build", str(self.tmp / "e")]):
            r = subprocess.run([find_cmake(), *args], capture_output=True, text=True, encoding="utf-8", errors="replace")
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        exe, = (self.tmp / "e").glob("**/Debug/app.exe")
        self.assertEqual((exe.parent / "libxess.dll").read_bytes(), b"xess dll")

    def test_presets(self):
        presets = {p["name"]: p for p in json.loads((REPO / "CMakePresets.json").read_text(encoding="utf-8"))["configurePresets"]}
        for name, value in (("win-msvc", "OFF"), ("win-msvc-sdk", "AUTO")):
            v = presets[name]["cacheVariables"]
            self.assertEqual([v[f"ENG_UPSCALE_{s}"] for s in ("FSR", "DLSS", "XESS")], [value] * 3)


if __name__ == "__main__":
    unittest.main()
