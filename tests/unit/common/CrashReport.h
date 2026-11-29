// Crash report for the GPU test executables (plan F4 Task 2 review: intermittent SIGSEGV under `ctest -j 8`).
// installCrashReport() adds a first-chance vectored exception handler (doctest's own SEH filter is a top-level
// filter installed per test case, so only a vectored handler sees the fault with its context). On the first 3 access
// violations / stack overflows / heap corruptions / illegal instructions of the process it:
//   - prints the exception (code, address, AV read / write target, thread id, faulting module) and the faulting
//     thread's stack as raw module+offset frames (no in-process symbolization, which can block on the loader lock;
//     symbolize offline), plus the doctest test case running at the time, to stdout (ctest keeps it);
//   - when %ENG_CRASH_DUMP_DIR% is set, writes a minidump crash_<exe>_<pid>_0.dmp there (first report only) for
//     `cdb -z <dmp> -c ".ecxr; kn; ~*kn; q"`.
// Reports are serialized (a second faulting thread waits for the first report).
// It then returns EXCEPTION_CONTINUE_SEARCH: a handled exception still runs its handler, an unhandled one still
// reaches doctest's report. No effect off Windows.
#pragma once

namespace eng::test {
void installCrashReport();
}
