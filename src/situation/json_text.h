#pragma once

// Internal: JSON text with the shortest number form that reads back as the same double, so a
// written file is the same on every platform and pleasant to read (0.4, not 0.40000000000000002).
// Members come out in name order (JsonObject is a sorted map).

#include "ergo/common/json_min.h"

#include <string>

namespace ergo::situation::detail {

std::string number_text(double value);

/// One line, no spaces, no line end.
std::string json_line(const ergo::common::jsonm::JsonValue& value);

/// Two-space indentation, one member per line, a line end at the end. Lists of plain values stay on one line.
std::string json_pretty(const ergo::common::jsonm::JsonValue& value);

} // namespace ergo::situation::detail
