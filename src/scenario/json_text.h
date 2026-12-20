#pragma once
/// JSON text with a fixed format, so the same values always give the same bytes (ergo_scenario internal).
#include <cstdint>
#include <string>

#include "ergo/common/json_min.h"

namespace ergo::scenario::detail {

/// The shortest decimal that reads back as `value` ("0" for zero, NaN and infinities).
std::string format_number(double value);
/// The shortest decimal that reads back as `value` as a float.
std::string format_float(float value);
/// `text` as a JSON string literal (quotes and escapes).
std::string quote(const std::string& text);
/// `value` with numbers in format_number(), object keys in order, ", " / ": " separators.
void append_value(const common::jsonm::JsonValue& value, std::string& out);

} // namespace ergo::scenario::detail
