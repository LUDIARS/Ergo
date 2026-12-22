/// Session: submit (§6.2, §7, EG-LR-2, EG-LR-3).
#include <algorithm>
#include <set>

#include "ergo/live_review/payload.h"
#include "identity.h"
#include "session_impl.h"
#include "shot_encoding.h"

namespace ergo::live_review {

SubmitResult Session::submit() {
    Impl& m = *impl_;
    if (!m.enabled) return SubmitResult::Disabled;
    if (m.annotations.empty()) return SubmitResult::NoAnnotations;  // EG-LR-2
    if (m.shot_book.capture_pending()) return SubmitResult::CapturePending;

    Submission sub;
    std::set<std::uint32_t> sent_serials;
    std::set<std::uint32_t> sent_shots;
    for (const Annotation& a : m.annotations) {
        if (a.kind == AnnotationKind::Layout && !m.config.send_layout) continue;
        sub.annotations.push_back(a);
        sent_serials.insert(a.serial);
        sent_shots.insert(a.shot);
    }
    if (sub.annotations.empty()) return SubmitResult::NothingToSend;
    if (m.url.empty() || m.deps.transport == nullptr) return SubmitResult::NotConfigured;
    if (!m.sender) return SubmitResult::StorageFailed;

    for (const Shot& s : m.shot_book.shots()) {
        if (sent_shots.count(s.serial)) sub.shots.push_back(s);
    }
    detail::encode_shot_images(sub.shots, sub.annotations, m.deps.encoder);

    sub.client_submission_id = m.deps.new_uuid ? m.deps.new_uuid() : detail::random_uuid_v4();
    sub.created_at           = m.deps.now_iso8601 ? m.deps.now_iso8601() : detail::now_iso8601_utc();
    sub.app.name             = m.config.app_name;
    sub.app.build            = m.config.app_build;
    sub.app.platform         = current_platform();
    sub.app.engine           = m.config.engine;

    std::string body = build_payload(sub);
    if (!m.sender->outbox().can_accept(body.size())) return SubmitResult::OutboxFull;
    switch (m.sender->outbox().add(sub.client_submission_id, std::move(body))) {
    case Outbox::AddResult::Added:       break;
    case Outbox::AddResult::Full:        return SubmitResult::OutboxFull;
    case Outbox::AddResult::WriteFailed: return SubmitResult::StorageFailed;
    }

    // Stored: the sent annotations leave the list (layout overrides stay, §17.2).
    m.annotations.erase(std::remove_if(m.annotations.begin(), m.annotations.end(),
                                       [&](const Annotation& a) { return sent_serials.count(a.serial) != 0; }),
                        m.annotations.end());
    m.prune_shots();
    m.last_submission_id = sub.client_submission_id;
    m.pen_strokes.clear();
    m.live_stroke.clear();
    m.stroking = false;
    m.pause.exit_redline();
    return SubmitResult::Queued;
}

} // namespace ergo::live_review
