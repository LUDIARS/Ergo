#pragma once
/// Session::Impl, shared by session.cpp (state, pause, scene, tick), session_marks.cpp (select / pen /
/// eraser), session_layout.cpp (§17) and session_submit.cpp. ergo_live_review internal.

#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "ergo/live_review/session.h"
#include "layout_book.h"
#include "pause_control.h"
#include "sender.h"
#include "shot_book.h"

namespace ergo::live_review {

struct Session::Impl {
    Impl(Config cfg, SessionDeps d);

    detail::ShotBook::Context shot_context() const;
    Annotation* find_annotation(std::uint32_t serial);
    /// The layout annotation of (scene, target id), or nullptr.
    Annotation* find_layout(const std::string& scene, const std::string& target_id);
    /// True when `target_id` has a layout annotation in a scene other than `scene`.
    bool layout_in_other_scene(const std::string& scene, const std::string& target_id) const;
    Viewport viewport_of(std::uint32_t shot) const;
    /// Drops shots no annotation refers to.
    void prune_shots();
    std::size_t stroke_count() const;
    std::size_t point_count() const;

    Config                                 config;
    SessionDeps                            deps;
    bool                                   enabled;
    std::string                            url;
    detail::PauseControl                   pause;
    detail::ShotBook                       shot_book;
    detail::LayoutBook                     layout;
    Viewport                               viewport;
    SceneRef                               scene;
    std::vector<const IBoundaryProvider*>  boundary_providers;
    std::vector<Annotation>                annotations;
    std::uint32_t                          next_annotation = 1;
    std::vector<std::vector<PointPx>>      pen_strokes;    ///< simplified strokes of the open pen group
    std::vector<PointPx>                   live_stroke;    ///< the stroke being drawn
    bool                                   stroking = false;
    double                                 now      = 0.0;
    std::uint64_t                          frame    = 0;
    std::string                            last_submission_id;
    /// Declared last: destroyed first, so the worker stops before the providers it uses go away.
    std::unique_ptr<detail::Sender>        sender;
};

/// The boundary as an annotation target (text cut to §7 limits when the body is written).
TargetRef target_of(const Boundary& boundary);

} // namespace ergo::live_review
