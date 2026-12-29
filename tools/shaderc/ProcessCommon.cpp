// The part of Process.h that is the same on every host: UTF-8 paths, temp directories, whole files.
#include "Process.h"

#include <atomic>
#include <chrono>
#include <fstream>
#include <stdexcept>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h> // not <process.h>: that name finds our Process.h
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace eng::sc {

fs::path fromUtf8(std::string_view utf8) {
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string toUtf8(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

Arg::Arg(std::string_view utf8) : value(fromUtf8(utf8).native()) {}

namespace {

#ifdef _WIN32
unsigned long processId() {
    return GetCurrentProcessId();
}

fs::path tempBase() {
    return fs::temp_directory_path() / "eng-shaderc";
}
#else
pid_t processId() {
    return getpid();
}

// /tmp belongs to all users: one directory per user, so that nobody meets the directory of somebody else.
fs::path tempBase() {
    return fs::temp_directory_path() / ("eng-shaderc-" + std::to_string(getuid()));
}
#endif

} // namespace

TempDir::TempDir() {
    static std::atomic<unsigned> counter{0};
    const fs::path base = tempBase();
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    for (int attempt = 0;; ++attempt) {
        if (attempt == 1000) {
            throw std::runtime_error("shaderc: cannot create a temp directory under '" + toUtf8(base) + "'");
        }
        fs::path candidate = base / (std::to_string(processId()) + "-" + std::to_string(counter++) + "-" +
                                     std::to_string(ticks));
        std::error_code ec;
        fs::create_directories(base, ec);
        if (fs::create_directory(candidate, ec)) {
            path_ = std::move(candidate);
            return;
        }
    }
}

TempDir::~TempDir() {
    std::error_code ec;
    fs::remove_all(path_, ec);
}

std::expected<std::vector<uint8_t>, std::string> readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) {
        return std::unexpected("cannot read '" + toUtf8(p) + "'");
    }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return data;
}

std::expected<void, std::string> writeFile(const fs::path& p, const void* data, size_t size) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) {
        return std::unexpected("cannot write '" + toUtf8(p) + "'");
    }
    f.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!f) {
        return std::unexpected("write failed for '" + toUtf8(p) + "'");
    }
    return {};
}

} // namespace eng::sc
