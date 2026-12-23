#pragma once

/// Link - the game-side client of Ergo Studio's `situation` plugin (target `ergo_situation_link`).
///
/// Connects out to `ws://host:5170/situation/ws` over the shared transport (`ergo_common_ws`),
/// reports what the Runtime is doing and applies what the tool asks for: pin, preview, fact
/// overrides, staging a recipe, capturing the current state, reloading the definitions.
/// Built the same way as ergo_scene_link: frames arrive on the socket thread and are only
/// queued; the host applies them on its own thread with poll().
///
///     ergo::situation::Link link;
///     link.set_app_name("harbor-demo");
///     link.attach(&runtime, &facts, &director);
///     link.connect();                      // async; reconnects until disconnect()
///     ...
///     link.poll();                         // once per tick, between two ticks
///     director.tick_boundary();
///     runtime.tick(facts, dt_ms);
///
/// Wire format (JSON, one message per frame): spec/feature/module/situation.md.
/// Limits: an incoming frame over 1 MiB, broken JSON or an unknown `type` is answered with
/// `ack {ok:false}` and not applied; at most 256 requests wait for poll() (more are refused);
/// an outgoing `state` is at most 256 KiB (the fact list is cut and `truncated` is set).
/// The tool never sends a file location: a recipe travels as its content.
///
/// Thread-safety: connect / disconnect / attach / set_* / poll are called from the host thread;
/// receive() may be called from any thread.

#include "ergo/situation/facts.h"
#include "ergo/situation/runtime.h"
#include "ergo/situation/stage_director.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace ergo::situation {

class Link {
public:
    /// Receives each outgoing text frame (see set_transport()).
    using SendHook = std::function<void(const std::string& frame)>;
    /// What "reload the definitions" does in this host (typically load_set_from_dir + swap_set).
    /// Returns false with a reason when the reload failed.
    using ReloadFn = std::function<bool(std::string& err)>;

    static constexpr std::size_t kMaxFrameBytes  = 1024 * 1024;
    static constexpr std::size_t kMaxStateBytes  = 256 * 1024;
    static constexpr std::size_t kMaxQueued      = 256;
    static constexpr double      kStateIntervalMs = 500.0;

    Link();
    ~Link();

    Link(const Link&)            = delete;
    Link& operator=(const Link&) = delete;

    /// Start connecting in the background. False if already started, if a transport hook is
    /// installed, or if host / port is empty.
    bool connect(const std::string& host = "127.0.0.1", uint16_t port = 5170,
                 const std::string& path = "/situation/ws");
    void disconnect();
    /// True while the WebSocket session is open (always true while a transport hook is installed).
    bool is_connected() const;

    /// Name shown for this game in the tool (default "anonymous"). Sent in `hello`.
    void set_app_name(std::string app);

    /// What poll() reads and drives. `director` may be null (then staging is not offered).
    /// The objects must outlive the link or be detached with attach(nullptr, nullptr, nullptr).
    void attach(Runtime* runtime, Facts* facts, StageDirector* director);
    void set_reload(ReloadFn fn);

    /// Apply the queued requests (each answered with an `ack`), then send `state` when it
    /// changed or 500 ms passed, and `stage_report` when a stage run finished. Call once per
    /// tick between two ticks. Returns how many requests were applied successfully.
    std::size_t poll();

    /// Transport seam for tests or a host that owns its own socket: outgoing frames go to the
    /// hook instead of the WebSocket, and installing it counts as a connection opening
    /// (`hello` is sent right away). Pass nullptr to remove it. The hook runs under the link's
    /// lock and must not call back into the link.
    void set_transport(SendHook hook);

    /// Process one incoming frame as if it had arrived from the tool. True when it was queued.
    bool receive(const std::string& frame);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ergo::situation
