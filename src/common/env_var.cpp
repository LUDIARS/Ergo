#include "ergo/common/env_var.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cstdlib>
#endif

namespace ergo::common {

#ifdef _WIN32

namespace {

std::wstring widen(const char* text) {
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
    if (needed <= 1) return {};
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text, -1, wide.data(), needed);
    wide.resize(static_cast<std::size_t>(needed - 1));
    return wide;
}

std::string narrow(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int wide_length = static_cast<int>(wide.size());
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(), wide_length, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string utf8(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), wide_length, utf8.data(), needed, nullptr, nullptr);
    return utf8;
}

} // namespace

std::string env_var(const char* name) {
    const std::wstring wide_name = widen(name);
    if (wide_name.empty()) return {};
    // The first call reports the size including the terminator; the value can change in between, so retry.
    DWORD capacity = GetEnvironmentVariableW(wide_name.c_str(), nullptr, 0);
    while (capacity != 0) {
        std::wstring value(capacity, L'\0');
        const DWORD written = GetEnvironmentVariableW(wide_name.c_str(), value.data(), capacity);
        if (written == 0) return {};
        if (written < capacity) {
            value.resize(written);
            return narrow(value);
        }
        capacity = written;
    }
    return {};
}

#else

std::string env_var(const char* name) {
    const char* value = std::getenv(name);
    return value ? std::string(value) : std::string();
}

#endif

} // namespace ergo::common
