#pragma once

// Internal: the frames ergo_situation_link sends (game -> Studio).

#include "ergo/situation/facts.h"
#include "ergo/situation/runtime.h"
#include "ergo/situation/stage_director.h"

#include <cstddef>
#include <string>
#include <vector>

namespace ergo::situation::detail {

std::string hello_frame(const std::string& app, const std::vector<std::string>& caps, const std::string& set_hash);
std::string ack_frame(double seq, bool ok, const std::string& error);
/// Layers, definitions (three-valued `when` + missing facts), facts (with the override mark),
/// key values, the keys that changed this tick and the stage phase. Cut to `max_bytes` by
/// dropping facts from the end (`truncated: true`).
std::string state_frame(const Runtime& runtime, const Facts& facts, const StageDirector* director,
                        std::size_t max_bytes);
std::string stage_report_frame(const StageReport& report, StagePhase phase);
std::string stage_captured_frame(double seq, const StageRecipe& recipe);

} // namespace ergo::situation::detail
