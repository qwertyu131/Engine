"""scripts/facade_api.py (plan F7 Task 9): the snapshot docs/facade-api.txt of the public headers and the version rule.

The cases that change a header work on a small tree in a temp directory, never on the repository's headers.
"""
from __future__ import annotations

import contextlib
import importlib.util
import io
import re
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("facade_api", REPO / "scripts" / "facade_api.py")
api = importlib.util.module_from_spec(spec)
spec.loader.exec_module(api)

VERSION_H = """#pragma once
#define ENG_VERSION_MAJOR {}
#define ENG_VERSION_MINOR {}
#define ENG_VERSION_PATCH {}
namespace eng {{ const char* versionString(); }}
"""
HEADER = """#pragma once
// A comment; with { braces } and "quotes".
#include <string>
namespace eng {
/* block
   comment */
enum class Color : unsigned char { Red, Green = 4 }; // trailing
struct Desc {
    int width = 1, height = 1;
    std::string url = "http://x // not a comment;";
    float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    explicit operator bool() const { return width != 0; }
};
class Thing {
public:
    Thing(int a, int b = 2) : a_(a), b_(b) {}
    virtual void run(const Desc& desc = {},
                     int count = 1) = 0;
private:
    int a_, b_;
};
template <class T>
inline T twice(T v) { if (v) { return v + v; } return v; }
} // namespace eng
"""


class Tree:
    def __init__(self, root: Path):
        self.root = root
        (root / "include" / "engine").mkdir(parents=True)
        (root / "docs").mkdir()
        self.version(1, 0, 0)
        self.write(HEADER)

    @property
    def header(self) -> Path:
        return self.root / "include" / "engine" / "Thing.h"

    @property
    def snapshot(self) -> Path:
        return self.root / "docs" / "facade-api.txt"

    def version(self, *v: int) -> None:
        (self.root / "include" / "engine" / "Version.h").write_text(VERSION_H.format(*v), encoding="utf-8")

    def write(self, text: str) -> None:
        self.header.write_text(text, encoding="utf-8")

    def replace(self, old: str, new: str) -> None:
        text = self.header.read_text(encoding="utf-8")
        assert old in text, old
        self.write(text.replace(old, new, 1))

    def run(self, *args: str) -> tuple[int, str]:
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            try:
                rc = api.main([*args, "--root", str(self.root)])
            except SystemExit as e:
                rc = e.code
        return rc, out.getvalue()


class Repository(unittest.TestCase):
    def test_check_passes_on_the_tree(self):
        self.assertEqual(api.main(["--check"]), 0)

    def test_one_version_everywhere(self):
        def first(pattern: str, path: str) -> str:
            m = re.search(pattern, (REPO / path).read_text(encoding="utf-8"), re.M)
            self.assertIsNotNone(m, f"{path}: {pattern}")
            return m.group(1)

        version = ".".join(first(rf"^#define ENG_VERSION_{p} (\d+)$", "include/engine/Version.h")
                           for p in ("MAJOR", "MINOR", "PATCH"))
        self.assertEqual(first(r"^project\(Engine\s+VERSION (\S+)", "CMakeLists.txt"), version)
        self.assertEqual(first(r"\Aversion (\S+)$", "docs/facade-api.txt"), version)
        self.assertEqual(first(r"^## (\S+)", "docs/facade-changelog.md"), version, "the top entry")

    def test_every_public_header_is_in_the_snapshot(self):
        lines = (REPO / "docs" / "facade-api.txt").read_text(encoding="utf-8").splitlines()
        headers = {f.relative_to(REPO / "include").as_posix() for f in (REPO / "include" / "engine").rglob("*.h")}
        self.assertEqual({line[1:-1] for line in lines if line.startswith("[")}, headers)
        self.assertIn("eng::Renderer: rhi::NativeHandles nativeHandles() const;", lines)
        self.assertIn("eng::rhi::Backend: D3D12", lines)
        self.assertFalse([line for line in lines if "eng::rhi: struct PipelineHandle" in line or "impl_" in line])


class Snapshot(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.t = Tree(Path(tmp.name))
        rc, out = self.t.run("--update", "--initial")
        self.assertEqual(rc, 0, out)

    def expect(self, rc: int, *args: str, text: str = "") -> None:
        got, out = self.t.run(*args)
        self.assertEqual(got, rc, out)
        self.assertIn(text, out)

    def test_the_lines(self):
        self.assertEqual(self.t.snapshot.read_bytes().decode("utf-8").split("\n"), [
            "version 1.0.0",
            "[engine/Thing.h]",
            "#include <string>",
            "eng: enum class Color : unsigned char",
            "eng::Color: Red",
            "eng::Color: Green = 4",
            "eng: struct Desc",
            "eng::Desc: int width = 1, height = 1;",
            'eng::Desc: std::string url = "http://x // not a comment;";',
            "eng::Desc: float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};",
            "eng::Desc: explicit operator bool() const;",
            "eng: class Thing",
            "eng::Thing: Thing(int a, int b = 2);",
            "eng::Thing: virtual void run(const Desc& desc = {}, int count = 1) = 0;",
            "eng: template <class T> inline T twice(T v);",
            "[engine/Version.h]",
            "eng: const char* versionString();",
            ""])

    def test_a_comment_or_layout_change_is_nothing(self):
        self.t.replace("// trailing", "// another one; int x;")
        self.t.replace("desc = {},\n                     int count", "desc = {}, int count")
        self.t.replace("Red, Green", "Red,\n    Green")
        self.expect(0, "--check")

    def test_private_members_and_inline_bodies_are_not_api(self):
        self.t.replace("int a_, b_;", "int a_, b_, c_ = 0;\n    void helper();")
        self.t.replace("return v + v;", "return v * 2;")
        self.expect(0, "--check")

    def test_crlf_files_are_the_same(self):
        for f in (self.t.header, self.t.snapshot):
            f.write_bytes(f.read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n"))
        self.expect(0, "--check")

    def test_an_added_line_needs_minor(self):
        for old, new in (("int width = 1, height = 1;", "int width = 1, height = 1;\n    int depth = 1;"),
                         ("Green = 4", "Green = 4, Blue")):
            with self.subTest(new):
                self.t.version(1, 0, 0)
                self.t.write(HEADER)
                self.t.replace(old, new)
                before = self.t.snapshot.read_bytes()
                self.expect(1, "--check", text="+ ")
                self.expect(1, "--update", text="MINOR")
                self.t.version(1, 0, 1)
                self.expect(1, "--update", text="MINOR")
                self.assertEqual(self.t.snapshot.read_bytes(), before)
        self.t.version(1, 1, 0)
        self.expect(0, "--update")
        self.expect(0, "--check")

    def test_a_changed_removed_or_moved_line_needs_major(self):
        for old, new in (("int count = 1", "int count"), ("Red, ", ""),
                         ("Red, Green = 4", "Green = 4, Red"),
                         ("    int width = 1, height = 1;\n", "")):
            with self.subTest(new):
                self.t.version(1, 0, 0)
                self.t.write(HEADER)
                self.t.replace(old, new)
                self.expect(1, "--check")
                self.t.version(1, 1, 0)
                self.expect(1, "--update", text="MAJOR")
        self.t.version(2, 0, 0)
        self.expect(0, "--update")
        self.expect(0, "--check")

    def test_the_version_alone(self):
        self.expect(0, "--update", text="up to date")
        self.t.version(1, 0, 1)
        self.expect(1, "--check", text="version")
        self.expect(0, "--update") # a PATCH release: same lines
        self.expect(0, "--check")
        self.t.version(1, 0, 0)
        self.expect(1, "--update", text="lower")

    def test_initial_only_without_a_snapshot(self):
        self.expect(1, "--update", "--initial", text="exists")
        self.t.snapshot.unlink()
        self.expect(1, "--check", text="--initial")
        self.expect(1, "--update", text="--initial")
        self.expect(0, "--update", "--initial")

    def test_usage(self):
        self.expect(2)
        self.expect(2, "--check", "--update")
        self.expect(2, "--check", "--initial")

    def test_a_header_it_cannot_read_is_an_error(self):
        self.t.replace("} // namespace eng", "")
        self.expect(1, "--check", text="Thing.h")


if __name__ == "__main__":
    unittest.main()
