#pragma once
/// In-process layout overrides keyed by (scene, target_id) (§17.2). ergo_live_review internal.
///
/// The host's ILayoutEditor has no scene parameter, so the book makes the key real: leaving a scene reverts
/// its overrides at the host, entering a scene applies its overrides again (EG-LR-9: nothing is written).

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "ergo/live_review/providers.h"

namespace ergo::live_review::detail {

/// The scene part of the key: layout id, then frame id, then name.
std::string scene_key(const SceneRef& scene);

class LayoutBook {
public:
    struct Override {
        Boundary                original;  ///< the boundary before the first move (rect + host_rect)
        RectPx                  current;
        std::optional<HostRect> host_now;  ///< what apply() returned last
    };

    explicit LayoutBook(ILayoutEditor* editor);

    bool available() const { return editor_ != nullptr; }
    bool editable(const Boundary& target) const;

    /// Forwards to apply(); on success records / updates the override (the first original is kept).
    /// Refused (EG-LR-10) leaves the book unchanged.
    std::optional<HostRect> apply(const std::string& scene, const Boundary& target, const RectPx& rect);

    const Override* find(const std::string& scene, std::string_view target_id) const;

    /// revert() at the host and forget the override.
    bool revert(const std::string& scene, std::string_view target_id);
    /// revert() every override (every scene).
    void revert_all();

    /// Leaving `from` / entering `to` (§17.2).
    void change_scene(const std::string& from, const std::string& to);

    std::size_t size() const { return overrides_.size(); }

private:
    using Key = std::pair<std::string, std::string>;

    ILayoutEditor*            editor_;
    std::map<Key, Override>   overrides_;
};

} // namespace ergo::live_review::detail
