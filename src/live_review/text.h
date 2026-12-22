#pragma once
/// Text helpers for the live review body (ergo_live_review internal).

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ergo::live_review::detail {

/// The first `max_chars` code points of `text` (never splits a UTF-8 sequence).
std::string truncate_utf8(std::string_view text, std::size_t max_chars);

/// A note per §7: control characters other than '\n' removed, then cut to `max_chars` code points.
std::string sanitize_note(std::string_view text, std::size_t max_chars);

/// `attrs` when it parses as a JSON object of `max_bytes` bytes at most, otherwise "{}".
std::string checked_attrs(std::string_view attrs, std::size_t max_bytes);

/// Standard base64 with padding.
std::string base64_encode(const std::vector<std::uint8_t>& bytes);

} // namespace ergo::live_review::detail
