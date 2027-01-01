"""K-D (spec §14, plan F3 Task 4): apps/headless, apps/viewer and apps/android use only the public facade include/engine/*.h.

Mechanical check, two parts:
  - includes: every #include of apps/** names a standard header, an existing public header <engine/...>, Dear ImGui
    (<imgui.h>, the facade's debug UI), nlohmann/json (JSON files, plan F16 Tasks 6 and 7), an app-local header (or one of
    apps/common, plan F7 Task 8; for apps/android and apps/web also one of apps/viewer, whose panels they draw, plan F11
    Task 8 and plan F10 Task 16), a tools/golden header (PNG / UTF-8 helpers of the test tooling),
    engine/compat/FromChars.h, a system header of PLATFORM or what THIRD_PARTY_OF names for this file; never an
    engine-internal path (core/, rhi/, asset/, scene/, renderer/, platform/, ui/) or a moved built-in scene header. The
    RHI's pipeline, bind-group and command types (engine/rhi/RhiTypes.h, plan F7 Task 9) are internal: no app and no public
    header includes them;
  - CMake: the apps link engine::facade and no other engine:: target.
  - apps/audio_lab is the program of the audio library, and the viewer and the Android app have an Audio part (plan F17 Tasks 8, 17
    and 14): they may use engine::audio and <engine/audio/...>; so may apps/ios_smoke, and no other app.
"""
from __future__ import annotations

import re
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
APPS = REPO / "apps"
AUDIO_APPS = {"android", "audio_lab", "viewer", "ios_smoke"}
AUDIO_HEADERS = REPO / "engine" / "audio" / "include"

INCLUDE = re.compile(r'^\s*#\s*(?:include|import)\s*([<"])([^>"]+)[>"]', re.M)
INTERNAL = ("core/", "rhi/", "asset/", "scene/", "renderer/", "platform/", "ui/")
MOVED = {"Scenes.h", "SceneUtil.h", "Ibl.h"}  # the F2 built-in scenes, now engine/renderer/builtin
THIRD_PARTY = {"nlohmann/json.hpp"}            # exact names; not an engine header (plan F16 Task 6: InteractScript.cpp)
PLATFORM = {"mach-o/dyld.h"}                   # macOS system header (plan F13 Task 3: InstallPaths.h)
FRAMEWORKS = {"Cocoa/Cocoa.h", "Foundation/Foundation.h", "Metal/Metal.h", "QuartzCore/QuartzCore.h",
              "UIKit/UIKit.h"}  # for .mm files
ANDROID_SYSTEM = {"android/asset_manager.h", "android/log.h", "android/looper.h", "sys/system_properties.h"}  # the NDK (plan F11 Task 7)
THIRD_PARTY_OF = {"viewer/HostPosix.cpp": {"xcb/xcb.h"},  # for one file of apps/ only (plan F12 Task 9)
                  "android/main.cpp": ANDROID_SYSTEM,
                  "web/main.cpp": {"emscripten/em_js.h", "emscripten/emscripten.h"}}  # plan F10 Task 16
APP_LOCAL = {"android": ("viewer",), "web": ("viewer",)}  # the other apps whose headers an app may use; they are checked like its own
# tools/golden (test tooling, not the engine); engine/compat (standard library gaps without engine types, plan F13 Task 3)
SHARED_TOOLS = {"Compare.h", "Image.h", "Utf8.h", "FromChars.h"}


def include_error(kind: str, name: str, local: set[str], file: str = "") -> str | None:
    """Why a host must not write this #include, None when it may. `local`: the header names of the app; `file`: the path of the
    including file under apps/."""
    if file.split("/")[0] in AUDIO_APPS and kind == "<" and name.startswith("engine/audio/") and (AUDIO_HEADERS / name).is_file():
        return None
    if name.startswith(INTERNAL) or name in MOVED or name.split("/")[-1] == "RhiTypes.h":
        return "engine-internal"
    if kind == '"' and name not in local and name not in SHARED_TOOLS:
        return "not an app-local, tools/golden or engine/compat header"
    if kind == "<" and "/" in name and name not in THIRD_PARTY | PLATFORM | THIRD_PARTY_OF.get(file, set()) and not (
            file.endswith(".mm") and name in FRAMEWORKS) and not (
            name.startswith("engine/") and (REPO / "include" / name).is_file()):
        return "not a public header of include/engine"
    return None


def violations() -> list[str]:
    bad = []
    for f in sorted(APPS.rglob("*")):
        if f.suffix not in (".cpp", ".mm", ".h", ".hpp"):
            continue
        local = {p.name for d in (f.parent, APPS / "common", *(APPS / a for a in APP_LOCAL.get(f.relative_to(APPS).parts[0], ())))
                 for p in d.iterdir()}
        for m in INCLUDE.finditer(f.read_text(encoding="utf-8")):
            kind, name = m.group(1), m.group(2)
            close = '"' if kind == '"' else ">"
            rel = f"{f.relative_to(REPO).as_posix()}: #include {kind}{name}{close}"
            if why := include_error(kind, name, local, f.relative_to(APPS).as_posix()):
                bad.append(f"{rel} ({why})")
    return bad


def engine_targets(apps: Path = APPS) -> list[str]:
    out = []
    for cm in sorted(apps.rglob("CMakeLists.txt")):
        app = cm.relative_to(apps).parts[0]
        text = cm.read_text(encoding="utf-8")
        for t in re.findall(r"\bengine(?:_|::)[A-Za-z_]+", text):
            if t not in ("engine::facade", "engine_facade") and not (app in AUDIO_APPS and t in ("engine::audio", "engine_audio")):
                out.append(f"{cm.relative_to(apps.parent).as_posix()}: {t}")
    return out


class FacadeIncludes(unittest.TestCase):
    def test_apps_include_only_the_facade(self):
        self.assertEqual(violations(), [])

    def test_the_common_headers_are_checked_too(self):
        self.assertTrue((APPS / "common" / "InstallPaths.h").is_file())
        self.assertIn("engine/Settings.h", [n for _, n in INCLUDE.findall(
            (APPS / "common" / "InstallPaths.h").read_text(encoding="utf-8"))])

    def test_engine_compat_holds_no_engine_type(self):
        for h in sorted((REPO / "engine" / "compat").iterdir()):
            with self.subTest(h.name):
                self.assertEqual([n for _, n in INCLUDE.findall(h.read_text(encoding="utf-8")) if "/" in n], [])

    def test_apps_link_only_the_facade(self):
        self.assertEqual(engine_targets(), [])

    def test_check_catches_an_internal_include(self):
        # The rule itself (a regression in the pattern would make the checks above vacuous).
        for line in ('#include "rhi/Rhi.h"', '#include "rhi/RhiTypes.h"', '#include "RhiTypes.h"',
                     '#include <engine/rhi/RhiTypes.h>', '#include "../../engine/rhi/RhiTypes.h"',
                     "#include <engine/NoSuchHeader.h>", "#include <xcb/xkb.h>"):
            with self.subTest(line):
                m = INCLUDE.search(line + "\n")
                self.assertIsNotNone(m)
                self.assertIsNotNone(include_error(m.group(1), m.group(2), {"RhiTypes.h"}))
        self.assertIsNone(include_error("<", "engine/Renderer.h", set()))
        self.assertIsNone(include_error("<", "xcb/xcb.h", set(), "viewer/HostPosix.cpp"))
        self.assertIsNotNone(include_error("<", "xcb/xcb.h", set(), "viewer/main.cpp"))
        self.assertIsNotNone(include_error("<", "xcb/xcb.h", set(), "headless/HostPosix.cpp"))
        self.assertIsNone(include_error("<", "Metal/Metal.h", set(), "viewer/HostCocoa.mm"))
        self.assertIsNotNone(include_error("<", "Metal/Metal.h", set(), "viewer/main.cpp"))
        self.assertIsNotNone(include_error('"', "platform/cocoa/CocoaWindow.h", set(), "viewer/HostCocoa.mm"))
        self.assertIsNone(include_error("<", "nlohmann/json.hpp", set(), "viewer/main.cpp"))
        self.assertIsNone(include_error('"', "Compare.h", set()))  # tools/golden, for viewer --compare

    def test_headless_does_not_use_the_audio_library(self):
        header = ("<", "engine/audio/Audio.h", set())
        for app in sorted(AUDIO_APPS):
            self.assertIsNone(include_error(*header, f"{app}/main.cpp"))
        self.assertIsNotNone(include_error(*header, "headless/main.cpp"))
        self.assertIsNotNone(include_error(*header))
        self.assertIsNotNone(include_error("<", "engine/audio/NoSuchHeader.h", set(), "audio_lab/main.cpp"))
        for internal in ("audio/Impl.h", "audio/Backend.h"):
            for app in sorted(AUDIO_APPS):
                self.assertIsNotNone(include_error('"', internal, set(), f"{app}/main.cpp"))
        with tempfile.TemporaryDirectory() as d:
            for app in sorted(AUDIO_APPS | {"headless"}):
                f = Path(d) / "apps" / app / "CMakeLists.txt"
                f.parent.mkdir(parents=True)
                f.write_text(f"target_link_libraries({app} PRIVATE engine::audio)\n", encoding="utf-8")
            self.assertEqual(engine_targets(Path(d) / "apps"), ["apps/headless/CMakeLists.txt: engine::audio"])

    def test_public_headers_hold_no_pipeline_or_command_types(self):
        self.assertTrue((REPO / "engine" / "rhi" / "RhiTypes.h").is_file())
        for h in sorted((REPO / "include" / "engine").rglob("*.h")):
            with self.subTest(h.name):
                text = h.read_text(encoding="utf-8")
                self.assertNotIn("RhiTypes.h", [n.split("/")[-1] for _, n in INCLUDE.findall(text)])
                self.assertNotRegex(text, r"\b(struct|class|enum class) (GraphicsPipelineDesc|BindGroupDesc|"
                                          r"RenderPassDesc|TextureDesc|SwapchainDesc|ShaderBlob)\b")


if __name__ == "__main__":
    unittest.main()
