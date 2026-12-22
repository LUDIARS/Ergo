#pragma once
/// The `pf-live-review/1` body (§7, §17.3). Pure function: the same Submission always gives the same bytes,
/// so the outbox can resend them unchanged (EG-LR-3).

#include <cstddef>
#include <string>
#include <vector>

#include "ergo/live_review/annotation.h"

namespace ergo::live_review {

// §6.3 / §7 limits.
inline constexpr std::size_t kMaxShots                = 8;
inline constexpr std::size_t kMaxAnnotations          = 64;
inline constexpr std::size_t kMaxStrokesPerAnnotation = 32;
inline constexpr std::size_t kMaxPointsPerStroke      = 512;
inline constexpr std::size_t kMaxStrokesTotal         = 256;
inline constexpr std::size_t kMaxPointsTotal          = 16384;
inline constexpr std::size_t kMaxNoteChars            = 2000;
inline constexpr std::size_t kMaxTargetTextChars      = 512;
inline constexpr std::size_t kMaxAttrsBytes           = 2 * 1024;
inline constexpr std::size_t kMaxImageBytes           = 1024 * 1024;
inline constexpr std::size_t kMaxImagesTotalBytes     = 4 * 1024 * 1024;
inline constexpr int         kCaptureLongSidePx       = 1280;
inline constexpr int         kNormMax                 = 10000;

struct AppInfo {
    std::string name;
    std::string build;
    std::string platform;  ///< lower case, 32 chars at most
    std::string engine = "ergo";
};

struct Submission {
    std::string             client_submission_id;  ///< UUID v4
    std::string             created_at;            ///< ISO 8601 UTC with milliseconds
    AppInfo                 app;
    std::vector<Shot>       shots;
    std::vector<Annotation> annotations;
};

/// Writes the body. Shots are numbered s1, s2, … in the given order and annotations a1, a2, …; a shot no
/// annotation refers to is left out. Text is cut to the §7 limits, `attrs` that is not a JSON object of
/// 2 KiB at most is written as {}.
std::string build_payload(const Submission& submission);

/// The platform name of this build (windows / macos / linux / android / ios / web / other).
const char* current_platform();

} // namespace ergo::live_review
