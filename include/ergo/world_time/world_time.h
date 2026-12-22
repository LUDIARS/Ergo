#pragma once

/// ergo::world_time — global time-scale composer for hit-stop / hit-slow
/// gameplay effects.
///
/// Port of the WorldTimeScale feature from VGA-Team2026/Foundation (Unity)
/// to plain C++17. Hosts call `update(real_dt)` once per frame to advance
/// the composer and obtain the simulation `dt`. Gameplay code uses that dt;
/// observers (camera, particle systems, audio) can additionally subscribe
/// via `ITimeScaleTarget` to react to the current scale directly.
///
/// Single-active-effect model: a fresh `hit_stop` / `hit_slow` overrides
/// any in-progress effect. Use `force_stop` to cancel without starting a
/// new one.
///
/// Pause requests sit on top of the effect:
///
///     effective scale = paused ? 0 : effect scale
///
/// World time is paused while at least one request acquired with
/// `acquire_pause` is still held. While paused the effect is frozen (the
/// HitStop remaining time and the HitSlow elapsed time do not advance) and
/// resumes where it left off on the first unpaused frame.

#include "ergo/world_time/easing.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

namespace ergo::world_time {

/// Phases of the composer state machine.
enum class Phase {
    None,            ///< no active effect, time_scale = 1.0
    HitStopActive,   ///< full freeze (time_scale = 0)
    HitSlowIn,       ///< 1.0 -> center_time_scale (eased)
    HitSlowLoop,     ///< holding at center_time_scale
    HitSlowOut,      ///< center_time_scale -> 1.0 (eased)
};

/// Times produced by one `Engine::advance` call.
struct FrameTimes {
    float real_dt;      ///< host real dt, clamped to >= 0
    float world_dt;     ///< real_dt * time_scale (0 while paused)
    float time_scale;   ///< effective scale for this frame
    bool  paused;       ///< at least one pause request was held
};

/// Handle for one pause request. 0 is never a valid token: the disabled
/// build (`world_time_dummy.cpp`) returns 0 to mean "cannot pause".
using PauseToken = std::uint32_t;

/// Subscriber that wants to receive per-frame time-scale notifications.
///
/// `Engine::advance` / `update` call `on_time_scale_update(scale)` for every
/// registered target after computing the new scale. The scale is always the
/// effective one (0 while paused), including the immediate notification
/// from `force_stop`. Targets must remain
/// alive while registered; null entries are detected and pruned, but
/// dangling pointers are undefined behavior — call `unregister_target`
/// in your destructor.
class ITimeScaleTarget {
public:
    virtual ~ITimeScaleTarget() = default;
    virtual void on_time_scale_update(float time_scale) = 0;
};

/// Marker alias to mirror the Foundation naming convention. Functionally
/// identical to `ITimeScaleTarget`.
using IHitStopTarget = ITimeScaleTarget;

class Engine {
public:
    static Engine& instance();

    Engine(const Engine&)            = delete;
    Engine& operator=(const Engine&) = delete;

    // ---- Effect triggers (single-active, overwrite) ----------------------

    /// Freeze the world for `duration_seconds`. Replaces any in-progress
    /// effect. `duration_seconds <= 0` is a no-op.
    void hit_stop(float duration_seconds);

    /// Three-phase slow motion: lerp 1.0 -> `center_time_scale` over the
    /// transition window, hold for `center_hold_time`, then lerp back.
    /// Replaces any in-progress effect.
    ///
    /// Parameters:
    /// - `duration_seconds`     total effect length, must be > 0
    /// - `center_weight`        0..1; reserved for future weighting (kept
    ///                          for Foundation API parity, currently unused
    ///                          inside the curve)
    /// - `center_time_scale`    scale during the Loop phase (typically
    ///                          0.0..1.0 but unclamped — feel free to use
    ///                          values >1 for fast-forward)
    /// - `center_hold_time`     hold duration; clamped to <= duration
    /// - `e`                    easing applied to the In and Out lerps
    void hit_slow(float duration_seconds,
                  float center_weight,
                  float center_time_scale,
                  float center_hold_time,
                  Ease  e = Ease::InOutQuad);

    /// Cancel any active effect immediately and notify observers once with
    /// the effective scale (1.0, or 0 while paused). Pause requests are not
    /// touched.
    void force_stop();

    // ---- Pause requests --------------------------------------------------

    /// Add one request to stop world time and return its token (never 0).
    /// Requests are independent: world time stays paused until every
    /// token has been released. `reason` is kept for diagnostics, cut to
    /// 64 bytes.
    PauseToken acquire_pause(std::string_view reason);

    /// Release one request. Idempotent: 0, unknown and already released
    /// tokens are ignored. Never releases another request.
    void release_pause(PauseToken token);

    /// True while at least one pause request is held.
    bool        is_paused()   const;
    std::size_t pause_count() const;

    // ---- Per-frame -------------------------------------------------------

    /// Advance by `real_dt` seconds (negative is treated as 0) and notify
    /// every registered observer with the effective scale. While paused,
    /// `world_dt` is 0 and the effect does not advance. Call once a frame.
    FrameTimes advance(float real_dt);

    /// Thin wrapper kept for existing hosts: `advance(real_dt).world_dt`.
    float update(float real_dt);

    // ---- Observers -------------------------------------------------------

    /// Register a target. Duplicate registrations are ignored.
    void register_target(ITimeScaleTarget* target);

    /// Remove a previously-registered target. Idempotent.
    void unregister_target(ITimeScaleTarget* target);

    // ---- Queries ---------------------------------------------------------

    Phase       current_phase()     const;
    /// Effective scale: 0 while paused, otherwise `effect_time_scale()`.
    float       current_time_scale() const;
    /// Scale from HitStop / HitSlow only, ignoring pause requests.
    float       effect_time_scale()  const;
    /// Sum of every `world_dt` returned so far. Never decreases and does
    /// not grow while paused.
    double      world_time_seconds() const;
    bool        is_hit_stop()       const;
    bool        is_hit_slow()       const;
    std::size_t target_count()      const;

private:
    Engine();
    ~Engine();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ergo::world_time
