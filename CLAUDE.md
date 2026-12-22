# Build and test rules for agents (minimal rebuilds)

Goal: build only what changed. A full rebuild costs tens of minutes; an incremental one costs seconds to minutes.

## Lanes

Several phases are built at the same time. Each one is a lane with its own branch and its own working tree.

- Lane working trees: `C:\Users\Heros\Desktop\Engine` (main checkout), `C:\tmp\eng-f06b`, `C:\tmp\eng-f07`,
  `C:\tmp\eng-f16`. Work only in your own lane's trees. Never touch, sync or clean another lane's.
- Reviews are pipelined: batch N+1 is implemented while batch N is reviewed at its pushed SHA.
- Keep edits to files that other lanes also change small and local. The phase plan lists the expected merge points.

## Implementers (your lane's working tree)

- Never delete `build/`, `build/<preset>/`, `third_party/tools/` or `tests/assets/glTF-Sample-Assets/`.
- Never use `--clean-first`, `--fresh`, `cmake --build ... --target clean`, or `git clean -x` here.
- Configure (`cmake --preset ...`) only once per build dir. After that, `cmake --build` re-configures by itself
  when a CMake file changes.
- While iterating, build only the target you need (`cmake --build build/win-msvc --config Debug --target <t>`)
  and run only the matching tests (`ctest --test-dir build/win-msvc -C Debug -R <regex>`).
- Run the full build plus the full `ctest` only once, just before the commit that closes the task.
- Build Release or ASan only if your task's gate asks for it. Reuse `build/asan` incrementally, the same way.

## Batch reviewers (per-task review / re-review)

This rule replaces the workflow prompt's "fresh clone, delete afterwards" step for batch reviews.

- Use the persistent review trees of your lane, `C:\tmp\eng-rev-<lane>-<n>` (e.g. `C:\tmp\eng-rev-f07-1`). `<n>` is 1 or
  2: take the one no other reviewer of the lane is using. Do not delete them afterwards. If a tree does not exist
  yet, `git clone https://github.com/qwertyu131/Engine C:\tmp\eng-rev-<lane>-<n>`.
- Sync the tree to exactly the pushed commit under review (`<sha>`; the branch may already be ahead of it):
  ```
  git -C <tree> fetch origin
  git -C <tree> checkout -f --detach <sha>
  git -C <tree> clean -ffdx -e build/ -e third_party/tools/ -e tests/assets/glTF-Sample-Assets/ -e tests/assets/tools/ -e tests/assets/environments/
  ```
  After the sync, `git -C <tree> status --porcelain` must print nothing, `git rev-parse HEAD` must equal `<sha>`, and
  `git merge-base --is-ancestor <sha> origin/<branch>` must succeed. This proves the source matches origin; only the
  build outputs are reused.
- Then run the fetch scripts. They reuse what is already present: the Tint build dir is keyed by the repo path,
  so a fixed path means no Tint rebuild.
- Then do an incremental `cmake --build`, followed by the full gate tests. Re-run configure only if the build
  dir is missing.
- The FINAL phase gate is the exception. It still uses a fresh clone at a new short path (e.g. `C:\tmp\<phase>g`),
  builds from scratch, and deletes that clone afterwards. This proves a clean build works.

## Bench lock (`C:\tmp\eng-bench.lock`)

A benchmark needs the whole machine. The lock is a directory, so creating it is atomic.

- **To bench:** `mkdir C:\tmp\eng-bench.lock` (Git Bash: `mkdir /c/tmp/eng-bench.lock`, without `-p`). If it fails, another
  lane holds the lock: wait and retry. Then write `owner.txt` into it (lane, task, start time), and wait until no build
  or test process of any lane runs (cl, link, MSBuild, cmake, ctest, headless, viewer, `*_tests`). Only then bench.
  Remove your own lock afterwards, also when the bench failed.
- **Everyone else:** before you start a build, a test, a golden run or a viewer, check for the lock. While it exists, do
  not start one; poll about every 30 s. Work that is already running may finish.
- Never remove a lock you did not create. If one looks stale (older than 3 hours, no bench process), report it to the
  coordinator.
- Hold the lock only for the bench itself: build the binaries first.

## General

- MSVC builds run in parallel (`/MP` in CMakeLists.txt, `-maxCpuCount` in Directory.Build.rsp). Do not add `-m:1`.
- Use `ctest -j 8`.
- Never kill processes you did not start.
