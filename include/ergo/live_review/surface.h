#pragma once
/// ergo_live_review_surface: the UI of a ReviewUi drawn on the CPU (Tela's PictorSurface) as one
/// premultiplied BGRA8 face the host pastes over its own frame (OpenGL and the like, §5.1, §16.5).
///
/// EG-LR-8  update() paints only when ReviewUi::revision() moved (or the size changed); the host re-uploads the
///          face only when update() returned true. The stroke being drawn is not in the face.
/// A font that cannot be read, or any exception of the painter, is caught here: the UI is hidden
/// (ReviewUi::hide) and the reason is recorded as one line (error()).

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace ergo::live_review {

class ReviewUi;

namespace detail {
class ISurfacePainter;
}

/// Top-down premultiplied BGRA8, stride width * 4. Valid until the next update() or the surface's end.
struct SurfaceImage {
    int                 width              = 0;
    int                 height             = 0;
    const std::uint8_t* bgra_premultiplied = nullptr;
};

class ReviewSurface {
public:
    /// Draws with Tela's Pictor CPU backend and the font of `ui.session().config().font_path`.
    explicit ReviewSurface(ReviewUi& ui);
    /// Draws with `painter` (tests, other CPU painters). Null = the UI is hidden.
    ReviewSurface(ReviewUi& ui, std::unique_ptr<detail::ISurfacePainter> painter);
    ~ReviewSurface();

    ReviewSurface(const ReviewSurface&)            = delete;
    ReviewSurface& operator=(const ReviewSurface&) = delete;

    /// True when the face changed since the last call: take image() again.
    bool update();
    /// The face; std::nullopt while hidden or before the first paint.
    std::optional<SurfaceImage> image() const;

    bool               ready() const;   ///< false once the painter failed (the UI is hidden)
    const std::string& error() const;   ///< one line: why the UI is not shown
    std::uint64_t      paints() const;  ///< how many times the face was painted

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ergo::live_review
