/// ReviewOverlay: the live review UI as the top ergo_render layer (Tela GPU + the live stroke as dots).
#include "ergo/live_review/overlay.h"

#include <cstdio>
#include <utility>
#include <vector>

#include "ergo/render/render_context.h"
#include "ergo/tela_layer/tela_layer.h"
#include "pictor/ui/ui_renderer.h"
#include "review_ui_impl.h"
#include "stroke_dots.h"

namespace ergo::live_review {

struct ReviewOverlay::Impl {
    ReviewUi&                                ui;
    render::RenderContext*                   ctx = nullptr;
    std::unique_ptr<tela_layer::TelaLayer>   layer;
    std::unique_ptr<pictor::UIRenderer>      strokes;
    std::vector<pictor::UIDrawCmd>           stroke_cmds;
    std::string                              shader_dir;
    std::string                              error;
    std::uint64_t                            prepared_revision = 0;
    int                                      prepared_width    = -1;
    int                                      prepared_height   = -1;
    std::uint64_t                            prepares          = 0;
    bool                                     failed            = false;

    explicit Impl(ReviewUi& u) : ui(u) {}

    void release() {
        if (strokes) strokes->shutdown();
        strokes.reset();
        if (layer) layer->shutdown();  // gives the runtime Tela's text measure back
        layer.reset();
        stroke_cmds.clear();
    }

    /// One line, once: the UI is hidden and the reason kept (the app goes on).
    void fail(std::string why) {
        if (failed) return;
        failed = true;
        error  = "live review UI hidden: " + std::move(why);
        std::fprintf(stderr, "[ergo_live_review_overlay] %s\n", error.c_str());
        release();
        ui.hide(error);
    }

    void build_stroke_cmds() {
        stroke_cmds.clear();
        const float scale = review_ui_impl(ui).runtime.viewport().dpi_scale;
        for (const auto& dot : detail::stroke_dots(ui.live_stroke(), scale)) {
            pictor::UIDrawCmd c;
            c.kind          = pictor::UIDrawKind::Rect;
            c.x             = dot.x - dot.size * 0.5f;
            c.y             = dot.y - dot.size * 0.5f;
            c.w             = dot.size;
            c.h             = dot.size;
            c.r             = dot.r;
            c.g             = dot.g;
            c.b             = dot.b;
            c.a             = dot.a;
            c.corner_radius = dot.size * 0.5f;
            stroke_cmds.push_back(c);
        }
    }
};

ReviewOverlay::ReviewOverlay(ReviewUi& ui) : impl_(std::make_unique<Impl>(ui)) {
    if (!ui.session().enabled()) return;  // disabled: nothing to draw, nothing to fail
    if (ui.session().config().font_path.empty()) impl_->fail("no font: Config::font_path is empty");
}

ReviewOverlay::~ReviewOverlay() { impl_->release(); }

void ReviewOverlay::initialize(render::RenderContext& ctx) {
    Impl& m = *impl_;
    m.ctx = &ctx;
    if (m.failed || !m.ui.session().enabled()) return;
    m.shader_dir = m.ui.session().config().shader_dir.empty() ? ctx.shader_dir : m.ui.session().config().shader_dir;
    if (m.shader_dir.empty()) {
        m.fail("no shader directory: Config::shader_dir and RenderContext::shader_dir are empty");
        return;
    }
    m.layer = std::make_unique<tela_layer::TelaLayer>(review_ui_impl(m.ui).runtime, m.ui.session().config().font_path,
                                                      m.shader_dir);
    m.layer->set_prepare_each_frame(false);  // EG-LR-8: prepared only when the UI changed
    m.layer->initialize(ctx);
    if (!m.layer->error().empty()) m.fail(m.layer->error());
}

void ReviewOverlay::set_render_pass(VkRenderPass render_pass) {
    Impl& m = *impl_;
    if (m.failed || !m.layer || !m.ctx || !m.ctx->vk) return;
    m.layer->set_render_pass(render_pass);
    if (!m.layer->error().empty()) {
        m.fail(m.layer->error());
        return;
    }
    m.prepared_width = -1;  // a new pipeline needs a new frame
    if (m.strokes) m.strokes->shutdown();
    m.strokes = std::make_unique<pictor::UIRenderer>();
    if (!m.strokes->initialize(*m.ctx->vk, m.shader_dir, render_pass)) {
        m.fail("the stroke renderer could not start (Pictor UIRenderer, shaders in " + m.shader_dir + ")");
    }
}

void ReviewOverlay::update(const render::FrameContext& frame) {
    Impl& m = *impl_;
    if (m.failed || !m.layer || !m.ui.shown()) return;
    const auto& vp      = review_ui_impl(m.ui).runtime.viewport();
    const bool  resized = vp.width != m.prepared_width || vp.height != m.prepared_height;
    if (resized || m.ui.revision() != m.prepared_revision) {
        m.layer->request_prepare();
        m.prepared_revision = m.ui.revision();
        m.prepared_width    = vp.width;
        m.prepared_height   = vp.height;
        ++m.prepares;
    }
    m.layer->update(frame);
    m.build_stroke_cmds();
}

void ReviewOverlay::record(VkCommandBuffer cmd, VkExtent2D extent) {
    Impl& m = *impl_;
    if (m.failed || !m.layer || !m.ui.shown()) return;
    m.layer->record(cmd, extent);
    if (m.strokes && !m.stroke_cmds.empty()) m.strokes->record(cmd, extent, m.stroke_cmds);
}

void ReviewOverlay::shutdown() { impl_->release(); }

bool               ReviewOverlay::ready() const { return !impl_->failed; }
const std::string& ReviewOverlay::error() const { return impl_->error; }
std::uint64_t      ReviewOverlay::prepares() const { return impl_->prepares; }

} // namespace ergo::live_review
