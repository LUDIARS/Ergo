#pragma once
/// ergo_live_review_ui: the IShotEncoder of §6.3 — burns the marks of a shot into its frame and encodes JPEG.
/// The marks are drawn with Tela's CPU raster: selection frames, pen strokes, layout before (dashed) / after
/// (solid) with an arrow, and a numbered badge per annotation. The core does the size limits.

#include <memory>

#include "ergo/live_review/providers.h"
#include "ergo/live_review/types.h"

namespace ergo::live_review {

/// The frame (RGBA8, top-down or bottom-up) with the marks burnt in, top-down RGBA8, alpha 255.
Image burn_shot_marks(const Image& frame, const ShotMarks& marks);

/// JPEG of an RGBA8 image (alpha dropped). Empty when the image is empty or the encoder fails.
std::optional<Bytes> encode_jpeg(const Image& image, int quality);

/// burn_shot_marks + encode_jpeg (quality 80 by default, §6.3).
std::unique_ptr<IShotEncoder> make_jpeg_shot_encoder(int quality = 80);

} // namespace ergo::live_review
