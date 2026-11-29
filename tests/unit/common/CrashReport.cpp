// See CrashReport.h.
#include "CrashReport.h"

// renderer_reference_tests defines DOCTEST_CONFIG_IMPLEMENT for the whole target: the implementation lives in its
// main TU only.
#undef DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// dbghelp.h after windows.h.
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#endif

namespace {

// The doctest test case running now (a listener keeps it; read by the handler, so a fixed buffer, no allocation).
char g_testCase[512] = "(none)";

struct CurrentTestListener : doctest::IReporter {
    explicit CurrentTestListener(const doctest::ContextOptions&) {}
    void report_query(const doctest::QueryData&) override {}
    void test_run_start() override {}
    void test_run_end(const doctest::TestRunStats&) override {}
    void test_case_start(const doctest::TestCaseData& d) override {
        std::snprintf(g_testCase, sizeof(g_testCase), "%s(%u): %s", d.m_file.c_str(), d.m_line, d.m_name);
    }
    void test_case_reenter(const doctest::TestCaseData&) override {}
    void test_case_end(const doctest::CurrentTestCaseStats&) override {}
    void test_case_exception(const doctest::TestCaseException&) override {}
    void subcase_start(const doctest::SubcaseSignature&) override {}
    void subcase_end() override {}
    void log_assert(const doctest::AssertData&) override {}
    void log_message(const doctest::MessageData&) override {}
    void test_case_skipped(const doctest::TestCaseData&) override {}
};
DOCTEST_REGISTER_LISTENER("eng_crash_report_current_test", 0, CurrentTestListener);

#ifdef _WIN32
std::atomic<int> g_reports{0};
constexpr int kMaxReports = 3; // a driver may raise and handle a first-chance AV itself: keep the next ones too
// One report at a time: two threads inside MiniDumpWriteDump suspend each other (seen: two nvoglv64 worker threads
// faulting together deadlocked rhi_unit_tests). A second faulting thread waits here until the first report is done.
CRITICAL_SECTION g_reportLock;

const char* codeName(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "EXCEPTION_ACCESS_VIOLATION";
    case EXCEPTION_STACK_OVERFLOW: return "EXCEPTION_STACK_OVERFLOW";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "EXCEPTION_ILLEGAL_INSTRUCTION";
    case 0xC0000374: return "STATUS_HEAP_CORRUPTION";
    case 0xC0000409: return "STATUS_STACK_BUFFER_OVERRUN";
    default: return nullptr;
    }
}

// "<module>+0x<offset>" without taking a loader lock: RtlPcToFileHeader (the exception dispatcher's own lookup) gives
// the image base, the name comes from the mapped image: its export directory (a DLL's own name), else its CodeView
// PDB name (an .exe), else its base address.
void moduleOf(DWORD64 addr, char* out, size_t n) {
    void* base = nullptr;
    RtlPcToFileHeader(reinterpret_cast<PVOID>(addr), &base);
    if (base == nullptr) {
        std::snprintf(out, n, "?");
        return;
    }
    const auto* bytes = static_cast<const unsigned char*>(base);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(bytes);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(bytes + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    const unsigned long long offset = addr - reinterpret_cast<DWORD64>(base);
    if (dir.VirtualAddress != 0 && dir.Size >= sizeof(IMAGE_EXPORT_DIRECTORY)) {
        const auto* exp = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(bytes + dir.VirtualAddress);
        std::snprintf(out, n, "%.64s+0x%llx", reinterpret_cast<const char*>(bytes + exp->Name), offset);
        return;
    }
    // No exports (an .exe): the CodeView record's PDB name names the image.
    const IMAGE_DATA_DIRECTORY& dbg = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    const auto* entries = reinterpret_cast<const IMAGE_DEBUG_DIRECTORY*>(bytes + dbg.VirtualAddress);
    for (size_t i = 0; dbg.VirtualAddress != 0 && i < dbg.Size / sizeof(IMAGE_DEBUG_DIRECTORY); ++i) {
        const unsigned char* cv = bytes + entries[i].AddressOfRawData;
        if (entries[i].Type == IMAGE_DEBUG_TYPE_CODEVIEW && entries[i].AddressOfRawData != 0 &&
            entries[i].SizeOfData > 24 && std::memcmp(cv, "RSDS", 4) == 0) {
            const char* pdb = reinterpret_cast<const char*>(cv + 24); // RSDS, GUID (16), age (4), path
            const char* slash = std::strrchr(pdb, '\\');
            std::snprintf(out, n, "%.64s+0x%llx", slash != nullptr ? slash + 1 : pdb, offset);
            return;
        }
    }
    std::snprintf(out, n, "image@0x%llx+0x%llx", static_cast<unsigned long long>(reinterpret_cast<DWORD64>(base)),
                  offset);
}

void writeDump(EXCEPTION_POINTERS* ep, int index) {
    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    const char* base = std::strrchr(exe, '\\');
    std::string name = base != nullptr ? base + 1 : exe;
    if (const size_t dot = name.rfind('.'); dot != std::string::npos) {
        name.resize(dot);
    }
    char dir[MAX_PATH] = {};
    const DWORD dl = GetEnvironmentVariableA("ENG_CRASH_DUMP_DIR", dir, MAX_PATH);
    std::string path = (dl > 0 && dl < MAX_PATH) ? std::string(dir) + "\\" : std::string();
    path += "crash_" + name + "_" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(index) + ".dmp";
    HANDLE f = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        std::printf("[crash] minidump: cannot create %s (error %lu)\n", path.c_str(), GetLastError());
        return;
    }
    MINIDUMP_EXCEPTION_INFORMATION mei{};
    mei.ThreadId = GetCurrentThreadId();
    mei.ExceptionPointers = ep;
    mei.ClientPointers = FALSE;
    const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo |
                                                 MiniDumpWithUnloadedModules | MiniDumpWithProcessThreadData |
                                                 MiniDumpWithHandleData | MiniDumpWithDataSegs);
    const BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f, type, &mei, nullptr, nullptr);
    const DWORD err = ok ? 0 : GetLastError();
    CloseHandle(f);
    char full[MAX_PATH] = {};
    GetFullPathNameA(path.c_str(), MAX_PATH, full, nullptr);
    if (ok) {
        std::printf("[crash] minidump written: %s\n", full);
    } else {
        std::printf("[crash] minidump failed: %s (error %lu)\n", full, err);
    }
}

// The faulting thread's stack as raw module+offset frames, unwound with the x64 unwind tables (RtlLookupFunctionEntry /
// RtlVirtualUnwind, what the exception dispatcher itself uses). No symbolization in the faulting process: dbghelp's
// SymInitialize / StackWalk64 can block on the loader lock a suspended driver thread holds (review of f04.t02).
// Symbolize offline: `llvm-symbolizer --obj=<module> <offset>` or `cdb -z <dmp>` (ENG_CRASH_DUMP_DIR).
void printStack(const CONTEXT& faultCtx) {
#if defined(_M_X64)
    CONTEXT ctx = faultCtx;
    if (ctx.Rip == 0) {
        // A call through a null pointer: no frame at 0; the caller's return address is on top of the stack.
        std::printf("[crash]   #-- 0x0 (called through a null pointer; the stack below starts at the caller)\n");
        ctx.Rip = *reinterpret_cast<const DWORD64*>(ctx.Rsp);
        ctx.Rsp += 8;
    }
    for (int i = 0; i < 64 && ctx.Rip != 0; ++i) {
        char mod[MAX_PATH + 32];
        moduleOf(ctx.Rip, mod, sizeof(mod));
        std::printf("[crash]   #%02d 0x%llx %s\n", i, static_cast<unsigned long long>(ctx.Rip), mod);
        DWORD64 imageBase = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &imageBase, nullptr);
        if (fn == nullptr) {
            // A leaf function (no unwind data): the return address is on top of the stack.
            ctx.Rip = *reinterpret_cast<const DWORD64*>(ctx.Rsp);
            ctx.Rsp += 8;
        } else {
            void* handlerData = nullptr;
            DWORD64 establisherFrame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, fn, &ctx, &handlerData, &establisherFrame, nullptr);
        }
    }
#else
    (void)faultCtx;
    std::printf("[crash]   (stack walk: x64 only)\n");
#endif
}

LONG CALLBACK onException(EXCEPTION_POINTERS* ep) {
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    const char* name = codeName(code);
    if (name == nullptr) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    EnterCriticalSection(&g_reportLock);
    struct Leave {
        ~Leave() { LeaveCriticalSection(&g_reportLock); }
    } leave;
    const int index = g_reports.fetch_add(1);
    if (index >= kMaxReports) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const auto addr = reinterpret_cast<DWORD64>(ep->ExceptionRecord->ExceptionAddress);
    char mod[MAX_PATH + 32];
    moduleOf(addr, mod, sizeof(mod));
    std::printf("\n[crash] first-chance %s (0x%08lx) at 0x%llx (%s), thread %lu\n", name, code,
                static_cast<unsigned long long>(addr), mod, GetCurrentThreadId());
    if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
        const ULONG_PTR kind = ep->ExceptionRecord->ExceptionInformation[0];
        std::printf("[crash] %s of address 0x%llx\n", kind == 0 ? "read" : (kind == 1 ? "write" : "DEP execute"),
                    static_cast<unsigned long long>(ep->ExceptionRecord->ExceptionInformation[1]));
    }
    {
        // The faulting thread's start address and age (a driver thread left from an earlier device shows up here).
        using QueryFn = LONG(WINAPI*)(HANDLE, int, PVOID, ULONG, PULONG);
        const auto query = reinterpret_cast<QueryFn>(
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread")));
        DWORD64 start = 0;
        if (query != nullptr) {
            query(GetCurrentThread(), 9 /* ThreadQuerySetWin32StartAddress */, &start, sizeof(start), nullptr);
        }
        char smod[MAX_PATH + 32];
        moduleOf(start, smod, sizeof(smod));
        FILETIME tc{}, te{}, tk{}, tu{}, pc{}, pe{}, pk{}, pu{}, now{};
        GetThreadTimes(GetCurrentThread(), &tc, &te, &tk, &tu);
        GetProcessTimes(GetCurrentProcess(), &pc, &pe, &pk, &pu);
        GetSystemTimeAsFileTime(&now);
        const auto ticks = [](FILETIME f) { return (ULONGLONG(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
        std::printf("[crash] thread start 0x%llx (%s); created %.3f s after the process, %.3f s ago\n",
                    static_cast<unsigned long long>(start), smod, double(ticks(tc) - ticks(pc)) * 1e-7,
                    double(ticks(now) - ticks(tc)) * 1e-7);
    }
    std::printf("[crash] test case: %s\n", g_testCase);
    std::fflush(stdout);
    // The minidump only on request (ENG_CRASH_DUMP_DIR set) and only for the first report: MiniDumpWriteDump in the
    // faulting process can still block on the loader lock held by a thread it suspended.
    char dumpDir[8];
    if (index == 0 && GetEnvironmentVariableA("ENG_CRASH_DUMP_DIR", dumpDir, sizeof(dumpDir)) > 0) {
        writeDump(ep, index);
    }
    std::fflush(stdout);
    if (code != EXCEPTION_STACK_OVERFLOW) {
        printStack(*ep->ContextRecord);
    }
    std::printf("[crash] (first chance: a handler may still catch it; an unhandled one is reported by doctest)\n");
    std::fflush(stdout);
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

} // namespace

namespace eng::test {
void installCrashReport() {
#ifdef _WIN32
    InitializeCriticalSection(&g_reportLock);
    AddVectoredExceptionHandler(1, onException);
#endif
}
} // namespace eng::test
