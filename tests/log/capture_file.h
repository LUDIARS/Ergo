#pragma once
/// File helpers shared by the log tests' stdout / stderr capture.
/// On the MSVC ABI (cl and clang-cl) fopen / freopen are deprecated (C4996) and Lorica turns that into
/// an error (/we4996). Their *_s forms are no use here: they open the file without sharing, so the capture
/// file that stdout is writing could not be opened again to read it back. The MSVC path therefore opens
/// with _SH_DENYNO (_sopen_s + _dup2 onto the stream's descriptor, and _fsopen), like the standard calls do.
#include <cstdio>
#include <string>

#ifdef _MSC_VER
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#endif

namespace ergo_log_test {

/// Open `path` with `mode`, shared for reading and writing; nullptr when it cannot be opened.
inline std::FILE* open_file(const std::string& path, const char* mode) {
#ifdef _MSC_VER
    return _fsopen(path.c_str(), mode, _SH_DENYNO);
#else
    return std::fopen(path.c_str(), mode);
#endif
}

/// Point `stream` (stdout / stderr) at `path`, truncated (text mode, like freopen "w+").
/// The caller flushes `stream` first and restores its descriptor afterwards. False when it fails.
inline bool redirect_stream(const std::string& path, std::FILE* stream) {
#ifdef _MSC_VER
    int fd = -1;
    if (_sopen_s(&fd, path.c_str(), _O_CREAT | _O_TRUNC | _O_RDWR | _O_TEXT, _SH_DENYNO,
                 _S_IREAD | _S_IWRITE) != 0) {
        return false;
    }
    const bool ok = _dup2(fd, _fileno(stream)) == 0;
    _close(fd);
    return ok;
#else
    return std::freopen(path.c_str(), "w+", stream) != nullptr;
#endif
}

/// Whole contents of `path` (empty when it cannot be opened).
inline std::string read_file(const std::string& path) {
    std::FILE* file = open_file(path, "rb");
    if (!file) return {};
    std::string contents;
    char chunk[256];
    std::size_t read_bytes = 0;
    while ((read_bytes = std::fread(chunk, 1, sizeof(chunk), file)) > 0) {
        contents.append(chunk, read_bytes);
    }
    std::fclose(file);
    return contents;
}

} // namespace ergo_log_test
