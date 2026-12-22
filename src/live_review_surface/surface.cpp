/// ReviewSurface: paints the UI only when its revision moved (EG-LR-8); painter failures hide the UI.
#include "ergo/live_review/surface.h"

#include <cstdio>
#include <exception>
#include <utility>

#include "review_ui_impl.h"
#include "surface_painter.h"

namespace ergo::live_review {

struct ReviewSurface::Impl {
    ReviewUi&                                ui;
    std::unique_ptr<detail::ISurfacePainter> painter;
    ::tela::PixelSurface                     face;
    std::uint64_t                            painted_revision = 0;
    std::uint64_t                            paints = 0;
    bool                                     has_face = false;
    std::string                              error;

    explicit Impl(ReviewUi& u) : ui(u) {}

    /// One line, once: the UI is hidden and the reason kept (the app goes on).
    void fail(std::string why) {
        error = "live review UI hidden: " + std::move(why);
        std::fprintf(stderr, "[ergo_live_review_surface] %s\n", error.c_str());
        if (painter) {
            review_ui_impl(ui).runtime.text_measure(::tela::approximate_text_width);
            painter.reset();
        }
        face     = {};
        has_face = false;
        ui.hide(error);
    }

    void attach(std::unique_ptr<detail::ISurfacePainter> p) {
        painter = std::move(p);
        if (!painter) return;
        if (auto m = painter->measure()) review_ui_impl(ui).runtime.text_measure(std::move(*m));
    }
};

ReviewSurface::ReviewSurface(ReviewUi& ui) : impl_(std::make_unique<Impl>(ui)) {
    std::string error;
    auto painter = detail::make_pictor_painter(ui.session().config().font_path, error);
    if (!painter) {
        impl_->fail(error);
        return;
    }
    impl_->attach(std::move(painter));
}

ReviewSurface::ReviewSurface(ReviewUi& ui, std::unique_ptr<detail::ISurfacePainter> painter)
    : impl_(std::make_unique<Impl>(ui)) {
    if (!painter) {
        impl_->fail("no painter");
        return;
    }
    impl_->attach(std::move(painter));
}

ReviewSurface::~ReviewSurface() {
    // The measure function points into the painter: give the runtime its own back first.
    if (impl_->painter) review_ui_impl(impl_->ui).runtime.text_measure(::tela::approximate_text_width);
}

bool ReviewSurface::update() {
    Impl& m = *impl_;
    if (!m.painter || !m.ui.shown()) return false;
    const auto& runtime = review_ui_impl(m.ui).runtime;
    const auto& vp      = runtime.viewport();
    const bool  resized = !m.has_face || m.face.width != vp.width || m.face.height != vp.height;
    if (!resized && m.painted_revision == m.ui.revision()) return false;  // EG-LR-8
    if (vp.width <= 0 || vp.height <= 0) return false;
    try {
        m.face = m.painter->paint(runtime);
    } catch (const std::exception& e) {
        m.fail(std::string("the painter failed: ") + e.what());
        return false;
    } catch (...) {
        m.fail("the painter failed");
        return false;
    }
    m.has_face         = true;
    m.painted_revision = m.ui.revision();
    ++m.paints;
    return true;
}

std::optional<SurfaceImage> ReviewSurface::image() const {
    const Impl& m = *impl_;
    if (!m.painter || !m.has_face || !m.ui.shown()) return std::nullopt;
    return SurfaceImage{m.face.width, m.face.height, m.face.pixels.data()};
}

bool               ReviewSurface::ready() const { return impl_->painter != nullptr; }
const std::string& ReviewSurface::error() const { return impl_->error; }
std::uint64_t      ReviewSurface::paints() const { return impl_->paints; }

} // namespace ergo::live_review
