#pragma once
#include "ergo/atlas/atlas.h"
#include <filesystem>
#include <string>
#include <vector>

namespace ergo::atlas {
struct FileArtifact {
    std::string filename;
    std::string bytes;
};
struct PackageResult {
    std::string error;
    std::vector<FileArtifact> files; // manifest.json then page-<index>.tga
    explicit operator bool() const noexcept { return error.empty(); }
};
// Strict normalized ergo-atlas-input/1 JSON -> manifest and RGBA TGA pages.
// No disk effects; an invalid document returns no files.
PackageResult build_package(const std::string& json, const Options& options = {});
// Read a bounded input file and create a NEW output directory. Never replaces
// an existing directory or file. On error, no completed package is returned.
PackageResult build_package_file(const std::filesystem::path& input,
                                 const std::filesystem::path& output_dir,
                                 const Options& options = {});
// Portable HTTP response envelope containing manifest and all file bytes in hex.
std::string package_response(const PackageResult& result);
} // namespace ergo::atlas
