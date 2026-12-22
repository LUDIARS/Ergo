#pragma once
/// Image helpers of the core: orientation, downscale, content-type sniffing (ergo_live_review internal).

#include <optional>
#include <string>

#include "ergo/live_review/types.h"

namespace ergo::live_review::detail {

/// True when width, height and the byte count agree (RGBA8).
bool image_valid(const Image& image);

/// Rows in top-down order.
Image to_top_down(Image image);

/// Box-filtered copy whose long side is at most `long_side` px (the same image when already small).
Image downscale_to_long_side(const Image& image, int long_side);

/// image/jpeg / image/png / image/webp from the leading bytes; empty when none matches.
std::string sniff_content_type(const Bytes& data);

} // namespace ergo::live_review::detail
