// ergo_ui_kit rectangle overrides (spec/module/ui_kit.md "矩形の上書き", live review §17.2).
#include "ergo/ui_kit/ui_kit.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace ergo::ui_kit;

namespace {

// Root (constraints) > HUD (constraints, at 40,30) > Bar (at 10,5) and Label (vertical auto-layout list).
const char* kDoc = R"({
  "root": {
    "name": "Root", "kind": "frame", "w": 1280, "h": 720,
    "children": [
      { "name": "HUD", "kind": "frame", "x": 40, "y": 30, "w": 400, "h": 120,
        "style": { "fill": [0,0,0,0.5] },
        "children": [
          { "name": "Bar", "kind": "shape", "x": 10, "y": 5, "w": 200, "h": 20,
            "style": { "fill": [1,0,0,1] } }
        ] },
      { "name": "List", "kind": "frame", "x": 600, "y": 100, "w": 300, "h": 200,
        "layout": { "mode": "vertical", "gap": 4, "pad": [8,8,8,8] },
        "style": { "fill": [0,0,1,1] },
        "children": [
          { "name": "A", "kind": "shape", "w": 100, "h": 30, "style": { "fill": [0,1,0,1] } },
          { "name": "B", "kind": "shape", "w": 100, "h": 30, "style": { "fill": [0,1,1,1] } }
        ] }
    ]
  }
})";

UIContext make_context() {
    Document doc;
    const bool parsed = parse_document(kDoc, doc);
    if (!parsed) doc.root.name = "unparsed";  // the tests then find no node and fail
    UIContext ctx;
    ctx.set_document(doc);
    ctx.set_viewport(1280, 720);
    return ctx;
}

bool same_rect(const Rect& a, const Rect& b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

bool same_draw_list(const std::vector<DrawCmd>& a, const std::vector<DrawCmd>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].kind != b[i].kind || !same_rect(a[i].rect, b[i].rect)) return false;
    }
    return true;
}

} // namespace

TEST(UiKitRectOverride, WithoutOverridesTheResultIsUnchanged) {
    UIContext plain = make_context();
    plain.update(0.0f);
    UIContext touched = make_context();
    touched.set_rect_override("Root/HUD", Rect{1, 2, 3, 4});
    touched.clear_rect_override("Root/HUD");
    EXPECT_EQ(touched.rect_override_count(), 0u);
    touched.update(0.0f);
    EXPECT_TRUE(same_draw_list(plain.draw_list(), touched.draw_list()));
    EXPECT_TRUE(same_rect(plain.find("Root/HUD/Bar")->resolved_rect, touched.find("Root/HUD/Bar")->resolved_rect));
}

TEST(UiKitRectOverride, OverrideMovesTheNodeAndItsSubtree) {
    UIContext ctx = make_context();
    ctx.update(0.0f);
    EXPECT_TRUE(same_rect(ctx.find("Root/HUD")->resolved_rect, Rect{40, 30, 400, 120}));
    EXPECT_TRUE(same_rect(ctx.find("Root/HUD/Bar")->resolved_rect, Rect{50, 35, 200, 20}));

    ctx.set_rect_override("Root/HUD", Rect{100, 200, 300, 50});
    ctx.update(0.0f);
    EXPECT_TRUE(same_rect(ctx.find("Root/HUD")->resolved_rect, Rect{100, 200, 300, 50}));
    EXPECT_TRUE(same_rect(ctx.find("Root/HUD/Bar")->resolved_rect, Rect{110, 205, 200, 20}));
    EXPECT_EQ(ctx.find("Root/HUD/Bar")->resolved_path, "Root/HUD/Bar");
    // The draw list follows: the HUD fill is drawn at the override.
    bool found = false;
    for (const auto& d : ctx.draw_list()) {
        if (d.kind == DrawKind::Rect && same_rect(d.rect, Rect{100, 200, 300, 50})) found = true;
    }
    EXPECT_TRUE(found);
    // The document's declared values are untouched (in-process only).
    EXPECT_EQ(ctx.find("Root/HUD")->position.x, 40.0f);
}

TEST(UiKitRectOverride, AutoLayoutChildrenAreLaidOutInTheNewFrame) {
    UIContext ctx = make_context();
    ctx.set_rect_override("Root/List", Rect{10, 10, 300, 200});
    ctx.update(0.0f);
    EXPECT_TRUE(same_rect(ctx.find("Root/List/A")->resolved_rect, Rect{18, 18, 100, 30}));
    EXPECT_TRUE(same_rect(ctx.find("Root/List/B")->resolved_rect, Rect{18, 52, 100, 30}));
}

TEST(UiKitRectOverride, AncestorsGoFirstWhateverTheSettingOrder) {
    UIContext ctx = make_context();
    ctx.set_rect_override("Root/HUD/Bar", Rect{5, 6, 7, 8});       // the child first
    ctx.set_rect_override("Root/HUD", Rect{100, 200, 300, 50});    // then its parent
    ctx.update(0.0f);
    EXPECT_TRUE(same_rect(ctx.find("Root/HUD")->resolved_rect, Rect{100, 200, 300, 50}));
    EXPECT_TRUE(same_rect(ctx.find("Root/HUD/Bar")->resolved_rect, Rect{5, 6, 7, 8}));
}

TEST(UiKitRectOverride, TheSamePathKeepsTheLastValue) {
    UIContext ctx = make_context();
    ctx.set_rect_override("Root/HUD", Rect{1, 1, 10, 10});
    ctx.set_rect_override("Root/HUD", Rect{2, 2, 20, 20});
    EXPECT_EQ(ctx.rect_override_count(), 1u);
    ctx.update(0.0f);
    EXPECT_TRUE(same_rect(ctx.find("Root/HUD")->resolved_rect, Rect{2, 2, 20, 20}));
}

TEST(UiKitRectOverride, ClearingRestoresTheLayout) {
    UIContext ctx = make_context();
    ctx.set_rect_override("Root/HUD", Rect{100, 200, 300, 50});
    ctx.set_rect_override("Root/List", Rect{0, 0, 300, 200});
    ctx.update(0.0f);
    ctx.clear_rect_override("Root/HUD");
    ctx.update(0.0f);
    EXPECT_TRUE(same_rect(ctx.find("Root/HUD")->resolved_rect, Rect{40, 30, 400, 120}));
    EXPECT_TRUE(same_rect(ctx.find("Root/List")->resolved_rect, Rect{0, 0, 300, 200}));
    ctx.clear_rect_overrides();
    EXPECT_EQ(ctx.rect_override_count(), 0u);
    ctx.update(0.0f);
    EXPECT_TRUE(same_rect(ctx.find("Root/List")->resolved_rect, Rect{600, 100, 300, 200}));
}

TEST(UiKitRectOverride, UnknownPathsAreKeptButChangeNothing) {
    UIContext plain = make_context();
    plain.update(0.0f);
    UIContext ctx = make_context();
    ctx.set_rect_override("Root/Nope", Rect{1, 2, 3, 4});
    ctx.update(0.0f);
    EXPECT_EQ(ctx.rect_override_count(), 1u);
    EXPECT_TRUE(same_draw_list(plain.draw_list(), ctx.draw_list()));
}

TEST(UiKitRectOverride, HitTestingFollowsTheOverride) {
    UIContext ctx = make_context();
    int clicks = 0;
    ctx.on("Root/HUD/Bar", EventKind::Click, [&](Event&) { ++clicks; });
    ctx.set_rect_override("Root/HUD", Rect{700, 500, 300, 50});
    ctx.update(0.0f);
    ctx.feed_input({720.0f, 510.0f, false});  // over the moved Bar (710..910, 505..525)
    ctx.update(0.0f);
    ctx.feed_input({720.0f, 510.0f, true});
    ctx.update(0.0f);
    ctx.feed_input({720.0f, 510.0f, false});
    ctx.update(0.0f);
    EXPECT_EQ(clicks, 1);
}
