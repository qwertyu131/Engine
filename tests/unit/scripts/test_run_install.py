"""tests/install/run_install.py (plan F7 Task 8): its checks find what they look for. Nothing is installed here."""
import importlib.util
import json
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

    def test_declared_dependencies_of_the_system(self):
        text = "find_package(PkgConfig QUIET)\npkg_check_modules(ENG_X QUIET IMPORTED_TARGET GLOBAL xcb xcb-xkb wayland-client>=1.20)\n"
        self.assertEqual(self.ri.declared_dependencies(text), ["PkgConfig", "xcb", "xcb-xkb", "wayland-client"])

    def test_a_system_library_needs_a_title_and_ships_no_licence_file(self):
        entry = {"name": "libxcb", "title": "libxcb (MIT)", "use": "system", "declares": ["xcb"]}
        self.assertEqual(self.ri.license_errors([entry], ["xcb"]), [])
        self.assertNotIn("licenses/libxcb.txt", self.ri.expected_files(REPO, [entry]))
        self.assertIn("needs a title", self.ri.license_errors([{**entry, "title": ""}], ["xcb"])[0])
        self.assertIn("needs a title", self.ri.license_errors([{**entry, "files": [{}]}], ["xcb"])[0])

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

    def test_an_internal_include_in_an_installed_header_fails(self):
        with TemporaryDirectory() as d:
            include = Path(d)
            (include / "engine").mkdir()
            (include / "engine" / "A.h").write_text("#include <engine/B.h>\n#include <vector>\n", encoding="utf-8")
            (include / "engine" / "B.h").write_text('#include "core/Log.h"\n', encoding="utf-8")
            self.assertEqual(self.ri.header_errors(include), ["engine/B.h: #include core/Log.h is not installed"])
            (include / "engine" / "B.h").write_text("#if defined(__APPLE__)\n#include <xlocale.h>\n#endif\n#include <volk.h>\n", encoding="utf-8")
            self.assertEqual(self.ri.header_errors(include), ["engine/B.h: #include volk.h is not installed"])

    def test_a_file_of_an_upscaler_sdk_fails(self):
        lock = json.loads((REPO / "scripts" / "upscaler_sdks.lock.json").read_text(encoding="utf-8"))
        good = {"bin/viewer.exe", "lib/engine.lib", "licenses/fsr1.txt", "include/engine/Renderer.h"}
        self.assertEqual(self.ri.sdk_file_errors(good, lock), [])
        for name in ("bin/nvngx_dlss.dll", "bin/libxess.dll", "bin/amd_fidelityfx_loader_vk.dll", "lib/NVSDK_ngx_d.lib"):
            self.assertEqual(self.ri.sdk_file_errors(good | {name}, lock), [f"{name} is a file of an upscaler SDK"])

    def test_the_licence_of_fsr1_is_installed(self):
        self.assertIn("licenses/fsr1.txt", self.ri.expected_files(REPO, self.ri.licenses()))


if __name__ == "__main__":
    unittest.main()
