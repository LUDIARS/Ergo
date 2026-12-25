#include "package_encode.h"
#include "ergo/common/json_min.h"
#include <limits>
#include <stdexcept>
namespace ergo::atlas::detail {
namespace {
using J = common::jsonm::JsonValue;
J num(double n) { return J::make_number(n); }
J str(std::string s) { return J::make_string(std::move(s)); }
J boolean(bool b) { return J::make_bool(b); }
J obj() { return J::make_object(); }
J arr() { return J::make_array(); }
template<typename T> J nums(const T& items) {
    auto a = arr();
    for(auto n : items) a.push(num(static_cast<double>(n)));
    return a;
}
template<typename T> J strings(const T& items) {
    auto a = arr();
    for(const auto& s : items) a.push(str(s));
    return a;
}
std::string tga(const Page& page) {
    if (page.width > 65535 || page.height > 65535) throw std::invalid_argument("TGA page dimension");
    // Uncompressed true-colour TGA, 32 bit BGRA, top left origin, 8 alpha bits.
    std::string bytes(18,'\0');
    bytes[2]=2; bytes[12]=static_cast<char>(page.width&255); bytes[13]=static_cast<char>(page.width>>8);
    bytes[14]=static_cast<char>(page.height&255); bytes[15]=static_cast<char>(page.height>>8);
    bytes[16]=32; bytes[17]=0x28;
    bytes.reserve(18+page.pixels.size()*4);
    for(const auto& p:page.pixels) {
        bytes.push_back(static_cast<char>(p[2])); bytes.push_back(static_cast<char>(p[1]));
        bytes.push_back(static_cast<char>(p[0])); bytes.push_back(static_cast<char>(p[3]));
    }
    return bytes;
}
J material(const MaterialEntry& entry) {
    const auto& m=entry.source; auto j=obj();
    j.set("id",str(m.id));
    j.set("textureIds",strings(m.textures));
    j.set("bindings",nums(entry.bindings));
    j.set("baseColor",nums(m.base_color));
    j.set("emission",nums(m.emission));
    j.set("metallic",num(m.metallic));
    j.set("roughness",num(m.roughness));
    j.set("alphaCutoff",num(m.alpha_cutoff));
    j.set("alpha",num(static_cast<int>(m.alpha)));
    j.set("doubleSided",boolean(m.double_sided));
    j.set("independent",boolean(m.independent));
    j.set("pipeline",str(m.pipeline));
    return j;
}
J binding(const Binding& b) {
    auto j=obj(); auto tiles=arr();
    for(const auto& t:b.levels) {
        auto tile=obj();
        tile.set("page",num(t.page));
        tile.set("x",num(t.x));
        tile.set("y",num(t.y));
        tile.set("width",num(t.width));
        tile.set("height",num(t.height));
        tiles.push(std::move(tile));
    }
    j.set("id",str(b.id));
    j.set("semantic",num(static_cast<int>(b.semantic)));
    j.set("wrapU",num(static_cast<int>(b.wrap_u)));
    j.set("wrapV",num(static_cast<int>(b.wrap_v)));
    j.set("levels",std::move(tiles));
    return j;
}
J batch(const Batch& b) {
    auto j=obj(), vertices=arr(), ranges=arr();
    for(const auto& v:b.vertices) {
        auto x=obj();
        x.set("position",nums(v.source.position));
        x.set("normal",nums(v.source.normal));
        x.set("uv",nums(v.source.uv));
        x.set("color",nums(v.source.color));
        x.set("material",num(v.material));
        x.set("asset",num(v.asset));
        vertices.push(std::move(x));
    }
    for(const auto& r:b.ranges) {
        auto x=obj();
        x.set("primitive",str(r.primitive));
        x.set("asset",num(r.asset));
        x.set("material",num(r.material));
        x.set("firstVertex",num(r.first_vertex));
        x.set("vertexCount",num(r.vertex_count));
        x.set("firstIndex",num(r.first_index));
        x.set("indexCount",num(r.index_count)); ranges.push(std::move(x));
    }
    j.set("partition",str(b.partition));
    j.set("pipeline",str(b.pipeline));
    j.set("alpha",num(static_cast<int>(b.alpha)));
    j.set("doubleSided",boolean(b.double_sided));
    j.set("independentAsset",str(b.independent_asset));
    j.set("independentPrimitive",str(b.independent_primitive));
    j.set("boundsMin",nums(b.bounds.min));
    j.set("boundsMax",nums(b.bounds.max));
    j.set("vertices",std::move(vertices));
    j.set("indices",nums(b.indices));
    j.set("ranges",std::move(ranges));
    return j;
}
}
std::vector<FileArtifact> encode_package_output(const Output& out) {
    std::vector<FileArtifact> files{{"manifest.json",{}}};
    auto root=obj(), pages=arr(), bindings=arr(), materials=arr(), batches=arr();
    for(std::size_t i=0;i<out.pages.size();++i) {
        const auto& p=out.pages[i]; auto name="page-"+std::to_string(i)+".tga";
        auto info=obj();
        info.set("file",str(name));
        info.set("semantic",num(static_cast<int>(p.semantic)));
        info.set("width",num(p.width));
        info.set("height",num(p.height)); pages.push(std::move(info));
        files.push_back({std::move(name),tga(p)});
    }
    for(const auto& b:out.bindings) bindings.push(binding(b));
    for(const auto& m:out.materials) materials.push(material(m));
    for(const auto& b:out.batches) batches.push(batch(b));
    root.set("schema",str("ergo-atlas-output/1"));
    root.set("pages",std::move(pages));
    root.set("bindings",std::move(bindings));
    root.set("materials",std::move(materials));
    root.set("assets",strings(out.assets));
    root.set("batches",std::move(batches));
    root.set("inputTriangles",num(static_cast<double>(out.input_triangles)));
    root.set("outputTriangles",num(static_cast<double>(out.output_triangles)));
    root.set("inputVertices",num(static_cast<double>(out.input_vertices)));
    root.set("outputVertices",num(static_cast<double>(out.output_vertices)));
    root.set("uniqueTextures",num(static_cast<double>(out.unique_textures)));
    root.set("pageBytes",num(static_cast<double>(out.page_bytes)));
    files[0].bytes=common::jsonm::serialize(root);
    return files;
}
} // namespace ergo::atlas::detail
