#pragma once
#include "ergo/atlas/package.h"
namespace ergo::atlas::detail {
std::vector<FileArtifact> encode_package_output(const Output& output);
}
