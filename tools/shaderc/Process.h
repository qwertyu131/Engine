#pragma once
// Child processes and temp files for shaderc. Arguments are passed in the native form of a path: UTF-16 on Windows
// (CreateProcessW, Process.cpp), bytes elsewhere (posix_spawn, ProcessPosix.cpp), so non-ASCII paths reach the tools
// intact; never system()/_popen (ANSI codepage, shell quoting).
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace eng::sc {

std::filesystem::path fromUtf8(std::string_view utf8);
std::string toUtf8(const std::filesystem::path& p);

// One command-line argument: either UTF-8 text or a path.
struct Arg {
    std::filesystem::path::string_type value; // wchar_t on Windows, char elsewhere
    Arg(const char* utf8) : Arg(std::string_view(utf8)) {}
    Arg(std::string_view utf8);
    Arg(const std::string& utf8) : Arg(std::string_view(utf8)) {}
    Arg(const std::filesystem::path& p) : value(p.native()) {}
};

struct ProcessResult {
    int exitCode = -1; // 128 + signal for a child that a signal ended (not on Windows)
    std::string output; // stdout + stderr, as the tool wrote it
};

// Runs `exe args...` in `cwd`; error only if the process could not be started.
std::expected<ProcessResult, std::string> runProcess(const std::filesystem::path& exe, const std::vector<Arg>& args,
                                                     const std::filesystem::path& cwd);

// Unique directory under %TEMP%/eng-shaderc (Linux: $TMPDIR or /tmp, eng-shaderc-<uid>), removed on destruction.
class TempDir {
public:
    TempDir();
    ~TempDir();
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

std::expected<std::vector<uint8_t>, std::string> readFile(const std::filesystem::path& p);
std::expected<void, std::string> writeFile(const std::filesystem::path& p, const void* data, size_t size);
inline std::expected<void, std::string> writeFile(const std::filesystem::path& p, std::string_view s) {
    return writeFile(p, s.data(), s.size());
}

} // namespace eng::sc
