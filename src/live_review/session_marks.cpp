/// Session: select, pen and eraser annotations (§6.2).
#include <algorithm>

#include "ergo/live_review/payload.h"
#include "ergo/live_review/stroke.h"
#include "session_impl.h"
#include "text.h"

namespace ergo::live_review {

namespace {

constexpr std::size_t kMaxRawPoints = 65536;  // raw points of one stroke kept before simplification

} // namespace

AddResult Session::add_select(const RectPx& rect, const Boundary* target, std::string_view note) {
    Impl& m = *impl_;
    if (!m.enabled) return AddResult::Disabled;
    if (!m.pause.redline()) return AddResult::NotInRedline;
    if (!(rect.w > 0.0f) || !(rect.h > 0.0f) || m.viewport.width <= 0 || m.viewport.height <= 0) return AddResult::Empty;
    if (m.annotations.size() >= kMaxAnnotations) return AddResult::AnnotationLimit;
    const std::uint32_t shot = m.shot_book.shot_for_mark(m.shot_context());
    if (shot == 0) return AddResult::ShotLimit;
    Annotation a;
    a.serial = m.next_annotation++;
    a.shot   = shot;
    a.kind   = AnnotationKind::Select;
    a.note   = detail::sanitize_note(note, kMaxNoteChars);
    a.rect   = normalize_rect(rect, m.viewport);
    if (target != nullptr) a.target = target_of(*target);
    m.annotations.push_back(std::move(a));
    return AddResult::Added;
}

bool Session::begin_stroke(PointPx point) {
    Impl& m = *impl_;
    if (!m.enabled || !m.pause.redline()) return false;
    if (m.pen_strokes.size() >= kMaxStrokesPerAnnotation || m.stroke_count() >= kMaxStrokesTotal) return false;
    m.live_stroke.clear();
    m.live_stroke.push_back(point);
    m.stroking = true;
    return true;
}

void Session::extend_stroke(PointPx point) {
    Impl& m = *impl_;
    if (!m.stroking || m.live_stroke.size() >= kMaxRawPoints) return;
    m.live_stroke.push_back(point);
}

bool Session::end_stroke() {
    Impl& m = *impl_;
    if (!m.stroking) return false;
    m.stroking = false;
    std::vector<PointPx> simplified = simplify_stroke(m.live_stroke, 1.5f, kMaxPointsPerStroke);
    m.live_stroke.clear();
    if (simplified.empty()) return false;
    if (simplified.size() == 1) simplified.push_back(simplified.front());  // a dot is a 2-point stroke
    if (m.point_count() + simplified.size() > kMaxPointsTotal) return false;
    m.pen_strokes.push_back(std::move(simplified));
    return true;
}

AddResult Session::commit_pen(std::string_view note) {
    Impl& m = *impl_;
    if (!m.enabled) return AddResult::Disabled;
    if (!m.pause.redline()) return AddResult::NotInRedline;
    if (m.pen_strokes.empty() || m.viewport.width <= 0 || m.viewport.height <= 0) return AddResult::Empty;
    if (m.annotations.size() >= kMaxAnnotations) return AddResult::AnnotationLimit;
    const std::uint32_t shot = m.shot_book.shot_for_mark(m.shot_context());
    if (shot == 0) return AddResult::ShotLimit;
    Annotation a;
    a.serial = m.next_annotation++;
    a.shot   = shot;
    a.kind   = AnnotationKind::Pen;
    a.note   = detail::sanitize_note(note, kMaxNoteChars);
    for (const auto& s : m.pen_strokes) a.strokes.push_back(normalize_stroke(s, m.viewport));
    m.pen_strokes.clear();
    m.annotations.push_back(std::move(a));
    return AddResult::Added;
}

void Session::cancel_pen() {
    impl_->pen_strokes.clear();
    impl_->live_stroke.clear();
    impl_->stroking = false;
}

std::size_t Session::pending_strokes() const { return impl_->pen_strokes.size(); }

const std::vector<std::vector<PointPx>>& Session::pending_stroke_points() const { return impl_->pen_strokes; }

const std::vector<PointPx>& Session::live_stroke_points() const { return impl_->live_stroke; }

std::size_t Session::erase_at(PointPx point, float radius_px) {
    Impl& m = *impl_;
    if (!m.enabled || !m.pause.redline()) return 0;
    std::size_t erased = 0;
    const std::size_t before_pending = m.pen_strokes.size();
    const Viewport vp = m.viewport;
    m.pen_strokes.erase(std::remove_if(m.pen_strokes.begin(), m.pen_strokes.end(),
                                       [&](const std::vector<PointPx>& s) {
                                           return distance_to_stroke(point, normalize_stroke(s, vp), vp) <= radius_px;
                                       }),
                        m.pen_strokes.end());
    erased += before_pending - m.pen_strokes.size();

    std::vector<std::string> reverted;
    for (auto it = m.annotations.begin(); it != m.annotations.end();) {
        const Viewport shot_vp = m.viewport_of(it->shot);
        bool remove = false;
        if (it->kind == AnnotationKind::Pen) {
            const std::size_t n = it->strokes.size();
            it->strokes.erase(std::remove_if(it->strokes.begin(), it->strokes.end(),
                                             [&](const Stroke& s) {
                                                 return distance_to_stroke(point, s, shot_vp) <= radius_px;
                                             }),
                              it->strokes.end());
            erased += n - it->strokes.size();
            remove = it->strokes.empty();
        } else if (it->kind == AnnotationKind::Select) {
            remove = it->rect && distance_to_frame(point, *it->rect, shot_vp) <= radius_px;
            if (remove) ++erased;
        } else {
            remove = (it->to_rect && distance_to_frame(point, *it->to_rect, shot_vp) <= radius_px) ||
                     (it->rect && distance_to_frame(point, *it->rect, shot_vp) <= radius_px);
            if (remove) {
                ++erased;
                m.layout.revert(it->scene_key, it->target ? it->target->id : std::string());
            }
        }
        it = remove ? m.annotations.erase(it) : it + 1;
    }
    m.prune_shots();
    return erased;
}

bool Session::remove_annotation(std::uint32_t serial) {
    Impl& m = *impl_;
    const auto it = std::find_if(m.annotations.begin(), m.annotations.end(),
                                 [&](const Annotation& a) { return a.serial == serial; });
    if (it == m.annotations.end()) return false;
    if (it->kind == AnnotationKind::Layout && it->target) m.layout.revert(it->scene_key, it->target->id);
    m.annotations.erase(it);
    m.prune_shots();
    return true;
}

bool Session::set_note(std::uint32_t serial, std::string_view note) {
    Annotation* a = impl_->find_annotation(serial);
    if (a == nullptr) return false;
    a->note = detail::sanitize_note(note, kMaxNoteChars);
    return true;
}

} // namespace ergo::live_review
