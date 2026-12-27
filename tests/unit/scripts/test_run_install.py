"""tests/install/run_install.py (plan F7 Task 8): its checks find what they look for. Nothing is installed here."""
import importlib.util
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

REPO = Path(__file__).resolve().parents[3]


def load():
    spec = importlib.util.spec_from_file_location("run_install_under_test", REPO / "tests" / "install" / "run_install.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


class InstallChecks(unittest.TestCase):
    def setUp(self):
        self.ri = load()
        self.entry = {"name": "a", "title": "A", "use": "linked", "declares": ["a"], "libs": ["liba"], "files": [{}]}

    def test_declared_dependencies_skips_comments(self):
        text = "# FetchContent_Declare(no)\nFetchContent_Declare(a\n  URL x)\nExternalProject_Add(b\n)\nfind_package(C QUIET)\n"
        self.assertEqual(self.ri.declared_dependencies(text), ["a", "b", "C"])

    def test_a_dependency_without_an_entry_fails(self):
        self.assertEqual(self.ri.license_errors([self.entry], ["a"]), [])
        self.assertIn("'b' of Dependencies.cmake has no entry", self.ri.license_errors([self.entry], ["a", "b"])[0])
        self.assertIn("does not declare", self.ri.license_errors([self.entry], [])[0])

    def test_a_licence_file_of_another_dependency_fails(self):
        self.entry["files"] = [{"root": "deps", "path": "a-src/LICENSE"}]
        self.assertEqual(self.ri.license_errors([self.entry], ["a"]), [])
        self.entry["files"].append({"root": "deps", "path": "b-src/LICENSE"})
        self.assertIn("b-src/LICENSE is the licence file of another", self.ri.license_errors([self.entry], ["a"])[0])

    def test_a_merged_library_without_an_entry_fails(self):
        ours = '"C:/b/engine/Debug/engine_rhi.lib"\n"C:/b/golden_core.lib"\n"C:/b/liba.lib"\n'
        self.assertEqual(self.ri.merged_lib_errors(ours, [self.entry]), [])
        self.assertIn("engine.lib holds libb.lib", self.ri.merged_lib_errors(ours + '"C:/b/libb.lib"\n', [self.entry])[0])
        self.assertIn("liba.lib, which is not merged", self.ri.merged_lib_errors("", [self.entry])[0])

    def test_a_package_entry_is_not_part_of_engine_lib(self):
        # Plan F17: the audio library is a package of its own; its licences are not in the install tree before Task 9.
        audio = {"name": "b", "title": "B", "use": "linked", "package": "audio", "declares": ["b"], "libs": ["libb"], "files": [{}]}
        entries = [self.entry, audio]
        self.assertEqual(self.ri.license_errors(entries, ["a", "b"]), [])
        self.assertEqual(self.ri.merged_lib_errors('"C:/b/liba.lib"\n', entries), [])
        self.assertIn("engine.lib holds libb.lib", self.ri.merged_lib_errors('"C:/b/liba.lib"\n"C:/b/libb.lib"\n', entries)[0])
        files = self.ri.expected_files(REPO, entries)
        self.assertIn("licenses/a.txt", files)
        self.assertNotIn("licenses/b.txt", files)
        audio["package"] = "video"
        self.assertIn("package 'video'", self.ri.license_errors(entries, ["a", "b"])[0])

    def test_an_internal_include_in_an_installed_header_fails(self):
        with TemporaryDirectory() as d:
            include = Path(d)
            (include / "engine").mkdir()
            (include / "engine" / "A.h").write_text("#include <engine/B.h>\n#include <vector>\n", encoding="utf-8")
            (include / "engine" / "B.h").write_text('#include "core/Log.h"\n', encoding="utf-8")
            self.assertEqual(self.ri.header_errors(include), ["engine/B.h: #include core/Log.h is not installed"])


if __name__ == "__main__":
    unittest.main()
