// Child process of test_process.cpp. Output is UTF-8 with "\n" line ends on every host.
//   --echo <args...>   every argument on its own line, exit 7
//   --cwd              the working directory, exit 0
//   --streams <n>      <n> lines "out" on stdout and "err" on stderr, exit 0 (more than a pipe buffer holds)
//   --signal           ends with SIGKILL (not on Windows)
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <csignal>
#endif

namespace fs = std::filesystem;

namespace {

std::string utf8(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

int run(const std::vector<std::string>& args) {
    const std::string mode = args.empty() ? std::string() : args[0];
    if (mode == "--echo") {
        for (size_t i = 1; i < args.size(); ++i) {
            std::printf("%s\n", args[i].c_str());
        }
        return 7;
    }
    if (mode == "--cwd") {
        std::printf("%s", utf8(fs::current_path()).c_str());
        return 0;
    }
    if (mode == "--streams" && args.size() == 2) {
        for (int i = std::atoi(args[1].c_str()); i > 0; --i) {
            std::fputs("out\n", stdout);
            std::fputs("err\n", stderr);
        }
        return 0;
    }
#ifndef _WIN32
    if (mode == "--signal") {
        std::raise(SIGKILL);
    }
#endif
    return 99;
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
#else
int main(int argc, char** argv) {
#endif
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        args.push_back(utf8(fs::path(argv[i])));
    }
    return run(args);
}
