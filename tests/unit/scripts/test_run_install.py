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

    def test_a_package_entry_is_not_part_of_engine_lib(self):
        # Plan F17: the audio library is a library of its own; without it (ENG_AUDIO=OFF) nothing of it is installed.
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

    def test_the_audio_library_and_its_options(self):
        audio = {"name": "b", "title": "B", "use": "linked", "package": "audio", "declares": ["b"], "libs": ["libb"], "files": [{}]}
        opus = dict(audio, name="c", declares=["c"], libs=["libc"], option="ENG_AUDIO_OPUS")
        entries = [self.entry, audio, opus]
        self.assertEqual(self.ri.license_errors(entries, ["a", "b", "c"]), [])
        self.assertIn("option 'X'", self.ri.license_errors([self.entry, dict(audio, option="X")], ["a", "b"])[0])

        off = self.ri.expected_files(REPO, entries)
        self.assertFalse([f for f in off if "audio" in f])
        self.assertEqual(self.ri.expected_files(REPO, entries, {"ENG_AUDIO_OPUS"}), off)
        some = self.ri.expected_files(REPO, entries, {"ENG_AUDIO"})
        self.assertEqual(some - off, {"lib/engine_audio.lib", "licenses/b.txt"} | {
            f"include/engine/audio/{h}.h" for h in ("Android", "Audio", "Capture", "SceneAudio", "Types", "Version")})
        self.assertEqual(self.ri.expected_files(REPO, entries, {"ENG_AUDIO", "ENG_AUDIO_OPUS"}) - some, {"licenses/c.txt"})
        voice = dict(audio, name="d", declares=["d"], libs=["libd"], option="ENG_AUDIO_VOICE") # Task 16
        self.assertEqual(self.ri.license_errors([*entries, voice], ["a", "b", "c", "d"]), [])
        self.assertEqual(self.ri.expected_files(REPO, [*entries, voice], {"ENG_AUDIO"}), some)
        self.assertEqual(self.ri.expected_files(REPO, [*entries, voice], {"ENG_AUDIO", "ENG_AUDIO_VOICE"}) - some, {"licenses/d.txt"})
        hrtf = dict(voice, option="ENG_AUDIO_HRTF") # Task 15
        self.assertEqual(self.ri.license_errors([*entries, hrtf], ["a", "b", "c", "d"]), [])
        self.assertEqual(self.ri.expected_files(REPO, [*entries, hrtf], {"ENG_AUDIO", "ENG_AUDIO_VOICE"}), some)
        self.assertEqual(self.ri.expected_files(REPO, [*entries, hrtf], {"ENG_AUDIO", "ENG_AUDIO_HRTF"}) - some, {"licenses/d.txt"})

        both, first = {"ENG_AUDIO", "ENG_AUDIO_OPUS"}, '"C:/b/engine_audio.lib"\n"C:/b/libb.lib"\n'
        self.assertEqual(self.ri.merged_lib_errors(first + '"C:/b/libc.lib"\n', entries, both), [])
        self.assertEqual(self.ri.merged_lib_errors(first, entries, {"ENG_AUDIO"}), [])
        self.assertIn("libc.lib, which is not merged into engine_audio.lib", self.ri.merged_lib_errors(first, entries, both)[0])
        for wrong in ("engine", "engine_audio_test", "engine_renderer", "liba"): # the core is in engine.lib, a test library in none
            self.assertIn(f"engine_audio.lib holds {wrong}.lib",
                          self.ri.merged_lib_errors(first + f'"C:/b/{wrong}.lib"\n', entries, {"ENG_AUDIO"})[0])

    def test_an_audio_library_in_engine_lib_fails(self):
        for name in ("engine_audio", "engine_audio_test"):
            self.assertIn(f"engine.lib holds {name}.lib",
                          self.ri.merged_lib_errors(f'"C:/b/liba.lib"\n"C:/b/{name}.lib"\n', [self.entry])[0])

    def test_options_of_the_build(self):
        cache = "ENG_AUDIO:BOOL=ON\nENG_AUDIO_OPUS:BOOL=OFF\nOTHER:BOOL=ON\n//ENG_AUDIO_OPUS:BOOL=ON\n"
        self.assertEqual(self.ri.audio_options(cache), {"ENG_AUDIO"})
        self.assertEqual(self.ri.audio_options("ENG_AUDIO:BOOL=0\nENG_AUDIO_OPUS:BOOL=1\n"), {"ENG_AUDIO_OPUS"})
        self.assertEqual(self.ri.audio_options("ENG_AUDIO:BOOL=ON\nENG_AUDIO_VOICE:BOOL=ON\n"), {"ENG_AUDIO", "ENG_AUDIO_VOICE"})
        self.assertEqual(self.ri.audio_options("ENG_AUDIO:BOOL=ON\nENG_AUDIO_HRTF:BOOL=ON\n"), {"ENG_AUDIO", "ENG_AUDIO_HRTF"})
        self.assertEqual(self.ri.audio_options(""), set())

    def test_audio_names_in_a_map_file(self):
        clean = """ 0001:00000010  ?create@Renderer@eng@@SA?AV1@XZ 0000000140001010 f   engine:Renderer.obj
 0001:00000020  schema_ma_x  0000000140001020 f   engine:ma.obj
 0001:00000030  ?KHR_audio_graph@@3HA 0000000140001030     engine:Extensions.obj
"""
        self.assertEqual(self.ri.audio_names(clean), [])
        for line, name in ((" 0001:00000040  ma_device_init 0000000140001040 f   x:y.obj", "ma_device_init"),
                           (" 0001:00000040  ?create@Audio@audio@eng@@SA?AV1@XZ 00 f   x:y.obj", "?create@Audio@audio@eng@@SA?AV1@XZ"),
                           ("eng::audio::Audio::create", "eng::audio::Audio::create"),
                           (" 0001:00000040  opus_decode 0000000140001040 f   engine_audio:opus_decoder.obj",
                            "engine_audio:opus_decoder.obj")):
            self.assertEqual(self.ri.audio_names(clean + line + "\n"), [name])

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
