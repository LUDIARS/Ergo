// ergo_live_review_ui_kit: boundaries (innermost first) and layout overrides keyed by (scene, target id).
#include "ergo/live_review/ui_kit_provider.h"

#include <gtest/gtest.h>

#include <string>

#include "ergo/ui_kit/ui_kit.h"

using namespace ergo::live_review;
namespace uk = ergo::ui_kit;

namespace {

const char* kDoc = R"({
  "root": {
    "name": "Root", "kind": "frame", "w": 1280, "h": 720,
    "children": [
      { "name": "hud", "kind": "frame", "x": 40, "y": 30, "w": 400, "h": 120,
        "children": [
          { "name": "hp_bar", "kind": "shape", "x": 10, "y": 5, "w": 200, "h": 20 },
          { "name": "title", "kind": "text", "x": 10, "y": 40, "w": 200, "h": 30, "text": "HP" }
        ] },
      { "name": "menu", "kind": "frame", "x": 900, "y": 600, "w": 300, "h": 100, "visible": false }
    ]
  }
})";

uk::UIContext make_context() {
    uk::Document doc;
    const bool parsed = uk::parse_document(kDoc, doc);
    if (!parsed) doc.root.name = "unparsed";  // the tests then find no node and fail
    uk::UIContext ctx;
    ctx.set_document(doc);
    ctx.set_viewport(1280, 720);
    ctx.update(0.0f);
    return ctx;
}

} // namespace

TEST(UiKitBoundaries, InnermostFirstWithoutTheRoot) {
    uk::UIContext   ctx = make_context();
    UiKitBoundaries provider(ctx);
    const auto hits = provider.hit(PointPx{60.0f, 40.0f});
    ASSERT_EQ(hits.size(), 2u);
    EXPECT_EQ(hits[0].id, "hud/hp_bar");
    EXPECT_EQ(hits[0].path, "hud/hp_bar");
    EXPECT_EQ(hits[0].kind, "ui");
    EXPECT_EQ(hits[1].id, "hud");
    EXPECT_FLOAT_EQ(hits[0].rect.x, 50.0f);
    EXPECT_FLOAT_EQ(hits[0].rect.y, 35.0f);
    ASSERT_TRUE(hits[0].host_rect.has_value());
    EXPECT_EQ(hits[0].host_rect->unit, "px");
    EXPECT_DOUBLE_EQ(hits[0].host_rect->w, 200.0);
    EXPECT_EQ(hits[0].attrs_json, "{}");
    // Outside every node but the root: nothing.
    EXPECT_TRUE(provider.hit(PointPx{1000.0f, 300.0f}).empty());
    // Hidden nodes are not boundaries.
    EXPECT_TRUE(provider.hit(PointPx{950.0f, 650.0f}).empty());
}

TEST(UiKitBoundaries, TextLabelScaleAndPfId) {
    uk::UIContext ctx = make_context();
    UiKitOptions  options;
    options.scale                 = 2.0f;  // ui_kit px = 2 × viewport px
    options.pf_ids["hud/title"]   = "el_\"01\"";
    UiKitBoundaries provider(ctx, options);
    const auto hits = provider.hit(PointPx{30.0f, 40.0f});  // ui px (60, 80): inside title (50..250, 70..100)
    ASSERT_FALSE(hits.empty());
    EXPECT_EQ(hits[0].id, "hud/title");
    EXPECT_EQ(hits[0].label, "HP");
    EXPECT_FLOAT_EQ(hits[0].rect.x, 25.0f);
    EXPECT_FLOAT_EQ(hits[0].rect.w, 100.0f);
    EXPECT_DOUBLE_EQ(hits[0].host_rect->x, 50.0);
    EXPECT_EQ(hits[0].attrs_json, "{\"pfId\":\"el_\\\"01\\\"\"}");
}

TEST(UiKitLayoutEditor, ApplyOverridesTheNodeAndReturnsHostRect) {
    uk::UIContext     ctx = make_context();
    UiKitLayoutEditor editor(ctx);
    UiKitBoundaries   bounds(ctx);
    const auto target = bounds.hit(PointPx{60.0f, 40.0f}).front();
    EXPECT_TRUE(editor.editable(target));

    const auto host = editor.apply("hud/hp_bar", RectPx{12.0f, 6.0f, 461.0f, 32.0f});
    ASSERT_TRUE(host.has_value());
    EXPECT_EQ(host->unit, "px");
    EXPECT_DOUBLE_EQ(host->x, 12.0);
    EXPECT_DOUBLE_EQ(host->h, 32.0);
    ctx.update(0.0f);
    const auto* bar = ctx.find("Root/hud/hp_bar");
    EXPECT_FLOAT_EQ(bar->resolved_rect.x, 12.0f);
    EXPECT_FLOAT_EQ(bar->resolved_rect.w, 461.0f);
    EXPECT_EQ(editor.override_count(), 1u);

    editor.revert("hud/hp_bar");
    ctx.update(0.0f);
    EXPECT_FLOAT_EQ(ctx.find("Root/hud/hp_bar")->resolved_rect.x, 50.0f);
    EXPECT_EQ(editor.override_count(), 0u);
}

TEST(UiKitLayoutEditor, RefusesUnknownTargetsAndEmptyRects) {
    uk::UIContext     ctx = make_context();
    UiKitLayoutEditor editor(ctx);
    EXPECT_FALSE(editor.apply("hud/nope", RectPx{0, 0, 10, 10}).has_value());
    EXPECT_FALSE(editor.apply("hud/hp_bar", RectPx{0, 0, 0, 10}).has_value());
    Boundary other;
    other.kind = "actor";
    other.id   = "hud/hp_bar";
    EXPECT_FALSE(editor.editable(other));
    Boundary missing;
    missing.kind = "ui";
    missing.id   = "nope";
    EXPECT_FALSE(editor.editable(missing));
    EXPECT_EQ(ctx.rect_override_count(), 0u);
}

TEST(UiKitLayoutEditor, AnOverrideDoesNotReachTheSameIdInAnotherScene) {
    uk::UIContext     ctx = make_context();
    UiKitLayoutEditor editor(ctx);
    SceneRef          a;
    a.layout_id = "scene_a";
    SceneRef b;
    b.layout_id = "scene_b";

    editor.set_scene(a);
    ASSERT_TRUE(editor.apply("hud/hp_bar", RectPx{300.0f, 300.0f, 100.0f, 20.0f}).has_value());
    ctx.update(0.0f);
    EXPECT_FLOAT_EQ(ctx.find("Root/hud/hp_bar")->resolved_rect.x, 300.0f);

    editor.set_scene(b);  // the same id in scene b keeps its own place
    ctx.update(0.0f);
    EXPECT_FLOAT_EQ(ctx.find("Root/hud/hp_bar")->resolved_rect.x, 50.0f);
    editor.revert("hud/hp_bar");  // nothing of scene b to drop; scene a's stays
    EXPECT_EQ(editor.override_count(), 1u);

    editor.set_scene(a);  // back in scene a: the override shows again
    ctx.update(0.0f);
    EXPECT_FLOAT_EQ(ctx.find("Root/hud/hp_bar")->resolved_rect.x, 300.0f);
}

TEST(UiKitLayoutEditor, BoundariesFollowTheOverride) {
    uk::UIContext     ctx = make_context();
    UiKitLayoutEditor editor(ctx);
    UiKitBoundaries   bounds(ctx);
    ASSERT_TRUE(editor.apply("hud", RectPx{600.0f, 300.0f, 400.0f, 120.0f}).has_value());
    ctx.update(0.0f);
    const auto hits = bounds.hit(PointPx{615.0f, 310.0f});
    ASSERT_EQ(hits.size(), 2u);
    EXPECT_EQ(hits[0].id, "hud/hp_bar");
    EXPECT_EQ(hits[1].id, "hud");
}
