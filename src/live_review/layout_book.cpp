#include "layout_book.h"

#include <set>

namespace ergo::live_review::detail {

std::string scene_key(const SceneRef& scene) {
    if (!scene.layout_id.empty()) return "layout:" + scene.layout_id;
    if (!scene.frame_id.empty()) return "frame:" + scene.frame_id;
    return "name:" + scene.name;
}

LayoutBook::LayoutBook(ILayoutEditor* editor) : editor_(editor) {}

bool LayoutBook::editable(const Boundary& target) const {
    return editor_ != nullptr && !target.id.empty() && editor_->editable(target);
}

std::optional<HostRect> LayoutBook::apply(const std::string& scene, const Boundary& target, const RectPx& rect) {
    if (!editable(target)) return std::nullopt;
    std::optional<HostRect> host = editor_->apply(target.id, rect);
    if (!host) return std::nullopt;
    const Key key{scene, target.id};
    auto it = overrides_.find(key);
    if (it == overrides_.end()) {
        Override o;
        o.original = target;
        it = overrides_.emplace(key, std::move(o)).first;
    }
    it->second.current  = rect;
    it->second.host_now = host;
    return host;
}

const LayoutBook::Override* LayoutBook::find(const std::string& scene, std::string_view target_id) const {
    const auto it = overrides_.find(Key{scene, std::string(target_id)});
    return it == overrides_.end() ? nullptr : &it->second;
}

bool LayoutBook::revert(const std::string& scene, std::string_view target_id) {
    const auto it = overrides_.find(Key{scene, std::string(target_id)});
    if (it == overrides_.end()) return false;
    if (editor_ != nullptr) editor_->revert(target_id);
    overrides_.erase(it);
    return true;
}

void LayoutBook::revert_all() {
    std::set<std::string> ids;
    for (const auto& [key, o] : overrides_) ids.insert(key.second);
    if (editor_ != nullptr) {
        for (const std::string& id : ids) editor_->revert(id);
    }
    overrides_.clear();
}

void LayoutBook::change_scene(const std::string& from, const std::string& to) {
    if (editor_ == nullptr || from == to) return;
    for (const auto& [key, o] : overrides_) {
        if (key.first == from) editor_->revert(key.second);
    }
    for (auto& [key, o] : overrides_) {
        if (key.first != to) continue;
        if (std::optional<HostRect> host = editor_->apply(key.second, o.current)) o.host_now = host;
    }
}

} // namespace ergo::live_review::detail
