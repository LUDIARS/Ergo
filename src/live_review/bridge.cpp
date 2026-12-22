#include "ergo/live_review/bridge.h"

#include <cstdint>
#include <cstring>
#include <set>

#include "capture_mailbox.h"
#include "image_ops.h"
#include "json_writer.h"
#include "text.h"

namespace ergo::live_review {

namespace {

Bridge* g_installed = nullptr;

} // namespace

struct Bridge::Impl {
    explicit Impl(BridgeDeps d)
        : deps(std::move(d)), mailbox(std::make_shared<detail::CaptureMailbox>()) {
        if (deps.pause == nullptr) deps.pause = &world_time_pause();
    }

    /// App px → CSS px along one axis.
    float to_css_x(float x) const { return css.left + x * scale_x(); }
    float to_css_y(float y) const { return css.top + y * scale_y(); }
    float to_app_x(float x) const { return (x - css.left) / scale_x(); }
    float to_app_y(float y) const { return (y - css.top) / scale_y(); }
    float scale_x() const { return app.width > 0 && css.width > 0.0f ? css.width / app.width : 1.0f; }
    float scale_y() const { return app.height > 0 && css.height > 0.0f ? css.height / app.height : 1.0f; }

    BridgeDeps                              deps;
    SceneRef                                scene;
    Viewport                                app;
    CssViewport                             css;
    std::set<std::uint32_t>                 tokens;
    InputCapture                            capture_mode = InputCapture::None;
    std::vector<Boundary>                   last_hit;
    std::shared_ptr<detail::CaptureMailbox> mailbox;
    std::uint64_t                           ticket   = 0;  ///< the request being waited for (0 = none)
    std::optional<Image>                    ready;
    bool                                    failed   = false;
    bool                                    can_pause = true;
};

Bridge::Bridge(BridgeDeps deps) : impl_(std::make_unique<Impl>(std::move(deps))) {}

Bridge::~Bridge() {
    if (g_installed == this) g_installed = nullptr;
    for (const std::uint32_t t : impl_->tokens) impl_->deps.pause->release(t);
    if (impl_->capture_mode == InputCapture::All && impl_->deps.input_gate != nullptr) {
        impl_->deps.input_gate->set_blocked(false);
    }
}

void Bridge::set_scene(const SceneRef& scene) { impl_->scene = scene; }

void Bridge::set_viewport(const Viewport& app, const CssViewport& css) {
    impl_->app = app;
    impl_->css = css;
}

std::uint32_t Bridge::acquire_pause(std::string_view reason) {
    const std::uint32_t token = impl_->deps.pause->acquire(reason.empty() ? std::string_view("live_review.web") : reason);
    if (token != 0) {
        impl_->tokens.insert(token);
    } else {
        impl_->can_pause = false;
    }
    return token;
}

void Bridge::release_pause(std::uint32_t token) {
    if (impl_->tokens.erase(token) != 0) impl_->deps.pause->release(token);
}

bool Bridge::is_paused() const { return impl_->deps.pause->is_paused(); }

void Bridge::set_input_capture(InputCapture mode) {
    const bool was_all = impl_->capture_mode == InputCapture::All;
    const bool is_all  = mode == InputCapture::All;
    impl_->capture_mode = mode;
    if (was_all != is_all && impl_->deps.input_gate != nullptr) impl_->deps.input_gate->set_blocked(is_all);
}

InputCapture Bridge::input_capture() const { return impl_->capture_mode; }

std::string Bridge::state_json() const {
    detail::JsonWriter w;
    w.begin_object();
    w.key("installed");
    w.boolean(g_installed == this);
    w.key("paused");
    w.boolean(impl_->deps.pause->is_paused());
    w.key("pauseCount");
    w.integer(static_cast<std::int64_t>(impl_->deps.pause->pause_count()));
    w.key("canPause");
    w.boolean(impl_->can_pause);
    w.key("inputCapture");
    w.string(impl_->capture_mode == InputCapture::All       ? "all"
             : impl_->capture_mode == InputCapture::Pointer ? "pointer"
                                                            : "none");
    w.key("inputGate");
    w.boolean(impl_->deps.input_gate != nullptr);
    w.key("capture");
    w.boolean(impl_->deps.capture != nullptr);
    w.key("layout");
    w.boolean(impl_->deps.layout != nullptr);
    w.key("jump");
    w.boolean(impl_->deps.jump != nullptr);
    w.end_object();
    return w.take();
}

std::string Bridge::jump_targets_json() const {
    detail::JsonWriter w;
    w.begin_array();
    if (impl_->deps.jump != nullptr) {
        for (const JumpTarget& t : impl_->deps.jump->targets()) {
            w.begin_object();
            w.key("id");
            w.string(t.id);
            w.key("label");
            w.string(t.label);
            w.key("layoutId");
            w.string(t.layout_id);
            w.end_object();
        }
    }
    w.end_array();
    return w.take();
}

bool Bridge::jump(std::string_view id) {
    if (impl_->deps.jump == nullptr) return false;
    std::string layout_id;
    std::string label;
    for (const JumpTarget& t : impl_->deps.jump->targets()) {
        if (t.id == id) {
            layout_id = t.layout_id;
            label     = t.label;
        }
    }
    if (!impl_->deps.jump->jump(id)) return false;
    if (!layout_id.empty()) impl_->scene = SceneRef{layout_id, {}, label};
    return true;
}

std::string Bridge::boundaries_json(float css_x, float css_y) {
    impl_->last_hit.clear();
    const PointPx p{impl_->to_app_x(css_x), impl_->to_app_y(css_y)};
    for (const IBoundaryProvider* provider : impl_->deps.boundaries) {
        if (provider == nullptr) continue;
        for (Boundary& hit : provider->hit(p)) impl_->last_hit.push_back(std::move(hit));
    }
    detail::JsonWriter w;
    w.begin_array();
    for (const Boundary& b : impl_->last_hit) {
        w.begin_object();
        w.key("kind");
        w.string(b.kind);
        w.key("id");
        w.string(b.id);
        w.key("path");
        w.string(b.path);
        w.key("label");
        w.string(b.label);
        w.key("rect");
        w.begin_array();
        w.number(impl_->to_css_x(b.rect.x), 2);
        w.number(impl_->to_css_y(b.rect.y), 2);
        w.number(b.rect.w * impl_->scale_x(), 2);
        w.number(b.rect.h * impl_->scale_y(), 2);
        w.end_array();
        w.key("attrs");
        w.raw(detail::checked_attrs(b.attrs_json, 2048));
        w.key("editable");
        w.boolean(impl_->deps.layout != nullptr && impl_->deps.layout->editable(b));
        w.end_object();
    }
    w.end_array();
    return w.take();
}

std::string Bridge::scene_json() const {
    detail::JsonWriter w;
    w.begin_object();
    w.key("layoutId");
    w.string(impl_->scene.layout_id);
    w.key("frameId");
    w.string(impl_->scene.frame_id);
    w.key("name");
    w.string(impl_->scene.name);
    w.end_object();
    return w.take();
}

std::string Bridge::viewport_json() const {
    detail::JsonWriter w;
    w.begin_object();
    w.key("x");
    w.number(impl_->css.left, 2);
    w.key("y");
    w.number(impl_->css.top, 2);
    w.key("width");
    w.number(impl_->css.width, 2);
    w.key("height");
    w.number(impl_->css.height, 2);
    w.key("scale");
    w.number(impl_->app.dpi_scale, 3);
    w.end_object();
    return w.take();
}

bool Bridge::capture_request() {
    if (impl_->deps.capture == nullptr) return false;
    impl_->ready.reset();
    impl_->failed = false;
    const std::uint64_t ticket = ++impl_->ticket;
    std::weak_ptr<detail::CaptureMailbox> box = impl_->mailbox;
    impl_->deps.capture->request([box, ticket](std::optional<Image> image) {
        if (auto mailbox = box.lock()) mailbox->put(ticket, std::move(image));
    });
    return true;
}

int Bridge::capture_poll(std::int32_t* width, std::int32_t* height) {
    for (detail::CaptureMailbox::Delivery& d : impl_->mailbox->drain()) {
        if (d.ticket != impl_->ticket) continue;
        if (d.image && detail::image_valid(*d.image)) {
            impl_->ready = detail::to_top_down(std::move(*d.image));
        } else {
            impl_->failed = true;
        }
    }
    if (impl_->ready) {
        if (width != nullptr) *width = impl_->ready->width;
        if (height != nullptr) *height = impl_->ready->height;
        return 1;
    }
    if (impl_->failed || impl_->ticket == 0) return -1;
    return 0;
}

std::int32_t Bridge::capture_copy(std::uint8_t* buffer, std::int32_t capacity) {
    if (!impl_->ready) return -1;
    const std::size_t size = impl_->ready->rgba.size();
    if (size > static_cast<std::size_t>(INT32_MAX)) return -1;
    if (buffer != nullptr && capacity >= 0 && static_cast<std::size_t>(capacity) >= size) {
        std::memcpy(buffer, impl_->ready->rgba.data(), size);
        impl_->ready.reset();
        impl_->ticket = 0;
    }
    return static_cast<std::int32_t>(size);
}

bool Bridge::layout_editable(std::string_view target_id) const {
    if (impl_->deps.layout == nullptr || target_id.empty()) return false;
    for (const Boundary& b : impl_->last_hit) {
        if (b.id == target_id) return impl_->deps.layout->editable(b);
    }
    Boundary b;
    b.id = std::string(target_id);
    return impl_->deps.layout->editable(b);
}

std::optional<std::string> Bridge::layout_apply(std::string_view target_id, float x, float y, float w, float h) {
    if (impl_->deps.layout == nullptr || target_id.empty()) return std::nullopt;
    const RectPx rect{impl_->to_app_x(x), impl_->to_app_y(y), w / impl_->scale_x(), h / impl_->scale_y()};
    const std::optional<HostRect> host = impl_->deps.layout->apply(target_id, rect);
    if (!host) return std::nullopt;
    detail::JsonWriter jw;
    jw.begin_object();
    jw.key("unit");
    jw.string(host->unit);
    jw.key("x");
    jw.number(host->x, 3);
    jw.key("y");
    jw.number(host->y, 3);
    jw.key("w");
    jw.number(host->w, 3);
    jw.key("h");
    jw.number(host->h, 3);
    jw.end_object();
    return jw.take();
}

void Bridge::layout_revert(std::string_view target_id) {
    if (impl_->deps.layout != nullptr && !target_id.empty()) impl_->deps.layout->revert(target_id);
}

void install_bridge(Bridge* bridge) { g_installed = bridge; }
Bridge* installed_bridge() { return g_installed; }

std::int32_t write_json_to_buffer(const std::string& json, char* buffer, std::int32_t capacity) {
    if (json.size() >= static_cast<std::size_t>(INT32_MAX)) return -1;
    const auto length = static_cast<std::int32_t>(json.size());
    if (buffer == nullptr || capacity <= 0) return length;
    if (length + 1 > capacity) {
        buffer[0] = '\0';
        return length;
    }
    std::memcpy(buffer, json.data(), json.size());
    buffer[length] = '\0';
    return length;
}

} // namespace ergo::live_review
