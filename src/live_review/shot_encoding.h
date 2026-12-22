#pragma once
/// Encodes the shot images of one submission under the §6.3 size rules. ergo_live_review internal.
///
/// One image per shot: the encoder burns the shot's marks in. Over 1 MiB → the long side is halved and
/// encoded once more; still over → no image. The images of a submission total 4 MiB at most: a shot whose
/// image does not fit any more goes without (earlier shots keep theirs).

#include <vector>

#include "ergo/live_review/annotation.h"
#include "ergo/live_review/providers.h"

namespace ergo::live_review::detail {

/// Marks of `shot` from `annotations` (numbered by their position, 1-based).
ShotMarks marks_for_shot(std::uint32_t shot, const std::vector<Annotation>& annotations);

/// Fills Shot::image for each shot (cleared when there is no frame, no encoder or no room).
void encode_shot_images(std::vector<Shot>& shots, const std::vector<Annotation>& annotations,
                        IShotEncoder* encoder);

} // namespace ergo::live_review::detail
