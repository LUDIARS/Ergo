/// IShotEncoder of `_ui` (§6.3): marks burnt in with Tela's CPU raster, then JPEG.
#include "ergo/live_review/shot_encoder.h"

#include <algorithm>
#include <cstddef>
#include <memory>

#include <tela/drawing_raster.hpp>
#include <tela/pixel_surface.hpp>

#include "digit_glyphs.h"
#include "jpeg_writer.h"
#include "marks_geometry.h"
#include "tela_drawings.h"

namespace ergo::live_review {

namespace {

/// Top-down RGBA8 (opaque) → Tela's premultiplied BGRA8 surface.
::tela::PixelSurface to_surface(const Image& frame) {
    ::tela::PixelSurface s;
    s.width  = frame.width;
    s.height = frame.height;
    s.pixels.resize(static_cast<std::size_t>(frame.width) * frame.height * 4);
    for (int y = 0; y < frame.height; ++y) {
        const int src_row = frame.bottom_up ? frame.height - 1 - y : y;
        for (int x = 0; x < frame.width; ++x) {
            const std::size_t si = (static_cast<std::size_t>(src_row) * frame.width + x) * 4;
            const std::size_t di = (static_cast<std::size_t>(y) * frame.width + x) * 4;
            s.pixels[di + 0] = frame.rgba[si + 2];
            s.pixels[di + 1] = frame.rgba[si + 1];
            s.pixels[di + 2] = frame.rgba[si + 0];
            s.pixels[di + 3] = 255;  // a captured frame is opaque whatever its alpha says
        }
    }
    return s;
}

Image to_image(const ::tela::PixelSurface& s) {
    Image out;
    out.width  = s.width;
    out.height = s.height;
    out.rgba.resize(s.pixels.size());
    for (std::size_t i = 0; i + 3 < s.pixels.size(); i += 4) {
        out.rgba[i + 0] = s.pixels[i + 2];
        out.rgba[i + 1] = s.pixels[i + 1];
        out.rgba[i + 2] = s.pixels[i + 0];
        out.rgba[i + 3] = 255;
    }
    return out;
}

ui::MarkStyle style_for(const Image& frame) {
    // Marks scale with the shot so they stay visible on a 1280 px frame and on a small one.
    const float side = static_cast<float>(std::max(frame.width, frame.height));
    ui::MarkStyle style;
    style.line  = std::max(1.5f, side / 400.0f);
    style.badge = std::max(9.0f, side / 50.0f);
    return style;
}

class JpegShotEncoder final : public IShotEncoder {
public:
    explicit JpegShotEncoder(int quality) : quality_(quality) {}
    std::optional<Bytes> encode(const Image& image, const ShotMarks& marks) override {
        return encode_jpeg(burn_shot_marks(image, marks), quality_);
    }

private:
    int quality_;
};

} // namespace

Image burn_shot_marks(const Image& frame, const ShotMarks& marks) {
    if (frame.width <= 0 || frame.height <= 0 ||
        frame.rgba.size() != static_cast<std::size_t>(frame.width) * frame.height * 4) {
        return Image{};
    }
    ::tela::PixelSurface surface = to_surface(frame);
    const Viewport vp{frame.width, frame.height, 1.0f};
    const ui::MarkStyle style = style_for(frame);
    std::vector<ui::Shape>       shapes;
    std::vector<ui::NumberLabel> numbers;
    for (const ShotMark& m : marks.marks) {
        ui::add_mark_shapes(shapes, numbers, m.number, m.kind, m.rect, m.to_rect, m.strokes, vp, style);
    }
    for (const ui::NumberLabel& n : numbers) {
        const float cell = style.badge / 9.0f;
        ui::add_number_glyphs(shapes, n.number, PointPx{n.x, n.y}, cell, ui::Rgba{255, 255, 255, 255});
    }
    const ::tela::Rect clip{0.0f, 0.0f, static_cast<float>(frame.width), static_cast<float>(frame.height)};
    for (const ::tela::Drawing& d : ui::to_drawings(shapes)) {
        ::tela::paint_drawing(surface, d, ::tela::Point{0.0f, 0.0f}, 1.0f, clip);
    }
    return to_image(surface);
}

std::optional<Bytes> encode_jpeg(const Image& image, int quality) {
    if (image.width <= 0 || image.height <= 0 ||
        image.rgba.size() != static_cast<std::size_t>(image.width) * image.height * 4) {
        return std::nullopt;
    }
    return jpeg::encode_baseline(image.width, image.height, image.rgba, quality);
}

std::unique_ptr<IShotEncoder> make_jpeg_shot_encoder(int quality) {
    return std::make_unique<JpegShotEncoder>(quality);
}

} // namespace ergo::live_review
