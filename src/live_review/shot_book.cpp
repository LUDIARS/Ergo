#include "shot_book.h"

#include <algorithm>

#include "ergo/live_review/payload.h"
#include "image_ops.h"

namespace ergo::live_review::detail {

ShotBook::ShotBook(IFrameCapture* capture)
    : capture_(capture), mailbox_(std::make_shared<CaptureMailbox>()) {}

void ShotBook::observe_pause(bool paused) {
    if (paused && !was_paused_) ++pause_epoch_;
    was_paused_ = paused;
}

Shot* ShotBook::find(std::uint32_t serial) {
    for (Shot& s : shots_) {
        if (s.serial == serial) return &s;
    }
    return nullptr;
}

std::uint32_t ShotBook::create(const Context& ctx, bool layout) {
    if (shots_.size() >= kMaxShots) return 0;
    Shot shot;
    shot.serial      = next_serial_++;
    shot.scene       = ctx.scene;
    shot.viewport    = ctx.viewport;
    shot.frame       = ctx.frame;
    shot.world_time  = ctx.world_time;
    shot.paused      = ctx.paused;
    shot.layout_shot = layout;
    shots_.push_back(std::move(shot));
    request_capture(shots_.back(), ctx.now);
    return shots_.back().serial;
}

void ShotBook::request_capture(Shot& shot, double now) {
    shot.frame_image.reset();
    shot.image.reset();
    pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                  [&](const Pending& p) { return p.shot == shot.serial; }),
                   pending_.end());
    if (capture_ == nullptr) return;
    const std::uint64_t ticket = next_ticket_++;
    pending_.push_back(Pending{shot.serial, ticket, now + kCaptureTimeoutSeconds});
    std::weak_ptr<CaptureMailbox> box = mailbox_;
    capture_->request([box, ticket](std::optional<Image> image) {
        if (auto mailbox = box.lock()) mailbox->put(ticket, std::move(image));
    });
}

std::uint32_t ShotBook::shot_for_mark(const Context& ctx) {
    observe_pause(ctx.paused);
    if (ctx.paused && shared_shot_ != 0 && shared_epoch_ == pause_epoch_ && find(shared_shot_) != nullptr) {
        return shared_shot_;
    }
    const std::uint32_t serial = create(ctx, false);
    if (serial != 0 && ctx.paused) {
        shared_shot_  = serial;
        shared_epoch_ = pause_epoch_;
    }
    return serial;
}

std::uint32_t ShotBook::layout_shot(const Context& ctx) {
    observe_pause(ctx.paused);
    if (ctx.paused && layout_shot_ != 0 && layout_epoch_ == pause_epoch_) {
        if (Shot* shot = find(layout_shot_)) {
            shot->scene      = ctx.scene;
            shot->viewport   = ctx.viewport;
            shot->frame      = ctx.frame;
            shot->world_time = ctx.world_time;
            request_capture(*shot, ctx.now);
            return layout_shot_;
        }
    }
    const std::uint32_t serial = create(ctx, true);
    layout_shot_  = ctx.paused ? serial : 0;
    layout_epoch_ = pause_epoch_;
    return serial;
}

bool ShotBook::can_take_layout_shot(const Context& ctx) {
    observe_pause(ctx.paused);
    if (ctx.paused && layout_shot_ != 0 && layout_epoch_ == pause_epoch_ && find(layout_shot_) != nullptr) {
        return true;
    }
    return shots_.size() < kMaxShots;
}

void ShotBook::end_shared_mark_shot() { shared_shot_ = 0; }

void ShotBook::prune(const std::set<std::uint32_t>& referenced) {
    shots_.erase(std::remove_if(shots_.begin(), shots_.end(),
                                [&](const Shot& s) { return referenced.count(s.serial) == 0; }),
                 shots_.end());
    pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                  [&](const Pending& p) { return referenced.count(p.shot) == 0; }),
                   pending_.end());
    if (shared_shot_ != 0 && referenced.count(shared_shot_) == 0) shared_shot_ = 0;
    if (layout_shot_ != 0 && referenced.count(layout_shot_) == 0) layout_shot_ = 0;
}

void ShotBook::clear() { prune({}); }

void ShotBook::tick(double now) {
    for (CaptureMailbox::Delivery& d : mailbox_->drain()) {
        const auto it = std::find_if(pending_.begin(), pending_.end(),
                                     [&](const Pending& p) { return p.ticket == d.ticket; });
        if (it == pending_.end()) continue;  // expired, retaken or pruned
        Shot* shot = find(it->shot);
        pending_.erase(it);
        if (shot == nullptr || !d.image || !image_valid(*d.image)) continue;
        shot->frame_image = downscale_to_long_side(to_top_down(std::move(*d.image)), kCaptureLongSidePx);
    }
    pending_.erase(std::remove_if(pending_.begin(), pending_.end(),
                                  [&](const Pending& p) { return now >= p.deadline; }),
                   pending_.end());
}

} // namespace ergo::live_review::detail
