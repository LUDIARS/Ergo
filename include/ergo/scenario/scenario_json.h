#pragma once
/// Reading and writing ergo-scenario-v1 JSON (spec/module/scenario.md).
#include <string>

#include "ergo/scenario/scenario.h"

namespace ergo::scenario {

/// The scenario as ergo-scenario-v1 text. Keys are in a fixed order and numbers in a fixed format, so the
/// same scenario always gives the same bytes (one input / event per line, ending with a newline).
std::string write_scenario(const Scenario& scenario);

/// Parse ergo-scenario-v1 text. False with `error` set (what and where) when the text is not a valid
/// scenario: another schema, a missing or mistyped key, ticks out of range or out of order.
bool read_scenario(const std::string& text, Scenario& out, std::string& error);

} // namespace ergo::scenario
