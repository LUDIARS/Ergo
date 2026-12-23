#pragma once

#include "ergo/situation/analysis.h"

#include <string>

namespace ergo::situation_cli {

struct CliArgs {
    std::string                         root;                      // "" (only with --check) = the example of the source tree
    std::string                         config = "analysis.json";
    ergo::situation::AnalysisOverrides  overrides;
    bool                                check = false;
};

/// False with a reason for an unknown option or a missing value.
bool parse_args(int argc, const char* const* argv, CliArgs& out, std::string& err);

const char* usage_text();

} // namespace ergo::situation_cli
