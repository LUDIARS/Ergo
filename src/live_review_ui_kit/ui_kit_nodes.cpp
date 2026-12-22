/// Node lookup and boundary building over an ergo_ui_kit tree.
#include "ui_kit_nodes.h"

#include <cstdio>

namespace ergo::live_review {

std::string ui_kit_target_id(const ui_kit::Node& root, const ui_kit::Node& node) {
    if (&node == &root) return {};
    const std::string& path = node.resolved_path;
    const std::string  head = root.name + "/";
    if (path.compare(0, head.size(), head) == 0) return path.substr(head.size());
    return path;
}

namespace detail {

namespace {

bool contains(const ui_kit::Rect& r, float x, float y) {
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

/// Front-most chain under the point in `n`'s subtree, innermost first.
void chain_at(const ui_kit::Node& n, float x, float y, std::vector<const ui_kit::Node*>& out) {
    if (!n.visible) return;
    for (auto it = n.children.rbegin(); it != n.children.rend(); ++it) {
        const std::size_t before = out.size();
        chain_at(*it, x, y, out);
        if (out.size() != before) {
            if (contains(n.resolved_rect, x, y)) out.push_back(&n);
            return;
        }
    }
    if (contains(n.resolved_rect, x, y)) out.push_back(&n);
}

std::string json_string(const std::string& s) {
    std::string out = "\"";
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += ch;
        } else if (c < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
            out += buf;
        } else {
            out += ch;
        }
    }
    out += '"';
    return out;
}

} // namespace

const ui_kit::Node* find_ui_kit_node(const ui_kit::Node& root, std::string_view target_id) {
    if (target_id.empty()) return nullptr;
    const ui_kit::Node* cur   = &root;
    std::size_t         start = 0;
    while (start <= target_id.size()) {
        const std::size_t slash = target_id.find('/', start);
        const std::string_view seg =
            target_id.substr(start, slash == std::string_view::npos ? std::string_view::npos : slash - start);
        const ui_kit::Node* next = nullptr;
        for (const auto& c : cur->children) {
            if (c.name == seg) {
                next = &c;
                break;
            }
        }
        if (!next) return nullptr;
        cur = next;
        if (slash == std::string_view::npos) break;
        start = slash + 1;
    }
    return cur;
}

std::string ui_kit_full_path(const ui_kit::Node& root, std::string_view target_id) {
    return root.name + "/" + std::string(target_id);
}

std::vector<const ui_kit::Node*> ui_kit_nodes_at(const ui_kit::Node& root, float x, float y) {
    std::vector<const ui_kit::Node*> out;
    chain_at(root, x, y, out);
    if (!out.empty() && out.back() == &root) out.pop_back();
    return out;
}

Boundary ui_kit_boundary(const ui_kit::Node& root, const ui_kit::Node& node, const UiKitOptions& options) {
    const float scale = options.scale > 0.0f ? options.scale : 1.0f;
    const auto& r     = node.resolved_rect;
    Boundary b;
    b.kind  = options.kind;
    b.id    = ui_kit_target_id(root, node);
    b.path  = b.id;
    b.label = (node.kind == ui_kit::NodeKind::Text && !node.text.empty()) ? node.text : node.name;
    b.rect  = RectPx{r.x / scale, r.y / scale, r.w / scale, r.h / scale};
    HostRect host;
    host.unit       = "px";
    host.x          = r.x;
    host.y          = r.y;
    host.w          = r.w;
    host.h          = r.h;
    b.host_rect     = host;
    const auto pf   = options.pf_ids.find(b.id);
    b.attrs_json    = pf == options.pf_ids.end() ? "{}" : "{\"pfId\":" + json_string(pf->second) + "}";
    return b;
}

std::string ui_kit_scene_key(const SceneRef& scene) {
    if (!scene.layout_id.empty()) return scene.layout_id;
    if (!scene.frame_id.empty()) return scene.frame_id;
    return scene.name;
}

} // namespace detail
} // namespace ergo::live_review
