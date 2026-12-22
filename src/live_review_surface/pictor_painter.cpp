/// ISurfacePainter over Tela's Pictor CPU backend (Tela::Pictor).
#include <exception>
#include <memory>

#include <tela/pictor_surface.hpp>

#include "surface_painter.h"

namespace ergo::live_review::detail {

namespace {

class PictorPainter final : public ISurfacePainter {
public:
    explicit PictorPainter(const std::string& font_path) : surface_(font_path) {}
    ::tela::PixelSurface paint(const ::tela::Runtime& runtime) override { return surface_.render(runtime); }
    std::optional<::tela::TextMeasure> measure() const override { return surface_.measure(); }

private:
    ::tela::PictorSurface surface_;
};

} // namespace

std::unique_ptr<ISurfacePainter> make_pictor_painter(const std::string& font_path, std::string& error) {
    if (font_path.empty()) {
        error = "no font: Config::font_path is empty";
        return nullptr;
    }
    try {
        return std::make_unique<PictorPainter>(font_path);
    } catch (const std::exception& e) {
        error = std::string("the font cannot be used (") + font_path + "): " + e.what();
    } catch (...) {
        error = "the font cannot be used (" + font_path + ")";
    }
    return nullptr;
}

} // namespace ergo::live_review::detail
