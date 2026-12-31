// examples/situation_observe - keeps a trace of a scripted walk through a fictional harbor with
// TraceWriter. The analysis of the trace is ergo_situation_cli's part (README.md).
//
//   ergo_example_situation_observe --out <dir>   write the trace to <dir>/run-01 (the folder must exist)
//   ergo_example_situation_observe --check       keep it in a temporary folder and compare it, byte by
//                                                byte, with the one in data/run-01

#include "harbor_walk.h"

#include "ergo/situation/value.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

#ifndef SITUATION_OBSERVE_DATA_DIR
#define SITUATION_OBSERVE_DATA_DIR "data"
#endif

namespace {

namespace fs = std::filesystem;

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

/// The trace's text may have been checked out with CRLF; the pictures are compared as they are.
std::string without_cr(const std::string& text) {
    std::string out;
    for (const char c : text) {
        if (c != '\r') out.push_back(c);
    }
    return out;
}

int compare(const fs::path& made, const fs::path& kept) {
    int             differences = 0, files = 0;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(made / "shots", ec)) {
        ++files;
        const fs::path name = fs::path("shots") / entry.path().filename();
        if (read_file(entry.path()) == read_file(kept / name)) continue;
        std::printf("  different: %s\n", name.generic_string().c_str());
        ++differences;
    }
    ++files;
    if (without_cr(read_file(made / "trace.jsonl")) != without_cr(read_file(kept / "trace.jsonl"))) {
        std::printf("  different: trace.jsonl\n");
        ++differences;
    }
    std::printf("differences: %d (%d files)\n", differences, files);
    return differences == 0 && files > 1 ? 0 : 1;
}

int check() {
    if (!ergo::situation::dev_build()) {
        std::printf("this build keeps no traces: nothing to compare\n");
        return 0;
    }
    const auto     stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path root  = fs::temp_directory_path() / ("ergo_situation_observe_" + std::to_string(stamp));
    fs::create_directories(root);
    std::string err;
    int         code = 1;
    if (harbor_walk::record_walk(root.u8string(), "run-01", err)) {
        code = compare(root / "run-01", fs::u8path(SITUATION_OBSERVE_DATA_DIR) / "run-01");
    } else {
        std::fprintf(stderr, "error: %s\n", err.c_str());
    }
    std::error_code ec;
    fs::remove_all(root, ec);
    return code;
}

} // namespace

int main(int argc, char** argv) {
    const std::string option = argc > 1 ? argv[1] : "";
    if (option == "--check" && argc == 2) return check();
    if (option != "--out" || argc != 3) {
        std::fprintf(stderr, "usage: ergo_example_situation_observe --out <dir> | --check\n");
        return 2;
    }
    std::string err;
    if (!harbor_walk::record_walk(argv[2], "run-01", err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    std::printf("wrote %s/run-01\n", argv[2]);
    return 0;
}
