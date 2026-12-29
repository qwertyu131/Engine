"""Plan F17: the audio library stays separate, silent in tests, and clean in its callback.

  - nothing on the renderer's side (its libraries, include/, apps/headless) names the audio library;
  - a test program links engine_audio_test, which holds no hardware backend, never the real library; the one exception is the
    package consumer of plan F17 Task 9, which only renders offline;
  - the public audio headers name no third-party type;
  - the sources of the audio callback (engine/audio/rt) hold no lock, allocation, log or exception by name.
"""
from __future__ import annotations

import re
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
RENDERER_SIDE = [f"engine/{d}" for d in ("rhi", "asset", "scene", "interactivity", "renderer", "ui", "platform")] + \
    ["include", "apps/headless"]
SOURCES = {".h", ".hpp", ".inl", ".c", ".cpp", ".m", ".mm", ".txt", ".cmake"}
CONSUMER = "tests/install/audio_consumer"

# The library, not the word: glTF has extensions with "audio" in their names.
AUDIO = re.compile(r"\bengine_audio|\bengine::audio\b|\beng::audio\b|namespace\s+audio\b|[<\"](engine/)?audio/")
BANNED = re.compile(r"\b(std::(recursive_|shared_|timed_)?mutex|lock_guard|unique_lock|scoped_lock|condition_variable|"
                    r"ENG_LOG\w*|malloc|calloc|realloc|new|std::function|throw)\b")
COMMENT_OR_TEXT = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"', re.S)
CMAKE_COMMENT = re.compile(r"#[^\n]*")


def files_below(root: Path) -> list[Path]:
    return [f for f in sorted(root.rglob("*")) if f.is_file() and f.suffix in SOURCES]


def references_to_audio(repo: Path) -> list[str]:
    out = []
    for directory in RENDERER_SIDE:
        for f in files_below(repo / directory):
            text = f.read_text(encoding="utf-8", errors="replace")
            out += [f"{f.relative_to(repo).as_posix()}: {m.group(0)}" for m in AUDIO.finditer(text)]
    return out


def targets_linking(root: Path, library: str) -> list[str]:
    """The directories below `root` (relative to its parent) whose CMakeLists.txt links `library`, by either of its names."""
    names = {library, library.replace("::", "_")}
    out = []
    for cm in sorted(root.rglob("CMakeLists.txt")):
        text = CMAKE_COMMENT.sub("", cm.read_text(encoding="utf-8"))
        words = {w for args in re.findall(r"\btarget_link_libraries\s*\(([^)]*)\)", text) for w in args.split()}
        if words & names:
            out.append(cm.parent.relative_to(root.parent).as_posix())
    return out


def consumer_exists(repo: Path) -> bool:
    return (repo / CONSUMER).is_dir()


def public_audio_headers_text() -> str:
    headers = files_below(REPO / "engine/audio/include")
    assert headers, "no public audio headers found"
    return "\n".join(h.read_text(encoding="utf-8") for h in headers)


def banned_words(root: Path) -> list[str]:
    """Comments and string literals do not count."""
    out = []
    for f in files_below(root):
        code = COMMENT_OR_TEXT.sub(lambda m: "\n" * m.group(0).count("\n") + " ", f.read_text(encoding="utf-8"))
        for number, line in enumerate(code.splitlines(), 1):
            if line.lstrip().startswith("#include"):
                continue
            out += [f"{f.relative_to(root).as_posix()}:{number}: {m.group(0)}" for m in BANNED.finditer(line)]
    return out


class AudioIsolation(unittest.TestCase):
    def test_renderer_side_never_names_audio(self):
        self.assertTrue(all((REPO / d).is_dir() for d in RENDERER_SIDE))
        self.assertEqual(references_to_audio(REPO), [])

    def test_only_the_test_variant_in_test_programs(self):
        # tests/web/audio tests the backend of the browser, only in a web build. A page has the devices that the browser gives it,
        # whatever it links; tests/web/audio/firefox.mjs starts one without speakers and with a fake microphone.
        self.assertEqual(targets_linking(REPO / "tests", "engine::audio"), [CONSUMER][:consumer_exists(REPO)] + ["tests/web/audio"])
        self.assertEqual(targets_linking(REPO / "tests", "engine_audio_test"), ["tests/unit/audio"])

    def test_public_headers_name_no_third_party_type(self):
        self.assertNotRegex(public_audio_headers_text(), r"\bma_[a-z]|miniaudio|stb_vorbis|Opus|IPL")

    def test_rt_sources_use_no_banned_word(self):
        self.assertGreater(len(files_below(REPO / "engine/audio/rt")), 10)
        self.assertEqual(banned_words(REPO / "engine/audio/rt"), [])


class TheChecksFindWhatTheyLookFor(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)
        self.root = Path(self.dir.name)

    def write(self, name: str, text: str) -> None:
        f = self.root / name
        f.parent.mkdir(parents=True, exist_ok=True)
        f.write_text(text, encoding="utf-8")

    def test_references(self):
        self.write("engine/renderer/A.cpp", '#include <engine/audio/Audio.h>\n// KHR_audio_graph is no reference\n')
        self.write("engine/ui/B.cpp", '#include "audio/Impl.h"\n')
        self.write("engine/scene/CMakeLists.txt", "target_link_libraries(x engine::audio)\n")
        self.write("include/engine/C.h", "namespace eng::audio { class Audio; }\n")
        self.assertEqual([r.split(":")[0] for r in references_to_audio(self.root)],
                         ["engine/scene/CMakeLists.txt", "engine/renderer/A.cpp", "engine/ui/B.cpp", "include/engine/C.h"])

    def test_links(self):
        self.write("tests/a/CMakeLists.txt", "target_link_libraries(a PRIVATE\n  engine::audio doctest)\n")
        self.write("tests/b/CMakeLists.txt", "target_link_libraries(b PRIVATE engine_audio)\n")
        self.write("tests/c/CMakeLists.txt", "# engine::audio\ntarget_link_libraries(c PRIVATE engine_audio_test)\n")
        self.assertEqual(targets_linking(self.root / "tests", "engine::audio"), ["tests/a", "tests/b"])

    def test_banned(self):
        bad = ["std::mutex m;", "std::lock_guard l(m);", 'ENG_LOG_WARN("x");', "auto* p = malloc(4);", "auto* p = new int;",
               "std::function<void()> f;", "throw 1;"]
        for i, line in enumerate(bad):
            self.write(f"rt/bad{i}.cpp", f"// a new voice\n{line}\n")
        self.write("rt/good.cpp", '/* throw\n new */ int renewed = 0; // malloc\nconst char* t = "new throw";\n')
        self.assertEqual([b.split(": ")[0] for b in banned_words(self.root / "rt")], [f"bad{i}.cpp:2" for i in range(len(bad))])


if __name__ == "__main__":
    unittest.main()
