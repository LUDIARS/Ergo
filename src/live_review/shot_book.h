#pragma once
/// The shots of the open annotations and their captures (§6.3). ergo_live_review internal.
///
/// - Annotations made while paused share one shot for that pause; while running, each gets its own.
/// - Layout annotations share a separate "layout shot" for the pause; every layout commit retakes only it.
/// - A layout commit ends the shared select / pen shot: the next one is taken from the moved screen.
/// - At most 8 shots (layout shot included). A capture not delivered within 2 s leaves the shot imageless.

#include <cstdint>
#include <memory>
#include <set>
#include <vector>

#include "capture_mailbox.h"
#include "ergo/live_review/annotation.h"
#include "ergo/live_review/providers.h"

namespace ergo::live_review::detail {

class ShotBook {
public:
    struct Context {
        SceneRef      scene;
        Viewport      viewport;
        std::uint64_t frame      = 0;
        double        world_time = 0.0;
        bool          paused     = false;
        double        now        = 0.0;  ///< session real time (s)
    };

    static constexpr double kCaptureTimeoutSeconds = 2.0;

    explicit ShotBook(IFrameCapture* capture);

    /// Tracks pause transitions: a new pause starts a new shared shot.
    void observe_pause(bool paused);

    /// The shot for a select / pen annotation; 0 when a new shot is needed and 8 exist.
    std::uint32_t shot_for_mark(const Context& ctx);
    /// The layout shot (retaken); 0 when a new shot is needed and 8 exist.
    std::uint32_t layout_shot(const Context& ctx);
    /// True when layout_shot() would not need a 9th shot.
    bool can_take_layout_shot(const Context& ctx);
    /// Called after a layout commit.
    void end_shared_mark_shot();

    /// Drops shots no annotation refers to.
    void prune(const std::set<std::uint32_t>& referenced);
    void clear();

    /// Receives delivered frames and expires the ones past 2 s.
    void tick(double now);
    bool capture_pending() const { return !pending_.empty(); }

    const std::vector<Shot>& shots() const { return shots_; }
    std::vector<Shot>&       shots() { return shots_; }
    Shot*                    find(std::uint32_t serial);

private:
    struct Pending {
        std::uint32_t shot     = 0;
        std::uint64_t ticket   = 0;
        double        deadline = 0.0;
    };

    std::uint32_t create(const Context& ctx, bool layout);
    void          request_capture(Shot& shot, double now);

    IFrameCapture*                  capture_;
    std::shared_ptr<CaptureMailbox> mailbox_;
    std::vector<Shot>               shots_;
    std::vector<Pending>            pending_;
    std::uint32_t                   next_serial_  = 1;
    std::uint64_t                   next_ticket_  = 1;
    std::uint64_t                   pause_epoch_  = 0;
    bool                            was_paused_   = false;
    std::uint32_t                   shared_shot_  = 0;
    std::uint64_t                   shared_epoch_ = 0;
    std::uint32_t                   layout_shot_  = 0;
    std::uint64_t                   layout_epoch_ = 0;
};

} // namespace ergo::live_review::detail
