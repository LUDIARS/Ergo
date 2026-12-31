// ergo_situation_cli - from a trace and its observation cards to segments, conditions and drafts,
// file to file (spec/feature/module/situation_observe.md). It never talks to a model or to the network.

#include "cli_args.h"

#include "ergo/situation/analysis.h"

#include <cstdio>
#include <string>
#include <vector>

#ifndef ERGO_SITUATION_CLI_EXAMPLE_DIR
#define ERGO_SITUATION_CLI_EXAMPLE_DIR "."
#endif

namespace {

using namespace ergo::situation;

void print_findings(const std::vector<Finding>& findings) {
    for (const Finding& finding : findings) {
        std::fprintf(stderr, "%s %s %s%s%s: %s\n", to_string(finding.severity), finding.code.c_str(),
                     finding.situation.c_str(), finding.situation.empty() || finding.path.empty() ? "" : " ",
                     finding.path.c_str(), finding.message.c_str());
    }
}

void print_counts(const AnalysisCounts& counts) {
    std::printf("cards:       %zu taken, %zu not taken\n", counts.cards_accepted, counts.cards_rejected);
    std::printf("segments:    %zu\n", counts.segments);
    std::printf("boundaries:  %zu, %zu to confirm\n", counts.boundaries, counts.to_confirm);
    std::printf("situations:  %zu, %zu with a provisional condition\n", counts.situations, counts.provisional);
    std::printf("facts the game does not publish: %zu\n", counts.missing_facts);
    std::printf("asset requests: %zu\n", counts.assets);
}

int check(const std::string& root, const AnalysisInput& input, const AnalysisResult& result) {
    std::vector<std::string> differences;
    std::string              err;
    if (!compare_analysis(root, input.config.expected, result.files, differences, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    for (const std::string& line : differences) std::printf("  %s\n", line.c_str());
    std::printf("differences: %zu (%zu files)\n", differences.size(), result.files.size());
    return differences.empty() ? 0 : 1;
}

int write(const std::string& root, const AnalysisInput& input, const AnalysisResult& result) {
    std::vector<std::string> leftovers;
    std::string              err;
    if (!write_analysis(root, input.config.out, result.files, leftovers, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        return 1;
    }
    for (const std::string& path : leftovers) {
        std::fprintf(stderr, "warning: left from an earlier run: %s\n", path.c_str());
    }
    std::printf("wrote %zu files to %s\n", result.files.size(), input.config.out.c_str());
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    ergo::situation_cli::CliArgs args;
    std::string                  err;
    if (!ergo::situation_cli::parse_args(argc, argv, args, err)) {
        std::fprintf(stderr, "%s\n%s", err.c_str(), ergo::situation_cli::usage_text());
        return 2;
    }
    const std::string    root = args.root.empty() ? ERGO_SITUATION_CLI_EXAMPLE_DIR : args.root;
    AnalysisInput        input;
    std::vector<Finding> findings;
    const bool           loaded = load_analysis(root, args.config, args.overrides, input, findings);
    print_findings(findings);
    if (!loaded) return 1;
    const AnalysisResult result = analyze(input);
    print_findings(result.findings);
    print_counts(result.counts);
    const int code = args.check ? check(root, input, result) : write(root, input, result);
    return has_errors(findings) || has_errors(result.findings) ? 1 : code;
}
