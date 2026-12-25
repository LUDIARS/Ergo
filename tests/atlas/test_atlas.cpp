#include <ergo/atlas/atlas.h>
#include <gtest/gtest.h>
#include <algorithm>
#include <limits>
#include <string>
using namespace ergo::atlas;
namespace {
Texture solid(std::string id, Pixel px, Semantic semantic = Semantic::BaseColor, Wrap wrap = Wrap::Clamp) {
    return {std::move(id), semantic, wrap, wrap, 2, 2, std::vector<Pixel>(4, px)};
}
Primitive triangle(std::string material) {
    Primitive p;
    p.id = "triangle";
    p.material = std::move(material);
    p.vertices.resize(3);
    p.vertices[1].position = {1, 0, 0};
    p.vertices[2].position = {0, 1, 0};
    p.vertices[1].uv = {3, -2};
    p.vertices[1].color = {.2f, .4f, .6f, .8f};
    p.indices = {0, 1, 2};
    return p;
}
Material material(std::string id) {
    Material m;
    m.id = std::move(id);
    m.pipeline = "opaque-static";
    return m;
}
Options options() {
    Options o;
    o.max_page_edge = 16;
    o.max_pages = 16;
    o.padding = 1;
    return o;
}
}
TEST(Atlas, StaticStructureAndProps) {
    Input in;
    auto m = material("solid");
    m.base_color = {.4f, .3f, .2f, 1};
    m.emission = {1, 2, 3};
    m.roughness = .4f;
    in.materials.push_back(m);
    for (int i = 0; i < 24; ++i)
        in.assets.push_back({(i < 12 ? "building" : "prop") + std::to_string(i), "cell", {triangle("solid")}});
    const auto r = build(in, options());
    ASSERT_TRUE(r);
    ASSERT_EQ(r.output.batches.size(), 1u);
    const auto& b = r.output.batches[0];
    EXPECT_EQ(r.output.input_triangles, 24u);
    EXPECT_EQ(r.output.output_triangles, 24u);
    EXPECT_EQ(b.vertices.size(), 72u);
    EXPECT_EQ(b.ranges.size(), 24u);
    EXPECT_TRUE(r.output.materials[0].source.base_color == m.base_color);
    EXPECT_TRUE(r.output.materials[0].source.emission == m.emission);
    for (const auto& range : b.ranges) {
        const auto& v = b.vertices[range.first_vertex + 1];
        EXPECT_TRUE(v.source.position == in.assets[0].primitives[0].vertices[1].position);
        EXPECT_TRUE(v.source.normal == in.assets[0].primitives[0].vertices[1].normal);
        EXPECT_TRUE(v.source.uv == in.assets[0].primitives[0].vertices[1].uv);
        EXPECT_TRUE(v.source.color == in.assets[0].primitives[0].vertices[1].color);
        EXPECT_EQ(b.indices[range.first_index + 2], range.first_vertex + 2);
        EXPECT_EQ(v.asset, range.asset);
    }
}
TEST(Atlas, SeparateIncompatibleGroups) {
    Input in;
    auto m = material("solid");
    auto flower = material("flower"); flower.independent = true;
    auto glass = material("glass"); glass.alpha = Alpha::Blend;
    auto mask = material("mask"); mask.alpha = Alpha::Mask;
    auto two = material("double"); two.double_sided = true;
    auto other = material("other"); other.pipeline = "other";
    in.materials = {m, flower, glass, mask, two, other};
    in.assets = {{"a","cell",{triangle("solid")}},{"b","cell",{triangle("solid")}},
                 {"c","next",{triangle("solid")}},{"d","cell",{triangle("flower")}},
                 {"e","cell",{triangle("flower")}},{"f","cell",{triangle("glass")}},
                 {"g","cell",{triangle("glass")}},{"h","cell",{triangle("mask")}},
                 {"i","cell",{triangle("double")}},{"j","cell",{triangle("other")}}};
    auto r = build(in, options());
    ASSERT_TRUE(r);
    EXPECT_EQ(r.output.batches.size(), 9u);
    for (const auto& b : r.output.batches)
        if (b.alpha == Alpha::Blend || !b.independent_asset.empty()) EXPECT_EQ(b.ranges.size(), 1u);
}
TEST(Atlas, SemanticDedupAndNoMipBleed) {
    Input in;
    in.textures = {solid("a", {255, 0, 0, 255}), solid("duplicate", {255, 0, 0, 255}),
                   solid("b", {0, 0, 255, 255}), solid("emission", {255, 0, 0, 255}, Semantic::Emission),
                   solid("wrap", {255, 0, 0, 255}, Semantic::BaseColor, Wrap::Repeat)};
    auto r = build(in, options());
    ASSERT_TRUE(r);
    EXPECT_EQ(r.output.unique_textures, 4u);
    EXPECT_EQ(r.output.bindings[0].levels[0].x, r.output.bindings[2].levels[0].x);
    EXPECT_EQ(r.output.bindings[0].levels[0].page, r.output.bindings[2].levels[0].page);
    for (std::size_t level=0; level<2; ++level) {
        for (float u : {-20.f, 0.f, .5f, 1.f, 20.f}) {
            Color c{};
            ASSERT_TRUE(sample(r.output, 0, level, u, 1, c));
            EXPECT_NEAR(c[0], 1, .001); EXPECT_NEAR(c[2], 0, .001);
            ASSERT_TRUE(sample(r.output, 1, level, u, 0, c));
            EXPECT_NEAR(c[0], 0, .001); EXPECT_NEAR(c[2], 1, .001);
        }
    }
}
TEST(Atlas, RepeatMirrorAndColorSpace) {
    Input in;
    Texture t{"clamp",Semantic::BaseColor,Wrap::Clamp,Wrap::Clamp,2,1,{{0,0,0,255},{255,255,255,255}}};
    auto m = t; m.id = "mirror"; m.wrap_u = Wrap::Mirror;
    auto w = t; w.id = "repeat"; w.wrap_u = Wrap::Repeat;
    in.textures = {t,m,w};
    auto r = build(in, options());
    ASSERT_TRUE(r);
    Color c{};
    ASSERT_TRUE(sample(r.output, 2, 0, 0.f, .5f, c));
    EXPECT_NEAR(c[0], .5, .01);
    ASSERT_TRUE(sample(r.output, 2, 0, 1.25f, .5f, c));
    EXPECT_NEAR(c[0], 0, .01);
    ASSERT_TRUE(sample(r.output, 1, 0, 1.25f, .5f, c));
    EXPECT_NEAR(c[0], 1, .01);
    ASSERT_TRUE(sample(r.output, 0, 1, .5f, .5f, c));
    EXPECT_NEAR(c[0], .5, .01);
}
TEST(Atlas, CapacityAndInvalidInputsAtomic) {
    Input in;
    in.textures = {solid("test", {255,255,255,255})};
    auto o = options(); o.max_page_texels = 1;
    auto r = build(in, o);
    EXPECT_TRUE(r.error == Error::CapacityExceeded);
    EXPECT_TRUE(r.output.pages.empty());
    in.textures.push_back(in.textures[0]);
    r = build(in, options());
    EXPECT_TRUE(r.error == Error::DuplicateId);
    EXPECT_TRUE(r.output.bindings.empty());
    in.textures.pop_back();
    in.materials = {material("m")};
    in.assets = {{"a","part",{triangle("m")}}};
    in.assets[0].primitives[0].indices[2] = 99;
    r = build(in, options());
    EXPECT_TRUE(r.error == Error::InvalidGeometry);
    EXPECT_TRUE(r.output.batches.empty());
}
TEST(Atlas, DeterministicAcrossInputOrdering) {
    Input in;
    in.textures = {solid("x", {10,20,30,255}),solid("y", {1,2,3,255})};
    in.materials = {material("m"), material("n")};
    in.materials[0].textures[0]="x";
    in.materials[1].textures[0]="y";
    in.assets={{"z","part",{triangle("m")}},{"b","part",{triangle("n")}}};
    const auto a = build(in, options());
    std::reverse(in.textures.begin(),in.textures.end());
    std::reverse(in.materials.begin(),in.materials.end());
    std::reverse(in.assets.begin(),in.assets.end());
    const auto b = build(in, options());
    ASSERT_TRUE(a); ASSERT_TRUE(b);
    EXPECT_TRUE(a.output.assets == b.output.assets);
    ASSERT_EQ(a.output.pages.size(), b.output.pages.size());
    for (std::size_t i=0;i<a.output.pages.size();++i)
        EXPECT_TRUE(a.output.pages[i].pixels == b.output.pages[i].pixels);
    EXPECT_TRUE(a.output.batches[0].indices == b.output.batches[0].indices);
    EXPECT_EQ(a.output.bindings[0].levels[0].x, b.output.bindings[0].levels[0].x);
    EXPECT_EQ(a.output.page_bytes, b.output.page_bytes);
}
TEST(Atlas, NormalAndOddMipPreserveSemantics) {
    Input in;
    in.textures = {{"normal",Semantic::Normal,Wrap::Clamp,Wrap::Clamp,2,1,{{255,128,128,255},{128,255,128,255}}},
                   {"odd",Semantic::MetallicRoughness,Wrap::Clamp,Wrap::Clamp,3,1,{{0,0,0,255},{0,0,0,255},{255,255,255,255}}}};
    auto r = build(in, options());
    ASSERT_TRUE(r);
    Color c{};
    ASSERT_TRUE(sample(r.output, 0, 1, .5f, .5f, c));
    EXPECT_NEAR(c[0], .85355, .01);
    EXPECT_NEAR(c[1], .85355, .01);
    EXPECT_NEAR(c[2], .5, .01);
    ASSERT_EQ(r.output.bindings[1].levels.size(), 3u);
    ASSERT_TRUE(sample(r.output, 1, 1, .75f, .5f, c));
    EXPECT_NEAR(c[0], 1, .01);
}
TEST(Atlas, MaterialBindingsAndMultiPage) {
    Input in;
    in.textures = {solid("base",{50,60,70,128}),solid("emit",{255,0,0,255},Semantic::Emission),
                   solid("mr",{0,64,128,255},Semantic::MetallicRoughness),solid("n",{128,128,255,255},Semantic::Normal)};
    auto m = material("m"); m.textures={"base","emit","mr","n"}; m.alpha=Alpha::Mask; m.alpha_cutoff=.72f;
    in.materials = {m}; in.assets={{"a","cell",{triangle("m")}}};
    auto r=build(in,options());
    ASSERT_TRUE(r);
    EXPECT_EQ(r.output.pages.size(),4u);
    EXPECT_NEAR(r.output.materials[0].source.alpha_cutoff,.72,.001);
    for(std::size_t i=0;i<4;++i) {
        auto idx=r.output.materials[0].bindings[i];
        ASSERT_TRUE(idx>=0);
        EXPECT_TRUE(r.output.bindings[static_cast<std::size_t>(idx)].semantic==static_cast<Semantic>(i));
    }
    auto o=options(); o.max_pages=3;
    r=build(in,o);
    EXPECT_TRUE(r.error==Error::CapacityExceeded);
    EXPECT_TRUE(r.output.pages.empty());
}
