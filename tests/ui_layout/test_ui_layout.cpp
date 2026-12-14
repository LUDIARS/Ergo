#include "ergo/ui_layout/ui_layout.h"

#include "ergo/io/file.h"

#include <gtest/gtest.h>

using namespace ergo::ui_layout;

namespace {

struct MockAdapter final : RenderAdapter {
    int rect = 0;
    int image = 0;
    int nine = 0;
    int text = 0;
    int vector = 0;
    std::string last_vector_color;
    int clip_push = 0;
    int clip_pop = 0;

    void draw_rect(const Rect&, std::string_view, float) override { ++rect; }
    void draw_nine_slice(const Rect&, const TextureRef&, float) override { ++nine; }
    void draw_image(const TextureRef&, const Rect&, float) override { ++image; }
    void draw_text(std::string_view, const TextStyle&, const Rect&, float) override { ++text; }
    void draw_vector_mesh(const VectorDrawItem& item, float) override { ++vector; last_vector_color = item.color; }
    void push_clip(const Rect&) override { ++clip_push; }
    void pop_clip() override { ++clip_pop; }
};

std::string sample_json() {
    std::string out;
    if (!ergo::io::read_file("tests/ui_layout/data/sample.uilayout.json", out)) {
        if (!ergo::io::read_file("../tests/ui_layout/data/sample.uilayout.json", out)) {
            return R"JSON({
  "schema_version": 1,
  "name": "sample_hud",
  "design_size": { "w": 1280, "h": 720 },
  "root": {
    "id": "root",
    "type": "container",
    "layout": "absolute",
    "rect": { "x": 0, "y": 0, "w": 1280, "h": 720 },
    "children": [
      {
        "id": "hp_bar",
        "type": "vector",
        "rect": { "x": 24, "y": 56, "w": 320, "h": 28 },
        "color": "#2ecc71",
        "vector": { "src": "data/hud/hp_bar.svg", "fit": "stretch", "extrude": 6.0 },
        "binds": [
          { "target": "self", "op": "opacity", "expr": "hp_ratio" },
          { "target": "self", "op": "color", "expr": "hp_low ? '#c0392b' : '#2ecc71'" }
        ]
      },
      {
        "id": "timer",
        "type": "text",
        "rect": { "x": 540, "y": 16, "w": 200, "h": 32 },
        "text": { "font": "data/fonts/main.ttf", "size": 28, "align": "center", "color": "#ffffff", "value": "00:00" },
        "binds": [ { "target": "self", "op": "text", "expr": "fmt_mmss(time_left)" } ]
      }
    ]
  }
})JSON";
        }
    }
    return out;
}

} // namespace

TEST(UiLayout, LoadFindPatchRoundTrip) {
    auto doc = Document::load_json(sample_json());
    ASSERT_NE(doc, nullptr);
    ASSERT_NE(doc->find("timer"), nullptr);

    doc->apply_patch(R"({"id":"timer","rect":{"x":500}})");
    auto* timer = doc->find("timer");
    ASSERT_NE(timer, nullptr);
    EXPECT_FLOAT_EQ(timer->rect.x, 500.0f);

    const std::string out = doc->to_json();
    auto doc2 = Document::load_json(out);
    ASSERT_NE(doc2, nullptr);
    EXPECT_FLOAT_EQ(doc2->find("timer")->rect.x, 500.0f);
}

TEST(UiLayout, UpdateBindEmitMock) {
    auto doc = Document::load_json(sample_json());
    ASSERT_NE(doc, nullptr);

    BindContext ctx;
    ctx.emplace("time_left", BindValue::from_number(125.0));
    ctx.emplace("hp_ratio", BindValue::from_number(0.75));
    ctx.emplace("hp_low", BindValue::from_bool(true));

    doc->set_viewport(1920, 1080);
    doc->update(ctx, 0.016f);

    auto* timer = doc->find("timer");
    ASSERT_NE(timer, nullptr);
    EXPECT_EQ(timer->text_value, "02:05");

    MockAdapter mock;
    doc->emit(mock);
    EXPECT_EQ(mock.vector, 1);
    EXPECT_EQ(mock.last_vector_color, "#c0392b");
    EXPECT_EQ(mock.text, 1);
    EXPECT_EQ(mock.clip_push, 1);
    EXPECT_EQ(mock.clip_pop, 1);
}

TEST(UiLayout, VectorColorRoundTripsAndEmits) {
    const char* json = R"JSON({
  "schema_version": 1, "name": "vector_color", "design_size": { "w": 1280, "h": 720 },
  "root": { "id": "root", "type": "container", "rect": { "x": 0, "y": 0, "w": 1280, "h": 720 },
    "children": [
      { "id": "badge", "type": "vector", "rect": { "x": 24, "y": 56, "w": 320, "h": 28 },
        "color": "#ff3355",
        "vector": { "src": "data/hud/badge.svg", "fit": "stretch", "extrude": 6.0 } }
    ] } })JSON";
    auto doc = Document::load_json(json);
    ASSERT_NE(doc, nullptr);
    ASSERT_NE(doc->find("badge"), nullptr);
    EXPECT_EQ(doc->find("badge")->color, "#ff3355");

    auto doc2 = Document::load_json(doc->to_json());
    ASSERT_NE(doc2, nullptr);
    ASSERT_NE(doc2->find("badge"), nullptr);
    EXPECT_EQ(doc2->find("badge")->color, "#ff3355");

    doc2->update({}, 0.0f);
    MockAdapter mock;
    doc2->emit(mock);
    EXPECT_EQ(mock.vector, 1);
    EXPECT_EQ(mock.last_vector_color, "#ff3355");
}

TEST(UiLayout, OpacityAndVisibilitySurviveSave) {
    auto doc = Document::load_json(sample_json());
    ASSERT_NE(doc, nullptr);
    doc->apply_patch(R"({"id":"timer","visible":false})");
    doc->find("timer")->opacity = 0.5f;
    auto doc2 = Document::load_json(doc->to_json());
    ASSERT_NE(doc2, nullptr);
    ASSERT_NE(doc2->find("timer"), nullptr);
    EXPECT_FALSE(doc2->find("timer")->visible);
    EXPECT_FLOAT_EQ(doc2->find("timer")->opacity, 0.5f);
    EXPECT_TRUE(doc2->find("hp_bar")->visible);         // defaults are not written and stay defaults
    EXPECT_FLOAT_EQ(doc2->find("hp_bar")->opacity, 1.0f);
}

TEST(UiLayout, ScaleXIsIdempotentAcrossFrames) {
    // scale_x must derive width from the authored base rect, not compound per frame.
    const char* json = R"JSON({
  "schema_version": 1, "name": "bar", "design_size": { "w": 1280, "h": 720 },
  "root": { "id": "root", "type": "container", "rect": { "x": 0, "y": 0, "w": 1280, "h": 720 },
    "children": [
      { "id": "hp_fill", "type": "rect", "rect": { "x": 24, "y": 56, "w": 320, "h": 28 },
        "binds": [ { "target": "self", "op": "scale_x", "expr": "hp_ratio" } ] }
    ] } })JSON";
    auto doc = Document::load_json(json);
    ASSERT_NE(doc, nullptr);

    BindContext ctx;
    ctx.emplace("hp_ratio", BindValue::from_number(0.5));

    doc->update(ctx, 0.016f);
    EXPECT_FLOAT_EQ(doc->find("hp_fill")->rect.w, 160.0f);  // 320 * 0.5
    // Repeated updates must NOT compound (was a bug: 320*0.5*0.5...).
    doc->update(ctx, 0.016f);
    doc->update(ctx, 0.016f);
    EXPECT_FLOAT_EQ(doc->find("hp_fill")->rect.w, 160.0f);

    // Changing the ratio recomputes from base, not from the shrunk value.
    ctx["hp_ratio"] = BindValue::from_number(1.0);
    doc->update(ctx, 0.016f);
    EXPECT_FLOAT_EQ(doc->find("hp_fill")->rect.w, 320.0f);
}

TEST(UiLayout, TransformBindTranslateAndScaleAreIdempotent) {
    // transform op consumes a mini-spec string and applies it relative to the
    // authored base rect, so it must not compound across frames.
    const char* json = R"JSON({
  "schema_version": 1, "name": "xform", "design_size": { "w": 1280, "h": 720 },
  "root": { "id": "root", "type": "container", "rect": { "x": 0, "y": 0, "w": 1280, "h": 720 },
    "children": [
      { "id": "card", "type": "rect", "rect": { "x": 100, "y": 200, "w": 80, "h": 40 },
        "binds": [ { "target": "self", "op": "transform", "expr": "card_xform" } ] }
    ] } })JSON";
    auto doc = Document::load_json(json);
    ASSERT_NE(doc, nullptr);

    BindContext ctx;
    ctx.emplace("card_xform", BindValue::from_string("translate(10,-8) scale(1.5,2.0)"));

    doc->update(ctx, 0.016f);
    auto* card = doc->find("card");
    ASSERT_NE(card, nullptr);
    EXPECT_FLOAT_EQ(card->rect.x, 110.0f);   // 100 + 10
    EXPECT_FLOAT_EQ(card->rect.y, 192.0f);   // 200 - 8
    EXPECT_FLOAT_EQ(card->rect.w, 120.0f);   // 80 * 1.5
    EXPECT_FLOAT_EQ(card->rect.h, 80.0f);    // 40 * 2.0

    // Re-applying the same spec must not drift.
    doc->update(ctx, 0.016f);
    doc->update(ctx, 0.016f);
    EXPECT_FLOAT_EQ(card->rect.x, 110.0f);
    EXPECT_FLOAT_EQ(card->rect.w, 120.0f);

    // A new spec recomputes from base, not from the already-transformed rect.
    ctx["card_xform"] = BindValue::from_string("scale(0.5)");
    doc->update(ctx, 0.016f);
    EXPECT_FLOAT_EQ(card->rect.x, 100.0f);   // translate dropped -> back to base x
    EXPECT_FLOAT_EQ(card->rect.w, 40.0f);    // 80 * 0.5 (uniform)
    EXPECT_FLOAT_EQ(card->rect.h, 20.0f);    // 40 * 0.5

    // Malformed spec leaves the base rect untouched.
    ctx["card_xform"] = BindValue::from_string("rotate(45)");
    doc->update(ctx, 0.016f);
    EXPECT_FLOAT_EQ(card->rect.x, 100.0f);
    EXPECT_FLOAT_EQ(card->rect.w, 80.0f);
}

TEST(UiLayout, HitTestFindsFrontNode) {
    auto doc = Document::load_json(sample_json());
    ASSERT_NE(doc, nullptr);
    doc->update({}, 0.0f);

    Node* node = doc->hit_test(550.0f, 20.0f);
    ASSERT_NE(node, nullptr);
    EXPECT_EQ(node->id, "timer");
}

TEST(UiLayout, FlexRowColumnLayoutResolvesPositions) {
    const char* json = R"JSON({
  "schema_version": 1,
  "name": "flex_case",
  "design_size": { "w": 200, "h": 120 },
  "root": {
    "id": "root", "type": "container", "layout": "row",
    "rect": { "x": 0, "y": 0, "w": 200, "h": 120 },
    "children": [
      { "id": "a", "type": "rect", "rect": { "x": 0, "y": 0, "w": 40, "h": 20 } },
      { "id": "b", "type": "container", "layout": "column", "rect": { "x": 0, "y": 0, "w": 60, "h": 40 },
        "children": [
          { "id": "b1", "type": "rect", "rect": { "x": 0, "y": 0, "w": 10, "h": 10 } },
          { "id": "b2", "type": "rect", "rect": { "x": 0, "y": 0, "w": 10, "h": 10 } }
        ]
      }
    ]
  }
})JSON";
    auto doc = Document::load_json(json);
    ASSERT_NE(doc, nullptr);
    doc->update({}, 0.0f);

    auto* a = doc->find("a");
    auto* b = doc->find("b");
    auto* b1 = doc->find("b1");
    auto* b2 = doc->find("b2");
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    ASSERT_NE(b1, nullptr);
    ASSERT_NE(b2, nullptr);

    EXPECT_FLOAT_EQ(a->resolved_rect.x, 0.0f);
    EXPECT_FLOAT_EQ(b->resolved_rect.x, 40.0f);
    EXPECT_FLOAT_EQ(b1->resolved_rect.y, 0.0f);
    EXPECT_FLOAT_EQ(b2->resolved_rect.y, 10.0f);
}

