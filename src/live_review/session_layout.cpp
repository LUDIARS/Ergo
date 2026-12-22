/// Session: layout annotations and in-process overrides (§17.2, EG-LR-9..12).
#include <algorithm>

#include "ergo/live_review/payload.h"
#include "ergo/live_review/stroke.h"
#include "session_impl.h"
#include "text.h"

namespace ergo::live_review {

std::optional<HostRect> Session::apply_layout(const Boundary& target, const RectPx& rect) {
    Impl& m = *impl_;
    if (!m.enabled || !m.pause.redline()) return std::nullopt;
    const std::string key = detail::scene_key(m.scene);
    if (m.layout_in_other_scene(key, target.id)) return std::nullopt;
    return m.layout.apply(key, target, rect);
}

LayoutResult Session::commit_layout(const Boundary& target, const RectPx& rect, std::string_view note) {
    Impl& m = *impl_;
    if (!m.enabled) return LayoutResult::Disabled;
    if (!m.pause.redline()) return LayoutResult::NotInRedline;
    if (!m.layout.editable(target)) return LayoutResult::NotEditable;
    const std::string key = detail::scene_key(m.scene);
    if (m.layout_in_other_scene(key, target.id)) return LayoutResult::OtherScene;
    Annotation* existing = m.find_layout(key, target.id);
    if (existing == nullptr && m.annotations.size() >= kMaxAnnotations) return LayoutResult::AnnotationLimit;
    const detail::ShotBook::Context ctx = m.shot_context();
    if (!m.shot_book.can_take_layout_shot(ctx)) return LayoutResult::ShotLimit;

    const std::optional<HostRect> host = m.layout.apply(key, target, rect);
    if (!host) return LayoutResult::Refused;  // EG-LR-10: the UI goes back, no annotation
    const detail::LayoutBook::Override* ov = m.layout.find(key, target.id);
    const NormRect from = normalize_rect(ov->original.rect, m.viewport);
    const NormRect to   = normalize_rect(rect, m.viewport);

    if (from == to) {  // EG-LR-12: back at the original place
        if (existing != nullptr) {
            const std::uint32_t serial = existing->serial;
            m.annotations.erase(std::remove_if(m.annotations.begin(), m.annotations.end(),
                                               [&](const Annotation& a) { return a.serial == serial; }),
                                m.annotations.end());
        }
        m.layout.revert(key, target.id);
        m.prune_shots();
        return LayoutResult::Restored;
    }

    const std::uint32_t shot = m.shot_book.layout_shot(ctx);
    if (existing == nullptr) {
        Annotation a;
        a.serial    = m.next_annotation++;
        a.kind      = AnnotationKind::Layout;
        a.target    = target_of(ov->original);
        a.rect      = from;  // the place the app had decided, kept on later moves
        a.scene_key = key;
        m.annotations.push_back(std::move(a));
        existing = &m.annotations.back();
    }
    existing->shot    = shot;
    existing->to_rect = to;
    if (!note.empty() || existing->note.empty()) existing->note = detail::sanitize_note(note, kMaxNoteChars);
    if (ov->original.host_rect) {
        HostLayout h;
        h.unit = host->unit;
        h.from = *ov->original.host_rect;
        h.to   = *host;
        existing->host = h;
    } else {
        existing->host.reset();
    }
    m.shot_book.end_shared_mark_shot();
    m.prune_shots();
    return LayoutResult::Committed;
}

bool Session::revert_layout(std::string_view target_id) {
    Impl& m = *impl_;
    if (!m.enabled) return false;
    const std::string key = detail::scene_key(m.scene);
    const std::string id(target_id);
    m.annotations.erase(std::remove_if(m.annotations.begin(), m.annotations.end(),
                                       [&](const Annotation& a) {
                                           return a.kind == AnnotationKind::Layout && a.scene_key == key &&
                                                  a.target && a.target->id == id;
                                       }),
                        m.annotations.end());
    const bool reverted = m.layout.revert(key, id);
    m.prune_shots();
    return reverted;
}

void Session::revert_all_layouts() {
    Impl& m = *impl_;
    if (!m.enabled) return;
    m.annotations.erase(std::remove_if(m.annotations.begin(), m.annotations.end(),
                                       [](const Annotation& a) { return a.kind == AnnotationKind::Layout; }),
                        m.annotations.end());
    m.layout.revert_all();
    m.prune_shots();
}

std::size_t Session::layout_override_count() const { return impl_->layout.size(); }

} // namespace ergo::live_review
