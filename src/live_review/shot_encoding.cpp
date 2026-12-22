#include "shot_encoding.h"

#include <algorithm>

#include "ergo/live_review/payload.h"
#include "image_ops.h"

namespace ergo::live_review::detail {

ShotMarks marks_for_shot(std::uint32_t shot, const std::vector<Annotation>& annotations) {
    ShotMarks marks;
    for (std::size_t i = 0; i < annotations.size(); ++i) {
        const Annotation& a = annotations[i];
        if (a.shot != shot) continue;
        ShotMark m;
        m.number  = static_cast<int>(i + 1);
        m.kind    = a.kind;
        m.rect    = a.rect;
        m.to_rect = a.to_rect;
        m.strokes = a.strokes;
        marks.marks.push_back(std::move(m));
    }
    return marks;
}

namespace {

std::optional<ShotImage> encode_one(const Image& frame, const ShotMarks& marks, IShotEncoder& encoder) {
    std::optional<Bytes> bytes = encoder.encode(frame, marks);
    if (bytes && bytes->size() > kMaxImageBytes) {
        const int half = std::max(1, std::max(frame.width, frame.height) / 2);
        bytes = encoder.encode(downscale_to_long_side(frame, half), marks);
    }
    if (!bytes || bytes->empty() || bytes->size() > kMaxImageBytes) return std::nullopt;
    std::string type = sniff_content_type(*bytes);
    if (type.empty()) return std::nullopt;
    return ShotImage{std::move(type), std::move(*bytes)};
}

} // namespace

void encode_shot_images(std::vector<Shot>& shots, const std::vector<Annotation>& annotations,
                        IShotEncoder* encoder) {
    std::size_t total = 0;
    for (Shot& shot : shots) {
        shot.image.reset();
        if (encoder == nullptr || !shot.frame_image || !image_valid(*shot.frame_image)) continue;
        std::optional<ShotImage> image = encode_one(*shot.frame_image, marks_for_shot(shot.serial, annotations), *encoder);
        if (!image || total + image->data.size() > kMaxImagesTotalBytes) continue;
        total += image->data.size();
        shot.image = std::move(image);
    }
}

} // namespace ergo::live_review::detail
