#pragma once
// Where an app finds its data (plan F7 Task 8): an explicit option, else the install root (cmake --install), else the
// build-tree path compiled in.
#include <engine/Settings.h>

#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>

#include <cstdint>
#endif

namespace eng::app {

// The running program's file; empty when it is not known.
inline std::filesystem::path executablePath() {
#if defined(_WIN32)
    for (std::wstring name(260, L'\0'); name.size() <= 32768; name.resize(name.size() * 2)) {
        const DWORD n = GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
        if (n == 0) {
            return {};
        }
        if (n < name.size()) {
            name.resize(n);
            return name;
        }
    }
    return {};
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size); // the size with the terminator
    std::string name(size, '\0');
    if (_NSGetExecutablePath(name.data(), &size) != 0) {
        return {};
    }
    // That is the path the program was started with; it can hold links and "..".
    std::error_code ec;
    std::filesystem::path p = std::filesystem::canonical(name.c_str(), ec);
    return ec ? std::filesystem::path() : p;
#else
    std::error_code ec;
    std::filesystem::path p = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::filesystem::path() : p;
#endif
}

// `<exe dir>/..` when it is an install (it holds shaders/spirv.shaderpack), else nothing.
inline std::optional<std::filesystem::path> installRoot() {
    const std::filesystem::path exe = executablePath();
    if (exe.empty()) {
        return std::nullopt;
    }
    std::filesystem::path root = exe.parent_path().parent_path();
    std::error_code ec;
    if (!std::filesystem::is_regular_file(root / "shaders" / "spirv.shaderpack", ec)) {
        return std::nullopt;
    }
    return root;
}

// `option` (UTF-8) when given, else <install root>/<sub>, else `buildTree` (UTF-8, null = none: an empty path).
inline std::filesystem::path dataDir(const std::string& option, const std::optional<std::filesystem::path>& root,
                                     const char* sub, const char* buildTree) {
    const auto fromUtf8 = [](const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); };
    if (!option.empty()) {
        return fromUtf8(option);
    }
    if (root) {
        return *root / sub;
    }
    return buildTree ? fromUtf8(buildTree) : std::filesystem::path();
}

// The default environment (an HDR of the test data) is not installed: without <assetDir>/environments the built-in one
// is the project default. Call it before the ini layers, which can still set r.IBL.Environment. True when it was set.
inline bool useBuiltinEnvironment(Settings& settings, const std::filesystem::path& assetDir) {
    std::error_code ec;
    if (std::filesystem::is_directory(assetDir / "environments", ec)) {
        return false;
    }
    settings.registry().setOrDefer("r.IBL.Environment", "builtin", CVarSource::ProjectIni, "install");
    return true;
}

} // namespace eng::app
