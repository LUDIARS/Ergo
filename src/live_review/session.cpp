#include "ergo/live_review/session.h"

#include <algorithm>

#include "session_impl.h"

namespace ergo::live_review {

namespace {

std::string outbox_dir(const std::string& storage_dir) {
    if (storage_dir.empty()) return {};
    std::string dir = storage_dir;
    if (dir.back() != '/' && dir.back() != '\\') dir.push_back('/');
    return dir + "outbox";
}

} // namespace

TargetRef target_of(const Boundary& boundary) {
    TargetRef t;
    t.kind       = boundary.kind;
    t.id         = boundary.id;
    t.path       = boundary.path;
    t.label      = boundary.label;
    t.attrs_json = boundary.attrs_json;
    return t;
}

Session::Impl::Impl(Config cfg, SessionDeps d)
    : config(std::move(cfg)),
      deps(std::move(d)),
      enabled(config.enabled),
      pause(config.enabled ? (deps.pause != nullptr ? deps.pause : &world_time_pause()) : nullptr,
            config.enabled ? deps.input_gate : nullptr),
      shot_book(config.enabled ? deps.capture : nullptr),
      layout(config.enabled ? deps.layout : nullptr) {
    if (!enabled) return;  // §11: a disabled session allocates nothing (no thread, no file)
    url = revision_tasks_url(config.praeforma_url, config.project_id);
    if (!config.storage_dir.empty()) {
        sender = std::make_unique<detail::Sender>(outbox_dir(config.storage_dir), deps.transport, deps.runner);
        sender->load_existing();
    }
}

detail::ShotBook::Context Session::Impl::shot_context() const {
    detail::ShotBook::Context ctx;
    ctx.scene      = scene;
    ctx.viewport   = viewport;
    ctx.frame      = frame;
    ctx.world_time = pause.world_time_seconds();
    ctx.paused     = pause.paused();
    ctx.now        = now;
    return ctx;
}

Annotation* Session::Impl::find_annotation(std::uint32_t serial) {
    for (Annotation& a : annotations) {
        if (a.serial == serial) return &a;
    }
    return nullptr;
}

Annotation* Session::Impl::find_layout(const std::string& scene_key, const std::string& target_id) {
    for (Annotation& a : annotations) {
        if (a.kind == AnnotationKind::Layout && a.scene_key == scene_key && a.target && a.target->id == target_id) {
            return &a;
        }
    }
    return nullptr;
}

bool Session::Impl::layout_in_other_scene(const std::string& scene_key, const std::string& target_id) const {
    return std::any_of(annotations.begin(), annotations.end(), [&](const Annotation& a) {
        return a.kind == AnnotationKind::Layout && a.scene_key != scene_key && a.target && a.target->id == target_id;
    });
}

Viewport Session::Impl::viewport_of(std::uint32_t shot) const {
    for (const Shot& s : shot_book.shots()) {
        if (s.serial == shot) return s.viewport;
    }
    return viewport;
}

void Session::Impl::prune_shots() {
    std::set<std::uint32_t> referenced;
    for (const Annotation& a : annotations) referenced.insert(a.shot);
    shot_book.prune(referenced);
}

std::size_t Session::Impl::stroke_count() const {
    std::size_t n = pen_strokes.size();
    for (const Annotation& a : annotations) n += a.strokes.size();
    return n;
}

std::size_t Session::Impl::point_count() const {
    std::size_t n = 0;
    for (const auto& s : pen_strokes) n += s.size();
    for (const Annotation& a : annotations) {
        for (const Stroke& s : a.strokes) n += s.size() / 2;
    }
    return n;
}

// ---- Session --------------------------------------------------------------------------------------------

Session::Session(Config config, SessionDeps deps)
    : impl_(std::make_unique<Impl>(std::move(config), std::move(deps))) {}

Session::~Session() {
    // Every way out of redline mode lifts the input block (EG-LR-4); only our own requests are released.
    impl_->sender.reset();
    impl_->pause.release_all();
}

bool Session::enabled() const { return impl_->enabled; }
const Config& Session::config() const { return impl_->config; }

void Session::set_viewport(const Viewport& viewport) { impl_->viewport = viewport; }
const Viewport& Session::viewport() const { return impl_->viewport; }

void Session::set_scene(const SceneRef& scene) {
    const std::string from = detail::scene_key(impl_->scene);
    const std::string to   = detail::scene_key(scene);
    impl_->scene = scene;
    if (impl_->enabled) impl_->layout.change_scene(from, to);
}

const SceneRef& Session::scene() const { return impl_->scene; }

void Session::add_boundary_provider(const IBoundaryProvider* provider) {
    if (provider != nullptr) impl_->boundary_providers.push_back(provider);
}

std::vector<Boundary> Session::boundaries_at(PointPx point) const {
    std::vector<Boundary> out;
    if (!impl_->enabled) return out;
    for (const IBoundaryProvider* p : impl_->boundary_providers) {
        for (Boundary& b : p->hit(point)) out.push_back(std::move(b));
    }
    return out;
}

bool Session::set_user_paused(bool paused) {
    if (!impl_->enabled) return false;
    return impl_->pause.set_user_paused(paused);
}

void Session::set_auto_pause(bool on) { impl_->config.auto_pause_on_redline = on; }

void Session::enter_redline() {
    if (!impl_->enabled) return;
    impl_->pause.enter_redline(impl_->config.auto_pause_on_redline);
    impl_->shot_book.observe_pause(impl_->pause.paused());
}

void Session::exit_redline() {
    if (!impl_->enabled) return;
    impl_->stroking = false;
    impl_->live_stroke.clear();
    impl_->pause.exit_redline();
}

void Session::discard() {
    if (!impl_->enabled) return;
    impl_->annotations.clear();
    impl_->pen_strokes.clear();
    impl_->live_stroke.clear();
    impl_->stroking = false;
    impl_->shot_book.clear();
    impl_->layout.revert_all();
    impl_->pause.exit_redline();
}

void Session::close() {
    if (!impl_->enabled) return;
    impl_->stroking = false;
    impl_->live_stroke.clear();
    impl_->pause.release_all();
}

bool Session::in_redline() const { return impl_->pause.redline(); }

const std::vector<Annotation>& Session::annotations() const { return impl_->annotations; }
const std::vector<Shot>& Session::shots() const { return impl_->shot_book.shots(); }

std::vector<JumpTarget> Session::jump_targets() const {
    if (!impl_->enabled || impl_->deps.jump == nullptr) return {};
    return impl_->deps.jump->targets();
}

bool Session::jump(std::string_view id) {
    if (!impl_->enabled || impl_->deps.jump == nullptr) return false;
    std::string layout_id;
    std::string label;
    for (const JumpTarget& t : impl_->deps.jump->targets()) {
        if (t.id == id) {
            layout_id = t.layout_id;
            label     = t.label;
        }
    }
    if (!impl_->deps.jump->jump(id)) return false;
    if (!layout_id.empty()) set_scene(SceneRef{layout_id, {}, label});
    return true;
}

void Session::retry_outbox() {
    if (impl_->sender) impl_->sender->outbox().retry_all();
}

bool Session::discard_outbox(const std::string& id) {
    return impl_->sender && impl_->sender->outbox().discard(id);
}

const std::vector<OutboxEntry>& Session::outbox() const {
    static const std::vector<OutboxEntry> kEmpty;
    return impl_->sender ? impl_->sender->outbox().entries() : kEmpty;
}

void Session::tick(float real_dt) {
    if (!impl_->enabled) return;
    impl_->now += real_dt > 0.0f ? static_cast<double>(real_dt) : 0.0;
    impl_->frame += 1;
    impl_->shot_book.observe_pause(impl_->pause.paused());
    impl_->shot_book.tick(impl_->now);
    if (impl_->sender) impl_->sender->tick(impl_->now, impl_->url, impl_->config.token);
}

SessionStatus Session::status() const {
    SessionStatus s;
    const Impl& m = *impl_;
    s.enabled = m.enabled;
    if (!m.enabled) return s;
    s.paused               = m.pause.paused();
    s.paused_by_user       = m.pause.user_paused();
    s.paused_by_others     = m.pause.paused_by_others();
    s.can_pause            = m.pause.can_pause();
    s.redline              = m.pause.redline();
    s.auto_pause           = m.config.auto_pause_on_redline;
    s.input_gate_available = m.pause.has_input_gate();
    s.capture_available    = m.deps.capture != nullptr;
    s.capture_pending      = m.shot_book.capture_pending();
    s.layout_available     = m.layout.available();
    s.jump_available       = m.deps.jump != nullptr;
    s.annotations          = m.annotations.size();
    s.shots                = m.shot_book.shots().size();
    s.layout_overrides     = m.layout.size();
    if (m.sender) {
        for (const OutboxEntry& e : m.sender->outbox().entries()) {
            if (e.state == OutboxState::Failed) {
                ++s.outbox_failed;
            } else if (e.state == OutboxState::NeedsConfig) {
                ++s.outbox_needs_config;
            } else {
                ++s.outbox_queued;
            }
        }
        s.last_task_id = m.sender->last_task_id();
    }
    s.last_submission_id = m.last_submission_id;
    s.scene_name         = m.scene.name;
    return s;
}

} // namespace ergo::live_review
