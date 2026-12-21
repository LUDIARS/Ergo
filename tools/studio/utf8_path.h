#pragma once
/// UTF-8 text -> path for the Studio application. std::filesystem::u8path is
/// deprecated in C++20 and rejected by Lorica's /we4996 on MSVC.
#include <filesystem>
#include <string>

inline std::filesystem::path utf8_path(const std::string& text) {
#ifdef __cpp_char8_t
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
#else
    return std::filesystem::u8path(text);
#endif
}
