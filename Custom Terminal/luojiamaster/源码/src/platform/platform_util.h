#pragma once

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#ifdef _WIN32
#include <windows.h>
#endif

namespace RoboGo::platform_util {

inline std::filesystem::path PathFromUtf8(std::string_view value) {
#ifdef _WIN32
    if (value.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                         static_cast<int>(value.size()), nullptr, 0);
    if (size <= 0) throw std::runtime_error("Invalid UTF-8 path");
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                           static_cast<int>(value.size()), wide.data(), size) != size)
        throw std::runtime_error("Cannot convert UTF-8 path");
    return std::filesystem::path(wide);
#else
    return std::filesystem::path(value);
#endif
}

inline std::string PathToUtf8(const std::filesystem::path &value) {
    const auto utf8 = value.u8string();
    return std::string(reinterpret_cast<const char *>(utf8.data()), utf8.size());
}

inline std::ifstream OpenBinaryInput(std::string_view path) {
    return std::ifstream(PathFromUtf8(path), std::ios::binary);
}

inline std::ofstream OpenUtf8Output(std::string_view path) {
    return std::ofstream(PathFromUtf8(path), std::ios::binary | std::ios::trunc);
}

inline std::filesystem::path ExecutableDirectory() {
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (size == 0 || size >= buffer.size()) throw std::runtime_error("Cannot resolve executable path");
    buffer.resize(size);
    return std::filesystem::path(buffer).parent_path();
#else
    return std::filesystem::read_symlink("/proc/self/exe").parent_path();
#endif
}

#ifndef _WIN32
inline std::filesystem::path UserDirectory(const char* variable, const char* fallback) {
    if (const char* value = std::getenv(variable); value && std::filesystem::path(value).is_absolute())
        return std::filesystem::path(value) / "luojiamaster";
    const char* home = std::getenv("HOME");
    if (!home || !std::filesystem::path(home).is_absolute())
        throw std::runtime_error("Missing absolute HOME or XDG directory");
    return std::filesystem::path(home) / fallback / "luojiamaster";
}
#endif

inline std::filesystem::path ConfigDirectory() {
#ifdef _WIN32
    return ExecutableDirectory();
#else
    return UserDirectory("XDG_CONFIG_HOME", ".config");
#endif
}

inline std::filesystem::path DefaultLogDirectory() {
#ifdef _WIN32
    const wchar_t* root = _wgetenv(L"LOCALAPPDATA");
    if (!root || !std::filesystem::path(root).is_absolute())
        throw std::runtime_error("Cannot locate LOCALAPPDATA for logs");
    return std::filesystem::path(root) / L"luojiamaster" / L"logs";
#else
    return UserDirectory("XDG_STATE_HOME", ".local/state") / "logs";
#endif
}

} // namespace RoboGo::platform_util
