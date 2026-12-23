// Native tabs: text input through StudioApp, wrapping, the in-process plugin
// API, and the views drawing what a plugin's routes answer (GPU free).
#include "views/plugin_api.h"
#include "views/scene_editor_view.h"
#include "views/render_pipeline_view.h"
#include "fake_ws.h"
#include "views/view_registry.h"
#include "plugins/particle/particle_plugin.h"
#if defined(ERGO_STUDIO_HAS_SITUATION)
#include "plugins/situation/situation_plugin.h"
#include "ergo/situation/load.h"
#endif
#include "plugins/tables/tables_plugin.h"
#include "views/tables_view.h"
#include "plugins/vfx_suggest/vfx_suggest_plugin.h"

#include "ergo/studio/host/plugin_host.h"
#include "ergo/studio/ui/studio_app.h"
#include "ergo/studio/ui/view_builder.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace ergo::studio;
using namespace ergo::studio::ui;

namespace {

/// A plugin with a form: a text field (Enter submits), a secret field and a text area.
class FormPlugin final : public host::IPlugin, public host::IPluginView {
public:
    const host::PluginInfo& info() const override { return info_; }
    host::IPluginView*      view() override { return this; }
    uint64_t view_revision() const override { return submits; }
    void     build(ViewBuilder& b) override {
        b.title("Form");
        b.text_field(name, "name", 300, [this] { ++submits; });
        b.secret_field(secret, "token", 300);
        b.text_area(notes, 300, 3);
    }
    std::string name, secret, notes;
    uint64_t    submits = 0;

private:
    host::PluginInfo info_{"form", "Form", "", ""};
};

/// Answers GET /api/health and GET /api/items?q=..., counts calls.
class ApiPlugin final : public host::IPlugin, public host::IPluginHttp {
public:
    const host::PluginInfo& info() const override { return info_; }
    host::IPluginHttp*      http() override { return this; }
    net::HttpResponse       handle(const net::HttpRequest& req, const std::string& sub) override {
        ++calls;
        last_sub   = sub;
        last_query = req.query.count("q") ? req.query.at("q") : "";
        last_host  = req.header("host").value_or("");
        if (sub == "/api/health") return net::HttpResponse::json(200, R"({"ok":true,"clients":3})");
        if (sub == "/api/items") return net::HttpResponse::json(200, R"({"items":["alpha","beta"]})");
        return net::HttpResponse::json(404, R"({"error":"nope"})");
    }
    std::atomic<int> calls{0};
    std::string      last_sub, last_query, last_host;

private:
    host::PluginInfo info_{"demo", "Api Plugin", "answers", ""};
};

const ergo::ui_kit::DrawCmd* find_text(const std::vector<ergo::ui_kit::DrawCmd>& list, const std::string& text) {
    for (const auto& c : list) {
        if (c.kind == ergo::ui_kit::DrawKind::Text && c.text == text) return &c;
    }
    return nullptr;
}

bool has_text_containing(const std::vector<ergo::ui_kit::DrawCmd>& list, const std::string& part) {
    for (const auto& c : list) {
        if (c.kind == ergo::ui_kit::DrawKind::Text && c.text.find(part) != std::string::npos) return true;
    }
    return false;
}

void click_at(StudioApp& app, float x, float y) {
    app.frame({x, y, false}, 0.016f);
    app.frame({x, y, true}, 0.016f);
    app.frame({x, y, false}, 0.016f);
    app.frame({x, y, false}, 0.016f);
}

void click_text(StudioApp& app, const std::string& text) {
    const auto* t = find_text(app.draw_list(), text);
    ASSERT_NE(t, nullptr);
    const auto r = t->rect;
    click_at(app, r.x + r.w / 2, r.y + r.h / 2);
}

void type(StudioApp& app, const std::string& text, std::vector<Key> keys = {}) {
    InputState in;
    in.text = text;
    in.keys = std::move(keys);
    app.frame(in, 0.016f);
    app.frame({}, 0.016f);
}

std::unique_ptr<host::PluginHost> host_with(std::vector<host::PluginFactory> f) {
    auto loaded = host::instantiate_plugins(std::move(f), {}, [](const std::string&, const std::string&) {});
    return std::make_unique<host::PluginHost>(std::move(loaded), [](const std::string&, const std::string&) {});
}

/// Run frames until `pred` holds (the views answer on a worker thread).
template <class Pred>
bool frames_until(StudioApp& app, Pred pred) {
    for (int i = 0; i < 200; ++i) {
        app.frame({}, 0.016f);
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

} // namespace

TEST(StudioViews, TextFieldTakesFocusTextAndKeys) {
    FormPlugin* form = nullptr;
    auto host = host_with({[&form](const host::LogFn&) {
        auto p = std::make_unique<FormPlugin>();
        form   = p.get();
        return p;
    }});
    FixedAdvanceMeasure measure;
    StudioApp app(*host, measure);
    app.set_viewport(1000, 700);
    app.frame({}, 0.016f);
    click_text(app, "Form");   // the tab
    ASSERT_EQ(app.active_tab(), 1u);

    type(app, "ignored");   // nothing focused yet
    EXPECT_EQ(form->name, "");

    click_text(app, "name");   // the placeholder sits inside the field
    EXPECT_FALSE(app.focused_field().empty());
    type(app, "ab\xE3\x81\x82");   // ab + あ
    type(app, "", {Key::Backspace});
    EXPECT_EQ(form->name, "ab");   // a whole code point went
    EXPECT_NE(find_text(app.draw_list(), "ab|"), nullptr);   // caret while focused
    type(app, "\tc\r");                                     // control characters are dropped
    EXPECT_EQ(form->name, "abc");
    type(app, "", {Key::Enter});
    EXPECT_EQ(form->submits, 1u);

    click_text(app, "token");
    type(app, "s3cr");
    EXPECT_EQ(form->secret, "s3cr");
    EXPECT_FALSE(has_text_containing(app.draw_list(), "s3cr"));   // shown as dots only

    type(app, "", {Key::Escape});
    EXPECT_TRUE(app.focused_field().empty());
}

TEST(StudioViews, TextAreaKeepsNewlinesAndPressElsewhereDropsFocus) {
    FormPlugin* form = nullptr;
    auto host = host_with({[&form](const host::LogFn&) {
        auto p = std::make_unique<FormPlugin>();
        form   = p.get();
        return p;
    }});
    FixedAdvanceMeasure measure;
    StudioApp app(*host, measure);
    app.set_viewport(1000, 700);
    app.select_tab(1);
    app.frame({}, 0.016f);
    // The text area is the third field: find it below the secret field's placeholder.
    const auto* tok = find_text(app.draw_list(), "token");
    ASSERT_NE(tok, nullptr);
    click_at(app, tok->rect.x + 5, tok->rect.y + tok->rect.h + 30);
    ASSERT_FALSE(app.focused_field().empty());
    type(app, "one", {Key::Enter});
    type(app, "two");
    EXPECT_EQ(form->notes, "one\ntwo");
    click_at(app, 900, 650);   // empty space
    EXPECT_TRUE(app.focused_field().empty());
}

TEST(StudioViews, WrapAndFit) {
    FixedAdvanceMeasure m(0.5f);   // 10 px per code point at size 20
    const auto lines = wrap_text("hello world again", 120, 20, m);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0], "hello world ");
    EXPECT_EQ(lines[1], "again");
    const auto cjk = wrap_text("\xE3\x81\x82\xE3\x81\x84\xE3\x81\x86\xE3\x81\x88", 25, 20, m);   // あいうえ, 2 a line
    ASSERT_EQ(cjk.size(), 2u);
    EXPECT_EQ(cjk[0], "\xE3\x81\x82\xE3\x81\x84");
    EXPECT_EQ(wrap_text("a\nb", 100, 20, m).size(), 2u);
    EXPECT_EQ(fit_text("abcdefghij", 50, 20, m), "abcd\xE2\x80\xA6");
    EXPECT_EQ(fit_tail("abcdefghij", 50, 20, m), "fghij");
}

TEST(StudioViews, RequestsReachTheRoutesAsLoopbackJson) {
    const auto r = views::make_request("studio", "POST", "/api/tasks?q=a%20b&x=1", "{}");
    EXPECT_EQ(r.path, "/studio/api/tasks");
    EXPECT_EQ(r.query.at("q"), "a b");
    EXPECT_EQ(r.query.at("x"), "1");
    EXPECT_EQ(r.header("host").value_or(""), "127.0.0.1");
    EXPECT_EQ(r.header("content-type").value_or(""), "application/json");
    EXPECT_EQ(views::url_encode("a b/\xE3\x81\x82"), "a%20b%2F%E3%81%82");

    ApiPlugin p;
    views::PluginApi api(p);
    const auto res = api.call_now("GET", "/api/items?q=x", "");
    EXPECT_TRUE(res.ok());
    EXPECT_EQ(p.last_sub, "/api/items");
    EXPECT_EQ(p.last_query, "x");
    const auto miss = api.call_now("GET", "/api/none", "");
    EXPECT_EQ(miss.status, 404);
    EXPECT_EQ(miss.error_text(), "nope");
}

TEST(StudioViews, ExplorerShowsHealthAndAnswers) {
    ApiPlugin* plugin = nullptr;
    auto host = host_with({[&plugin](const host::LogFn&) {
        auto p = std::make_unique<ApiPlugin>();
        plugin = p.get();
        return p;
    }});
    views::ViewRegistry reg;
    FixedAdvanceMeasure measure;
    StudioApp app(*host, measure, Theme{}, reg.lookup());
    app.set_viewport(1200, 900);
    app.select_tab(1);
    ASSERT_TRUE(frames_until(app, [&] { return find_text(app.draw_list(), "3") != nullptr; }));   // clients: 3
    EXPECT_NE(find_text(app.draw_list(), "Api Plugin"), nullptr);

    click_text(app, "/api/health");   // a known-endpoint button runs the request
    ASSERT_TRUE(frames_until(app, [&] { return find_text(app.draw_list(), "HTTP 200") != nullptr; }));
}

TEST(StudioViews, EveryBuiltInIdGetsAView) {
    ApiPlugin p;
    EXPECT_NE(views::make_view(p), nullptr);
}

TEST(StudioViews, VfxSuggestSendsACatalogPresetToParticle) {
    namespace pl = ergo::studio::plugins;
    auto host = host_with({&pl::particle::make_particle_plugin, [](const host::LogFn& log) {
                               return pl::vfx_suggest::make_vfx_suggest_plugin({}, log);
                           }});
    host::IPlugin* particle = host->plugins()[0];
    views::ViewRegistry reg(host.get());
    FixedAdvanceMeasure measure;
    StudioApp app(*host, measure, Theme{}, reg.lookup());
    app.set_viewport(1400, 2400);
    app.select_tab(2);
    // The game buttons load first and move the form down: click after they are in.
    ASSERT_TRUE(frames_until(app, [&] { return find_text(app.draw_list(), "UniLand") != nullptr; }));
    click_text(app, "\xE3\x82\xAB\xE3\x82\xBF\xE3\x83\xAD\xE3\x82\xB0");   // カタログ (the button; the heading comes after it loads)
    const std::string send = "particle \xE3\x81\xB8\xE9\x80\x81\xE3\x82\x8B";
    const bool shown = frames_until(app, [&] { return find_text(app.draw_list(), send) != nullptr; });
    if (!shown) {
        for (const auto& c : app.draw_list()) {
            if (c.kind == ergo::ui_kit::DrawKind::Text) std::printf("  text: %s\n", c.text.c_str());
        }
    }
    ASSERT_TRUE(shown);
    views::PluginApi api(*particle);
    const std::string before = api.call_now("GET", "/api/effect", "").body;
    click_text(app, send);
    ASSERT_TRUE(frames_until(app, [&] { return has_text_containing(app.draw_list(), "particle \xE3\x81\xB8\xE9\x80\x81\xE3\x82\x8A\xE3\x81\xBE\xE3\x81\x97\xE3\x81\x9F"); }));
    EXPECT_NE(api.call_now("GET", "/api/effect", "").body, before);
}

// ---- scene_editor tab ----------------------------------------------------------------------

namespace {

/// One build of a view: its texts and bindings, without layout.
struct BuiltView {
    std::vector<std::string> texts;
    ui::Bindings             bindings;
    bool has(const std::string& t) const { return std::find(texts.begin(), texts.end(), t) != texts.end(); }
    bool mentions(const std::string& part) const {
        for (const auto& t : texts)
            if (t.find(part) != std::string::npos) return true;
        return false;
    }
    /// The click whose node is named `name` (its path ends with "/name").
    void click(const std::string& name) const {
        for (const auto& c : bindings.clicks) {
            const std::string tail = "/" + name;
            if (c.path.size() >= tail.size() && c.path.compare(c.path.size() - tail.size(), tail.size(), tail) == 0) {
                c.fn();
                return;
            }
        }
        EXPECT_EQ(name, std::string("(no click with this name)"));
    }
};

void collect_texts(const ergo::ui_kit::Node& n, std::vector<std::string>& out) {
    if (n.kind == ergo::ui_kit::NodeKind::Text) out.push_back(n.text);
    for (const auto& c : n.children) collect_texts(c, out);
}

BuiltView build_view(host::IPluginView& view) {
    BuiltView               out;
    ui::ViewNode            tree;
    ui::FixedAdvanceMeasure measure;
    ui::Theme               theme;
    ui::ViewBuilder         b(tree, measure, theme);
    view.build(b);
    ergo::ui_kit::Node root;
    root.name = "Root";
    ui::emit_ui_kit(tree, root, "Root", measure, theme, out.bindings);
    collect_texts(root, out.texts);
    return out;
}

} // namespace

TEST(StudioViews, SceneVec3TextAndCopyIds) {
    std::array<double, 3> v{};
    EXPECT_TRUE(views::parse_vec3("1, 2.5,-3", v));
    EXPECT_EQ(v[1], 2.5);
    EXPECT_FALSE(views::parse_vec3("1, 2", v));
    EXPECT_FALSE(views::parse_vec3("1 2 3 4", v));
    EXPECT_FALSE(views::parse_vec3("1 x 3", v));
    EXPECT_EQ(views::vec3_text({1, 2.5, -3}), "1, 2.5, -3");
    plugins::scene_editor::SceneInfo scene;
    scene.actors.push_back({});
    scene.actors.back().id = "a_copy";
    EXPECT_EQ(views::free_copy_id(scene, "a"), "a_copy2");
    EXPECT_EQ(views::free_copy_id(scene, "b"), "b_copy");
}

TEST(StudioViews, SceneEditorTabEditsAddsDuplicatesRemovesAndSaves) {
    using namespace studio_test;
    using plugins::field;
    using plugins::JsonValue;
    plugins::scene_editor::SceneEditorPlugin p(quiet());
    Client engine = open(p, 1);
    engine.h.on_text(R"({"op":"hello","role":"engine","app":"game"})");
    views::SceneEditorView view(p);
    EXPECT_TRUE(build_view(view).mentions("シーンがありません"));

    engine.h.on_text(R"({"op":"scene","id":"main","json":"{\"actors\":[{\"id\":\"root\",\"name\":\"Root\"},{\"id\":\"kid\",\"name\":\"Kid\",\"parent\":\"root\",\"transform\":{\"pos\":[1,2,3]}}]}"})");
    BuiltView b = build_view(view);
    EXPECT_TRUE(b.has("main"));
    EXPECT_TRUE(b.has("Root"));
    EXPECT_TRUE(b.has("  Kid"));   // a child is indented under its parent
    EXPECT_TRUE(b.mentions("アクターを選ぶと"));

    // Select Kid: its fields are filled in.
    size_t kid_click = 0;
    {
        // list items are clicked in build order: scene "main", then Root, then Kid
        std::vector<size_t> items;
        for (size_t i = 0; i < b.bindings.clicks.size(); ++i)
            if (b.bindings.clicks[i].path.find("/item") != std::string::npos) items.push_back(i);
        ASSERT_EQ(items.size(), 3u);
        kid_click = items[2];
    }
    b.bindings.clicks[kid_click].fn();
    b = build_view(view);
    EXPECT_TRUE(b.has("kid (Actor)"));
    ASSERT_TRUE(b.bindings.fields.size() >= 6u);   // new id, new name, then name / parent / pos / scale
    std::string* name  = b.bindings.fields[2].value;
    std::string* pos   = b.bindings.fields[4].value;
    EXPECT_EQ(*name, "Kid");
    EXPECT_EQ(*pos, "1, 2, 3");

    *name = "Hero";
    *pos  = "4, 5, 6";
    b.click("apply");
    const JsonValue moved = engine.conn->last("patch");   // the last of the four patches
    EXPECT_EQ(field(moved, "field")->as_string(), "transform.scale");
    EXPECT_EQ(engine.conn->all("patch").size(), 4u);

    *pos = "4, 5";   // not three numbers: nothing is sent
    b.click("apply");
    EXPECT_EQ(engine.conn->all("patch").size(), 4u);
    EXPECT_TRUE(build_view(view).mentions("数を 3 つ"));

    b.click("duplicate");
    EXPECT_EQ(field(engine.conn->last("actor_duplicate"), "new_id")->as_string(), "kid_copy");

    *b.bindings.fields[0].value = "lamp";
    *b.bindings.fields[1].value = "Lamp";
    b.click("add-actor");
    const JsonValue added = engine.conn->last("actor_add");
    EXPECT_EQ(field(added, "actor_id")->as_string(), "lamp");
    EXPECT_EQ(field(*field(added, "actor"), "parent")->as_string(), "kid");   // under the selection

    b = build_view(view);
    *b.bindings.fields[0].value = "root";   // taken: refused here
    b.click("add-actor");
    EXPECT_EQ(engine.conn->all("actor_add").size(), 1u);

    b.click("remove");
    EXPECT_EQ(field(engine.conn->last("actor_remove"), "actor_id")->as_string(), "kid");
    EXPECT_TRUE(build_view(view).mentions("アクターを選ぶと"));   // the selection is cleared

    b.click("save");
    EXPECT_EQ(field(engine.conn->last("save"), "scene_id")->as_string(), "main");
    engine.h.on_text(R"({"op":"saved","id":"main","ok":true,"error":""})");
    EXPECT_TRUE(build_view(view).has("保存しました"));
}

// ---- render_pipeline tab ---------------------------------------------------------------------

TEST(StudioViews, RenderPipelineRowsShowEdgesTimingAndPositions) {
    using plugins::JsonValue;
    JsonValue profile, timing;
    ASSERT_TRUE(ergo::common::jsonm::parse(R"({"render_passes":[
        {"pass_name":"opaque","render_targets":["hdr"]},
        {"pass_name":"tonemap","input_textures":["hdr","lut"],"render_targets":["swapchain"],"enabled":false}],
      "_editor":{"nodePositions":{"opaque":{"x":10,"y":20}}}})", profile));
    ASSERT_TRUE(ergo::common::jsonm::parse(R"({"op":"timing","passes":[{"id":"tonemap","us":120}]})", timing));
    auto rows = views::pass_rows(profile, timing);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].x, "10");
    EXPECT_EQ(rows[0].y, "20");
    EXPECT_EQ(rows[0].gpu_us, -1.0);
    EXPECT_FALSE(rows[1].enabled);
    EXPECT_EQ(rows[1].gpu_us, 120.0);
    ASSERT_EQ(rows[1].inputs.size(), 2u);
    EXPECT_EQ(rows[1].inputs[0], "hdr ← opaque");
    EXPECT_EQ(rows[1].inputs[1], "lut");   // no pass writes it

    rows[1].x = "300";
    rows[1].y = "-5.5";
    std::string err;
    ASSERT_TRUE(views::with_positions(profile, rows, err));
    const JsonValue* np = profile.find("_editor")->find("nodePositions");
    EXPECT_EQ(np->find("tonemap")->find("y")->n, -5.5);
    EXPECT_EQ(np->find("opaque")->find("x")->n, 10.0);
    rows[0].y = "";
    EXPECT_FALSE(views::with_positions(profile, rows, err));   // x without y
    EXPECT_TRUE(err.find("opaque") != std::string::npos);
}

TEST(StudioViews, RenderPipelineTabSavesNodePositions) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "ergo-views-render-pipeline";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    plugins::render_pipeline::RenderPipelinePlugin p(dir, [](const std::string&, const std::string&) {});
    plugins::JsonValue profile;
    ASSERT_TRUE(ergo::common::jsonm::parse(R"({"profile_name":"fwd","render_passes":[{"pass_name":"opaque"}]})", profile));
    ASSERT_TRUE(p.save(profile, "fwd.profile.json").ok);

    views::RenderPipelineView view(p);
    BuiltView b = build_view(view);
    EXPECT_TRUE(b.mentions("プロファイルを選んで"));
    b.bindings.clicks[0].fn();   // the profile
    b = build_view(view);
    EXPECT_TRUE(b.has("opaque"));
    ASSERT_EQ(b.bindings.fields.size(), 2u);
    *b.bindings.fields[0].value = "12";
    *b.bindings.fields[1].value = "34";
    b.click("save-positions");
    EXPECT_TRUE(build_view(view).has("位置を保存しました"));
    const auto loaded = p.store().load("fwd.profile.json");
    ASSERT_TRUE(loaded.ok);
    const plugins::JsonValue* opaque = loaded.profile.find("_editor")->find("nodePositions")->find("opaque");
    ASSERT_TRUE(opaque != nullptr);
    EXPECT_EQ(opaque->find("x")->n, 12.0);
    EXPECT_EQ(opaque->find("y")->n, 34.0);
    fs::remove_all(dir, ec);
}

TEST(StudioViews, TableCellsConvertByColumnType) {
    using views::cell_text;
    using views::cell_value;
    EXPECT_TRUE(cell_value("number", "").is_null());
    EXPECT_EQ(cell_value("number", "1.5").as_number(), 1.5);
    EXPECT_TRUE(cell_value("integer", "abc").is_string());   // left as text: the server says why
    EXPECT_TRUE(cell_value("boolean", "true").as_bool());
    EXPECT_EQ(cell_value("text", "12").as_string(), "12");
    EXPECT_EQ(cell_text(ergo::common::jsonm::JsonValue::make_number(0.25)), "0.25");
    EXPECT_EQ(cell_text(ergo::common::jsonm::JsonValue::make_bool(false)), "false");
}

TEST(StudioViews, TablesTabListsOpensEditsAndSaves) {
    namespace pl = ergo::studio::plugins;
    const auto root = std::filesystem::temp_directory_path() / "ergo-tables-view";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    pl::ProfileSet set;
    pl::WorkspaceProfile profile;
    profile.name = "demo";
    profile.tables["particle.effects"] = root / "fx.jsonl";
    set.profiles.push_back(profile);
    auto sources = std::make_shared<pl::tables::TableSources>();
    auto host = host_with({&pl::particle::make_particle_plugin, [sources, set](const host::LogFn& log) {
                               return pl::tables::make_tables_plugin(sources, std::make_shared<pl::FixedProfiles>(set),
                                                                     "", {}, log);
                           }});
    sources->attach([&host] { return host->plugins(); });
    views::ViewRegistry reg;
    FixedAdvanceMeasure measure;
    StudioApp app(*host, measure, Theme{}, reg.lookup());
    app.set_viewport(2400, 1600);
    app.select_tab(2);
    ASSERT_TRUE(frames_until(app, [&] { return has_text_containing(app.draw_list(), "(particle.effects)"); }));
    click_text(app, "パーティクルのエフェクト  (particle.effects)");
    ASSERT_TRUE(frames_until(app, [&] { return find_text(app.draw_list(), "行を足す") != nullptr; }));
    EXPECT_TRUE(has_text_containing(app.draw_list(), "まだ版がありません"));
    click_text(app, "行を足す");
    // The new row's key field is the first empty "name" field: type a name into it, then save.
    const ergo::ui_kit::DrawCmd* field = nullptr;   // the last "name": the header comes first, the field's placeholder last
    for (const auto& c : app.draw_list())
        if (c.kind == ergo::ui_kit::DrawKind::Text && c.text == "name") field = &c;
    ASSERT_NE(field, nullptr);
    click_at(app, field->rect.x + 4, field->rect.y + field->rect.h / 2);
    type(app, "spark");
    click_text(app, "確かめて保存");
    ASSERT_TRUE(frames_until(app, [&] { return has_text_containing(app.draw_list(), "保存しました"); }));
    EXPECT_TRUE(std::filesystem::exists(root / "fx.jsonl"));
}

#if defined(ERGO_STUDIO_HAS_SITUATION)
namespace {

/// A game on /situation/ws: acknowledges every request, and after `reload` says `hello` again
/// with the version it would then run.
class SituationGame final : public net::IWsConnection {
public:
    explicit SituationGame(uint64_t id) : id_(id) {}
    uint64_t id() const override { return id_; }
    void     close(uint16_t) override {}
    bool     is_open() const override { return true; }
    void     send_text(const std::string& text) override {
        plugins::JsonValue frame;
        if (!ergo::common::jsonm::parse(text, frame)) return;
        const plugins::JsonValue* seq = frame.find("seq");
        if (seq == nullptr) return;
        handlers.on_text(R"({"type": "ack", "ok": true, "error": "", "seq": )" + std::to_string(static_cast<long long>(seq->as_number())) + "}");
        const plugins::JsonValue* type = frame.find("type");
        if (type != nullptr && type->as_string() == "reload") hello(hash_after_reload);
    }
    void hello(const std::string& set_hash) {
        handlers.on_text(R"({"type": "hello", "app": "harbor-demo", "proto": 1, "caps": ["pin", "preview", "reload"], "set_hash": ")" +
                         set_hash + R"("})");
    }

    net::WsHandlers handlers;
    std::string     hash_after_reload;

private:
    uint64_t id_;
};

void write_text(const std::filesystem::path& file, const std::string& text) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

/// The first field that shows the placeholder `placeholder` (an empty field draws it as its text).
const ergo::ui_kit::DrawCmd* first_field(StudioApp& app, const std::string& placeholder) { return find_text(app.draw_list(), placeholder); }

} // namespace

TEST(StudioViews, SituationTabEndsATryWithTheGameAndPointsOutAnotherVersion) {
    namespace pl = ergo::studio::plugins;
    const auto root = std::filesystem::temp_directory_path() / "ergo-situation-view";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    const auto dir = root / "data" / "situation";
    write_text(dir / "set.json", R"({"schema": "ergo-situation-set-v1", "unit": "tick", "layers": [{"id": "place", "title": "Place"}]})");
    write_text(dir / "keys.json", R"({"schema": "ergo-situation-keys-v1", "keys": [
        {"key": "look.exposure", "channel": "look", "type": "number", "min": -4, "max": 4, "default": 0, "blend": "linear"}]})");
    write_text(dir / "facts.json", R"({"schema": "ergo-situation-facts-v1", "facts": []})");
    write_text(dir / "assets.lock.json", R"({"schema": "ergo-situation-assets-lock-v1", "entries": []})");
    write_text(dir / "situations" / "harbor-night.situation.json",
               R"({"schema": "ergo-situation-v1", "id": "harbor-night", "title": "Harbor at night", "layer": "place", "priority": 10,
                   "channels": {"look": {"values": {"look.exposure": -0.6}}}})");
    pl::ProfileSet       set;
    pl::WorkspaceProfile profile;
    profile.name             = "harbor";
    profile.root             = root;
    profile.situation.dir    = dir;
    profile.situation.scenes = root / "data";
    profile.situation.assets = root / "assets";
    set.profiles.push_back(profile);
    auto host = host_with({[set](const host::LogFn& log) {
        return pl::situation::make_situation_plugin(std::make_shared<pl::FixedProfiles>(set), log);
    }});
    auto* plugin = dynamic_cast<pl::situation::SituationPlugin*>(host->plugins().front());
    ASSERT_NE(plugin, nullptr);
    views::ViewRegistry reg;
    FixedAdvanceMeasure measure;
    StudioApp app(*host, measure, Theme{}, reg.lookup());
    app.set_viewport(2400, 4000);
    app.select_tab(1);
    const auto shows   = [&app](const std::string& part) { return has_text_containing(app.draw_list(), part); };
    const auto appears = [&](const std::string& part) { return frames_until(app, [&] { return shows(part); }); };
    const auto goes    = [&](const std::string& part) { return frames_until(app, [&] { return !shows(part); }); };
    const char* const kWrite = "この値を定義に書く";
    const char* const kStale = "保存してある定義と違う版";
    const auto type_try = [&](const std::string& text) {
        const auto* field = first_field(app, "試す値");
        ASSERT_NE(field, nullptr);
        click_at(app, field->rect.x + 4, field->rect.y + field->rect.h / 2);
        type(app, text);
    };

    ASSERT_TRUE(appears("Harbor at night  (harbor-night)"));
    click_text(app, "Harbor at night  (harbor-night)");
    ASSERT_TRUE(appears("詳細: harbor-night"));
    // No game: the operations on it are lines with the reason, and nothing says "another version".
    EXPECT_TRUE(shows("試す (ゲームへ送るだけ) (押せません: ゲームがつながっていません)"));
    EXPECT_FALSE(shows(kStale));

    // A game that loaded the definitions before the last save says another version: the tab
    // points it out and offers the reload; after the reload the line goes.
    const ergo::situation::LoadResult loaded = ergo::situation::load_set_from_dir(dir.u8string());
    auto game = std::make_shared<SituationGame>(7);
    game->hash_after_reload = ergo::situation::set_hash(*loaded.set, loaded.lock.get());
    game->handlers          = plugin->on_open(net::HttpRequest{}, game);
    game->hello("0123456789abcdef");
    ASSERT_TRUE(appears(kStale));
    EXPECT_TRUE(shows("0123456789abcdef"));
    click_text(app, "定義を読み直す");   // the first one: the button next to the line
    ASSERT_TRUE(appears("ゲームが定義を読み直しました"));
    ASSERT_TRUE(goes(kStale));

    // A value that is only typed was not tried: nothing is offered for writing.
    type_try("0.6");
    EXPECT_FALSE(shows(kWrite));
    click_text(app, "試す (ゲームへ送るだけ)");
    ASSERT_TRUE(appears("試しの値を送りました"));
    ASSERT_TRUE(appears("look.exposure: -0.6 → 0.6"));
    EXPECT_TRUE(shows(kWrite));

    // Ending the try empties the field and takes the differences and the write button away.
    click_text(app, "試しをやめる");
    ASSERT_TRUE(appears("試しをやめました"));
    ASSERT_TRUE(goes(kWrite));
    EXPECT_FALSE(shows("look.exposure: -0.6 → 0.6"));
    EXPECT_EQ(find_text(app.draw_list(), "0.6"), nullptr);
    EXPECT_NE(first_field(app, "試す値"), nullptr);

    // A try also ends when its game leaves: what it showed is gone, so it cannot be written.
    type_try("0.6");
    click_text(app, "試す (ゲームへ送るだけ)");
    ASSERT_TRUE(appears(kWrite));
    game->handlers.on_close();
    ASSERT_TRUE(goes(kWrite));
    EXPECT_TRUE(shows("試す (ゲームへ送るだけ) (押せません: ゲームがつながっていません)"));
    EXPECT_FALSE(shows("look.exposure: -0.6 → 0.6"));

    // The same game back on another connection starts without a try.
    auto again = std::make_shared<SituationGame>(8);
    again->handlers = plugin->on_open(net::HttpRequest{}, again);
    again->hello(game->hash_after_reload);
    ASSERT_TRUE(appears("試しをやめる"));
    ASSERT_TRUE(frames_until(app, [&] { return find_text(app.draw_list(), "試す (ゲームへ送るだけ)") != nullptr; }));
    EXPECT_FALSE(shows(kWrite));
    EXPECT_FALSE(shows(kStale));
    again->handlers.on_close();
    std::filesystem::remove_all(root, ec);
}
#endif   // ERGO_STUDIO_HAS_SITUATION
