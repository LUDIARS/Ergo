#include "scene_editor_view.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace ergo::studio::views {

namespace se = plugins::scene_editor;
using ergo::common::jsonm::JsonValue;

namespace {

std::string number_text(double v) {
    std::ostringstream out;
    out.precision(6);
    out << v;
    return out.str();
}

const se::ActorSummary* find_actor(const se::SceneInfo& scene, const std::string& id) {
    for (const auto& a : scene.actors)
        if (a.id == id) return &a;
    return nullptr;
}

/// The actors in tree order (parents before children), each with its depth.
void tree_order(const se::SceneInfo& scene, const std::string& parent, int depth,
                std::vector<std::pair<const se::ActorSummary*, int>>& out) {
    for (const auto& a : scene.actors) {
        if (a.parent != parent) continue;
        if (std::any_of(out.begin(), out.end(), [&](const auto& e) { return e.first == &a; })) continue;
        out.emplace_back(&a, depth);
        if (depth < 32) tree_order(scene, a.id, depth + 1, out);
    }
}

JsonValue vec3_json(const std::array<double, 3>& v) {
    JsonValue a = JsonValue::make_array();
    for (double x : v) a.push(JsonValue::make_number(x));
    return a;
}

} // namespace

bool parse_vec3(const std::string& text, std::array<double, 3>& out) {
    std::string s = text;
    std::replace(s.begin(), s.end(), ',', ' ');
    std::istringstream in(s);
    std::array<double, 3> v{};
    for (double& x : v) {
        if (!(in >> x) || !std::isfinite(x)) return false;
    }
    std::string rest;
    if (in >> rest) return false;
    out = v;
    return true;
}

std::string vec3_text(const std::array<double, 3>& v) {
    return number_text(v[0]) + ", " + number_text(v[1]) + ", " + number_text(v[2]);
}

std::string free_copy_id(const se::SceneInfo& scene, const std::string& base) {
    for (int n = 1;; ++n) {
        const std::string id = base + "_copy" + (n == 1 ? std::string() : std::to_string(n));
        if (find_actor(scene, id) == nullptr) return id;
    }
}

void SceneEditorView::select(const std::string& scene, const std::string& actor, const se::ActorSummary* summary) {
    scene_ = scene;
    actor_ = actor;
    fields_ = {};
    if (summary != nullptr) {
        fields_ = {summary->name, summary->parent, vec3_text(summary->pos), vec3_text(summary->scale)};
    }
    ++local_revision_;
}

void SceneEditorView::note(std::string text, bool ok) {
    notice_ = std::move(text);
    notice_ok_ = ok;
    ++local_revision_;
}

void SceneEditorView::build(ui::ViewBuilder& b) {
    const std::vector<se::SceneInfo> scenes = plugin_.scenes();
    b.title("シーン");
    if (scenes.empty()) {
        b.muted("シーンがありません。エンジンが ergo_scene_link でシーンを publish すると出ます。");
        return;
    }
    const se::SceneInfo* scene = nullptr;
    for (const auto& s : scenes)
        if (s.id == scene_) scene = &s;
    if (scene == nullptr) {
        scene = &scenes.front();
        if (scene_ != scene->id) select(scene->id, {}, nullptr);
    }

    {
        ui::ViewBuilder list = b.row(6);
        for (const auto& s : scenes) {
            list.list_item(s.id, s.id == scene->id, [this, id = s.id] { select(id, {}, nullptr); },
                           s.app + " · " + std::to_string(s.actors.size()));
        }
    }
    const std::string scene_id = scene->id;
    {
        ui::ViewBuilder bar = b.row(8);
        bar.name_next("save");
        bar.button("保存", [this, scene_id] {
            note(plugin_.save(scene_id) ? "保存を依頼しました" : "シーンが見つかりません", true);
        }, false, true);
        if (const auto saved = plugin_.last_save(scene_id)) {
            if (saved->ok) bar.label("保存しました", &b.theme().ok);
            else bar.label("保存できませんでした: " + saved->error, &b.theme().error);
        }
    }
    if (!notice_.empty()) b.label(notice_, notice_ok_ ? &b.theme().muted : &b.theme().error);

    {
        ui::ViewBuilder tree = b.panel(4);
        tree.label("アクター");
        std::vector<std::pair<const se::ActorSummary*, int>> order;
        tree_order(*scene, "", 0, order);
        for (const auto& a : scene->actors) {   // parents missing from the scene: shown at the root
            if (std::none_of(order.begin(), order.end(), [&](const auto& e) { return e.first == &a; }))
                order.emplace_back(&a, 0);
        }
        for (const auto& [a, depth] : order) {
            const std::string text = std::string(static_cast<size_t>(depth) * 2, ' ') + (a->name.empty() ? a->id : a->name);
            tree.list_item(text, a->id == actor_, [this, scene_id, id = a->id, a = *a] { select(scene_id, id, &a); },
                           a->type);
        }
        ui::ViewBuilder add = tree.row(6);
        add.text_field(new_id_, "新しい id", 120);
        add.text_field(new_name_, "名前", 120);
        add.name_next("add-actor");
        add.button("追加", [this, scene_id] {
            if (new_id_.empty()) return note("id を入れてください", false);
            const se::SceneInfo* current = nullptr;
            const auto all = plugin_.scenes();
            for (const auto& s : all)
                if (s.id == scene_id) current = &s;
            if (current != nullptr && find_actor(*current, new_id_) != nullptr) return note("その id は使われています", false);
            // A new actor goes under the selected one.
            plugin_.add_actor(scene_id, new_id_, new_name_, "Actor", actor_);
            note("「" + new_id_ + "」の追加を依頼しました", true);
            new_id_.clear();
            new_name_.clear();
        });
    }

    const se::ActorSummary* actor = find_actor(*scene, actor_);
    ui::ViewBuilder inspector = b.panel(4);
    if (actor == nullptr) {
        inspector.muted("アクターを選ぶと、ここで編集できます");
        return;
    }
    inspector.label(actor->id + " (" + actor->type + ")");
    const std::string actor_id = actor->id;
    auto send = [this, scene_id, actor_id](const char* field, JsonValue value) {
        plugin_.patch(scene_id, actor_id, field, value);
    };
    {
        ui::ViewBuilder r = inspector.row(6);
        r.label("名前");
        r.text_field(fields_.name, "名前", 200, [this, send] { send("name", JsonValue::make_string(fields_.name)); });
    }
    {
        ui::ViewBuilder r = inspector.row(6);
        r.label("親");
        r.text_field(fields_.parent, "(なし)", 200, [this, send] { send("parent", JsonValue::make_string(fields_.parent)); });
    }
    {
        ui::ViewBuilder r = inspector.row(6);
        r.label("位置");
        r.text_field(fields_.pos, "x, y, z", 200);
    }
    {
        ui::ViewBuilder r = inspector.row(6);
        r.label("拡大");
        r.text_field(fields_.scale, "x, y, z", 200);
    }
    ui::ViewBuilder actions = inspector.row(8);
    actions.name_next("apply");
    actions.button("反映", [this, send] {
        std::array<double, 3> pos{}, scale{};
        if (!parse_vec3(fields_.pos, pos) || !parse_vec3(fields_.scale, scale))
            return note("位置と拡大は数を 3 つ (例: 1, 0, -2) で入れてください", false);
        send("name", JsonValue::make_string(fields_.name));
        send("parent", JsonValue::make_string(fields_.parent));
        send("transform.pos", vec3_json(pos));
        send("transform.scale", vec3_json(scale));
        note("反映を依頼しました (エンジンが受け付けなかった値は元に戻ります)", true);
    }, true);
    actions.name_next("duplicate");
    actions.button("複製", [this, scene_id, actor_id, copy = free_copy_id(*scene, actor_id)] {
        plugin_.duplicate_actor(scene_id, actor_id, copy);
        note("「" + copy + "」として複製を依頼しました", true);
    });
    actions.name_next("remove");
    actions.button("削除", [this, scene_id, actor_id] {
        plugin_.remove_actor(scene_id, actor_id);
        select(scene_id, {}, nullptr);
        note("「" + actor_id + "」の削除を依頼しました (子はルートに移ります)", true);
    });
}

} // namespace ergo::studio::views
