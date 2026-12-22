#pragma once
/// The CPU painter behind ReviewSurface (private to ergo_live_review_surface and its tests). The real one is
/// Tela's PictorSurface; tests put a counting or throwing painter in its place.

#include <memory>
#include <optional>
#include <string>

#include <tela/field_geometry.hpp>
#include <tela/pixel_surface.hpp>
#include <tela/runtime.hpp>

namespace ergo::live_review::detail {

class ISurfacePainter {
public:
    virtual ~ISurfacePainter() = default;
    /// The whole UI of `runtime` as top-down premultiplied BGRA8. May throw (e.g. a font it cannot use).
    virtual ::tela::PixelSurface paint(const ::tela::Runtime& runtime) = 0;
    /// Advances of the painter's font, for caret placement. Empty = Tela's approximation.
    virtual std::optional<::tela::TextMeasure> measure() const = 0;
};

/// Tela's PictorSurface over `font_path`. Null and `error` set when the font cannot be read (the exception
/// of PictorSurface is caught here).
std::unique_ptr<ISurfacePainter> make_pictor_painter(const std::string& font_path, std::string& error);

} // namespace ergo::live_review::detail
