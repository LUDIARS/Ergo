#pragma once
/// Submission identity: a random UUID v4 and the creation time (ergo_live_review internal).

#include <cstdint>
#include <string>

namespace ergo::live_review::detail {

/// Random UUID v4, lower case.
std::string random_uuid_v4();

/// `unix_ms` as "YYYY-MM-DDTHH:MM:SS.mmmZ" (UTC, proleptic Gregorian).
std::string format_iso8601_utc(std::int64_t unix_ms);

/// The system clock as format_iso8601_utc().
std::string now_iso8601_utc();

} // namespace ergo::live_review::detail
