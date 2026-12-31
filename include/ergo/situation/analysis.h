#pragma once

/// Analysis - one pass from a trace and its observation cards to segments, drafts and the lists a
/// person looks at next. No clock, no randomness, no model: the same files give the same bytes.
///
///     AnalysisInput input; std::vector<Finding> findings;
///     if (load_analysis(root, "analysis.json", {}, input, findings)) {
///         AnalysisResult result = analyze(input);
///         write_analysis(root, input.config.out, result.files, leftovers, err);
///     }

#include "ergo/situation/analysis_config.h"
#include "ergo/situation/definition.h"
#include "ergo/situation/drafts.h"
#include "ergo/situation/finding.h"
#include "ergo/situation/observation.h"
#include "ergo/situation/segment.h"
#include "ergo/situation/trace.h"
#include "ergo/situation/vocabulary.h"

#include <cstddef>
#include <string>
#include <vector>

namespace ergo::situation {

struct AnalysisInput {
    AnalysisConfig              config;
    Trace                       trace;
    Vocabulary                  vocabulary;
    std::string                 cards;        // the text of the cards file
    std::vector<BoundaryAnswer> answers;
    Set                         set;          // the layers, keys and facts the drafts must fit
};

/// A file of the result, `path` relative to the output folder.
struct AnalysisFile {
    std::string path;
    std::string text;
};

struct AnalysisCounts {
    std::size_t cards_accepted = 0;
    std::size_t cards_rejected = 0;
    std::size_t segments       = 0;
    std::size_t boundaries     = 0;   // without the removed ones
    std::size_t to_confirm     = 0;
    std::size_t situations     = 0;
    std::size_t provisional    = 0;   // drafts whose condition is a range of marks
    std::size_t missing_facts  = 0;
    std::size_t assets         = 0;
};

struct AnalysisResult {
    std::vector<AnalysisFile> files;      // by path
    std::vector<Finding>      findings;   // about answers, settings and the drafted definitions
    AnalysisCounts            counts;
};

/// Paths given on a command line instead of in the settings ("" = keep the settings').
struct AnalysisOverrides {
    std::string trace, cards, answers, out;
};

/// Read everything one analysis needs from below `root`. False when something is unusable. A path
/// that leaves the root is reported (PTH-C01) and nothing is read from it.
bool load_analysis(const std::string& root, const std::string& config_file, const AnalysisOverrides& overrides,
                   AnalysisInput& out, std::vector<Finding>& findings);

AnalysisResult analyze(const AnalysisInput& input);

/// Write the files below `<root>/<out>`. Refuses a folder that holds a set.json: drafts must not
/// replace definitions people already work on. `leftovers` gets files of that folder this run did
/// not write (they are left alone).
bool write_analysis(const std::string& root, const std::string& out, const std::vector<AnalysisFile>& files,
                    std::vector<std::string>& leftovers, std::string& err);

/// Compare with the files below `<root>/<expected>`: one line per missing, extra or different file.
/// Line ends (CRLF / LF) do not count as a difference.
bool compare_analysis(const std::string& root, const std::string& expected, const std::vector<AnalysisFile>& files,
                      std::vector<std::string>& differences, std::string& err);

} // namespace ergo::situation
