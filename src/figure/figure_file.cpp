#include "ergo/figure/figure_file.h"

#include "ergo/common/json_min.h"
#include "ergo/io/file.h"

#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace ergo::figure {
namespace {

using common::jsonm::JsonValue;

constexpr std::uint32_t kVersion     = 1;
constexpr std::size_t   kHeader      = 16;
constexpr std::size_t   kMaxFile     = 512u * 1024 * 1024;
constexpr std::size_t   kMaxJson     = 32u * 1024 * 1024;
constexpr std::uint32_t kMaxBlock    = 16384;  // Vulkan がどの GPU にも約束する uniform の大きさ
constexpr std::uint32_t kMaxImage    = 8192;
constexpr std::size_t   kMaxImages   = 14;     // 1 つの式が使う画像の数
constexpr std::size_t   kMaxInputs   = 16;
constexpr std::size_t   kMaxBones    = 4096;

/// 読み取りの途中で見つけた誤り。 最初の 1 つを残す。
class Reader {
public:
    Reader(Figure& f, std::string& error) : f_(f), error_(error) {}

    bool fail(const std::string& why) {
        if (ok_) error_ = why;
        ok_ = false;
        return false;
    }
    bool ok() const { return ok_; }

    /// bin の [offset, offset + bytes) が中に収まるか。
    bool span(std::uint64_t offset, std::uint64_t bytes, const char* what) {
        if (offset % 4 != 0) return fail(std::string(what) + ": 場所が 4 の倍数でない");
        if (offset > f_.bin.size() || bytes > f_.bin.size() - offset) return fail(std::string(what) + ": ファイルの外を指している");
        return true;
    }

    static const JsonValue& get(const JsonValue& v, const char* key) {
        static const JsonValue none;
        const JsonValue* r = v.is_object() ? v.find(key) : nullptr;
        return r ? *r : none;
    }
    static const std::vector<JsonValue>& list(const JsonValue& v) {
        static const std::vector<JsonValue> none;
        return v.is_array() && v.a ? *v.a : none;
    }
    static float num(const JsonValue& v, float d = 0) {
        const double n = v.as_number(d);
        return std::isfinite(n) ? static_cast<float>(n) : d;
    }
    static bool flag(const JsonValue& v, bool d = false) { return v.is_bool() ? v.b : v.is_number() ? v.n != 0 : d; }
    /// 0 以上の整数。 違えば失敗。
    std::uint32_t count(const JsonValue& v, const char* what) {
        const double n = v.as_number(-1);
        if (!(n >= 0) || n > 4294967295.0 || n != std::floor(n)) {
            fail(std::string(what) + ": 数が読めない");
            return 0;
        }
        return static_cast<std::uint32_t>(n);
    }
    template <std::size_t N>
    void floats(const JsonValue& v, std::array<float, N>& out) {
        const auto& a = list(v);
        if (a.size() != N) return;
        for (std::size_t i = 0; i < N; ++i) out[i] = num(a[i], out[i]);
    }

private:
    Figure&      f_;
    std::string& error_;
    bool         ok_ = true;
};

const std::map<std::string, FigureValue>& value_names() {
    static const std::map<std::string, FigureValue> names = {
        {"model", FigureValue::Model}, {"modelView", FigureValue::ModelView}, {"projection", FigureValue::Projection},
        {"view", FigureValue::View}, {"normal", FigureValue::Normal}, {"eye", FigureValue::Eye},
        {"ortho", FigureValue::Ortho}, {"bind", FigureValue::Bind}, {"bindInverse", FigureValue::BindInverse},
        {"target", FigureValue::Target}, {"light", FigureValue::Light}, {"lightView", FigureValue::LightView},
        {"shadow", FigureValue::Shadow}, {"pixel", FigureValue::Pixel}, {"time", FigureValue::Time}};
    return names;
}

/// 値がいちばん後ろで触るバイト数 (std140)。
std::uint32_t slot_bytes(FigureValue v, std::uint32_t count) {
    switch (v) {
        case FigureValue::Model: case FigureValue::ModelView: case FigureValue::Projection: case FigureValue::View:
        case FigureValue::Bind: case FigureValue::BindInverse: case FigureValue::Shadow: return 64;
        case FigureValue::Normal: return 48;
        case FigureValue::Eye: case FigureValue::Light: case FigureValue::LightView: return 12;
        case FigureValue::Target: return count >= 4 ? 16 : 8;
        case FigureValue::Ortho: case FigureValue::Pixel: case FigureValue::Time: return 4;
    }
    return 64;
}

std::string bin_text(const Figure& f, std::uint32_t offset, std::uint32_t size) {
    return std::string(reinterpret_cast<const char*>(f.bin.data()) + offset, size);
}

void read_bones(Reader& r, const JsonValue& root, Figure& f) {
    const auto& bones = Reader::list(Reader::get(root, "bones"));
    if (bones.size() > kMaxBones) { r.fail("bones: 多すぎる"); return; }
    for (const auto& b : bones) {
        FigureBone o;
        o.name   = Reader::get(b, "name").as_string();
        o.parent = static_cast<int>(Reader::num(Reader::get(b, "parent"), -1));
        if (o.parent < -1 || o.parent >= static_cast<int>(f.bones.size())) { r.fail("bones: 親の番号が違う"); return; }
        r.floats(Reader::get(b, "t"), o.translation);
        r.floats(Reader::get(b, "q"), o.rotation);
        r.floats(Reader::get(b, "s"), o.scale);
        r.floats(Reader::get(b, "root"), o.root);
        f.bones.push_back(std::move(o));
    }
    for (const auto& s : Reader::list(Reader::get(root, "skins"))) {
        FigureSkin o;
        for (const auto& i : Reader::list(Reader::get(s, "bones"))) {
            const std::uint32_t k = r.count(i, "skins");
            if (r.ok() && k >= f.bones.size()) r.fail("skins: 無い骨を使っている");
            o.bones.push_back(k);
        }
        o.inverse_offset = r.count(Reader::get(s, "inv"), "skins");
        if (o.bones.empty()) r.fail("skins: 骨が無い");
        if (!r.ok() || !r.span(o.inverse_offset, o.bones.size() * 64ull, "skins")) return;
        f.skins.push_back(std::move(o));
    }
}

void read_programs(Reader& r, const JsonValue& root, Figure& f, std::set<std::string>& unknown) {
    for (const auto& p : Reader::list(Reader::get(root, "programs"))) {
        FigureProgram o;
        const auto code = [&](const JsonValue& from, const char* key) {
            const auto& a = Reader::list(Reader::get(from, key));
            if (a.size() != 2) { r.fail("programs: 式が無い"); return std::string(); }
            const std::uint32_t at = r.count(a[0], "programs"), n = r.count(a[1], "programs");
            return r.ok() && r.span(at, n, "programs") ? bin_text(f, at, n) : std::string();
        };
        o.vertex     = code(p, "vert");
        o.fragment   = code(p, "frag");
        o.block_size = r.count(Reader::get(p, "size"), "programs");
        if (!r.ok()) return;
        if (o.block_size == 0 || o.block_size > kMaxBlock || o.block_size % 16) { r.fail("programs: 値の塊の大きさが違う"); return; }
        for (const auto& s : Reader::list(Reader::get(p, "sys"))) {
            const auto& a = Reader::list(s);
            if (a.size() < 3) continue;
            const auto it = value_names().find(a[0].as_string());
            if (it == value_names().end()) { unknown.insert("値 " + a[0].as_string()); continue; }
            FigureSlot q{it->second, r.count(a[1], "programs"), r.count(a[2], "programs")};
            if (q.offset % 4 || q.offset > o.block_size || slot_bytes(q.value, q.count) > o.block_size - q.offset) r.fail("programs: 値の場所が塊の外");
            o.slots.push_back(q);
        }
        for (const auto& s : Reader::list(Reader::get(p, "images"))) {
            const std::string t = s.as_string();
            if (t != "shadow" && t != "sampler2D") r.fail("programs: 使えない種類の画像 " + t);
            o.images.push_back(t == "shadow");
        }
        for (const auto& s : Reader::list(Reader::get(p, "inputs"))) {
            const auto& a = Reader::list(s);
            if (a.size() < 2) continue;
            o.inputs.push_back({a[0].as_string(), r.count(a[1], "programs")});
        }
        if (const JsonValue& es = Reader::get(p, "gles"); es.is_object()) {
            FigureGles g;
            g.vertex   = code(es, "vert");
            g.fragment = code(es, "frag");
            for (const auto& s : Reader::list(Reader::get(es, "images"))) g.images.push_back(s.as_string());
            if (g.images.size() != o.images.size()) r.fail("programs: OpenGL 向けの画像の数が合わない");
            o.gles = std::move(g);
        }
        if (o.images.size() > kMaxImages || o.inputs.size() > kMaxInputs) r.fail("programs: 画像か頂点の値が多すぎる");
        if (!r.ok()) return;
        f.programs.push_back(std::move(o));
    }
}

bool format_of(const std::string& s, FigureFormat& out) {
    static const std::map<std::string, FigureFormat> names = {{"f32", FigureFormat::F32}, {"u8", FigureFormat::U8Norm},
        {"s8", FigureFormat::S8Norm}, {"u16", FigureFormat::U16Norm}, {"s16", FigureFormat::S16Norm}};
    const auto it = names.find(s);
    if (it == names.end()) return false;
    out = it->second;
    return true;
}

void read_geometries(Reader& r, const JsonValue& root, Figure& f) {
    for (const auto& g : Reader::list(Reader::get(root, "geoms"))) {
        FigureGeometry o;
        o.vertices = r.count(Reader::get(g, "verts"), "geoms");
        const JsonValue& attrs = Reader::get(g, "attrs");
        if (attrs.is_object() && attrs.o)
            for (const auto& [name, v] : *attrs.o) {
                const auto& a = Reader::list(v);
                FigureAttribute q;
                q.name = name;
                if (a.size() != 3 || !format_of(a[1].as_string(), q.format)) { r.fail("geoms: 頂点の値 " + name + " が読めない"); return; }
                q.offset     = r.count(a[0], "geoms");
                q.components = r.count(a[2], "geoms");
                // 3 つ組の整数は、 読めない GPU がある
                if (r.ok() && (q.components < 1 || q.components > 4 || (q.components == 3 && q.format != FigureFormat::F32))) r.fail("geoms: 頂点の値 " + name + " の個数が違う");
                if (!r.ok() || !r.span(q.offset, std::uint64_t(o.vertices) * q.stride(), "geoms")) return;
                o.attributes.push_back(std::move(q));
            }
        const auto& ix = Reader::list(Reader::get(g, "index"));
        if (ix.size() != 3) { r.fail("geoms: 面が無い"); return; }
        o.index_offset = r.count(ix[0], "geoms");
        o.index_size   = r.count(ix[1], "geoms");
        o.index_count  = r.count(ix[2], "geoms");
        if (r.ok() && o.index_size != 2 && o.index_size != 4) r.fail("geoms: 面の番号の大きさが違う");
        if (!r.ok() || !r.span(o.index_offset, std::uint64_t(o.index_count) * o.index_size, "geoms")) return;
        for (std::uint32_t i = 0; i < o.index_count; ++i) {
            std::uint32_t k = 0;
            std::memcpy(&k, f.bin.data() + o.index_offset + std::size_t(i) * o.index_size, o.index_size);
            if (k >= o.vertices) { r.fail("geoms: 無い頂点を使っている"); return; }
        }
        f.geometries.push_back(std::move(o));
    }
}

void read_images(Reader& r, const JsonValue& root, Figure& f) {
    for (const auto& v : Reader::list(Reader::get(root, "images"))) {
        FigureImage o;
        o.width      = r.count(Reader::get(v, "w"), "images");
        o.height     = r.count(Reader::get(v, "h"), "images");
        o.offset     = r.count(Reader::get(v, "at"), "images");
        o.srgb       = Reader::flag(Reader::get(v, "srgb"));
        o.mipmaps    = Reader::flag(Reader::get(v, "mip"));
        o.nearest    = Reader::flag(Reader::get(v, "near"));
        o.repeat     = Reader::flag(Reader::get(v, "wrap"));
        o.anisotropy = Reader::num(Reader::get(v, "aniso"), 1);
        if (r.ok() && (!o.width || !o.height || o.width > kMaxImage || o.height > kMaxImage)) r.fail("images: 大きさが違う");
        if (!r.ok() || !r.span(o.offset, std::uint64_t(o.width) * o.height * 4, "images")) return;
        f.images.push_back(o);
    }
}

bool cull_of(const std::string& s, FigureCull& out) {
    if (s == "none") out = FigureCull::None;
    else if (s == "front") out = FigureCull::Front;
    else if (s == "back") out = FigureCull::Back;
    else return false;
    return true;
}

/// 頂点が指す骨の番号は、 シェーダが配列を引くのに使う。 はみ出す番号はここで止める。
bool joints_fit(const Figure& f, const FigureGeometry& g, std::size_t bones) {
    const FigureAttribute* a = g.find("skinIndex");
    if (!a) return true;  // 既定の値 (0, 0, 0, 1) は、 骨が 2 つ以上あれば足りる
    if (a->format != FigureFormat::F32) return false;
    for (std::size_t i = 0, n = std::size_t(g.vertices) * a->components; i < n; ++i) {
        float v;
        std::memcpy(&v, f.bin.data() + a->offset + i * 4, 4);
        if (!(v >= 0) || v >= static_cast<float>(bones)) return false;
    }
    return true;
}

void read_draws(Reader& r, const JsonValue& root, Figure& f) {
    std::set<std::pair<std::uint32_t, int>> checked;
    for (const auto& d : Reader::list(Reader::get(root, "draws"))) {
        FigureDraw o;
        o.name          = Reader::get(d, "name").as_string();
        o.program       = r.count(Reader::get(d, "program"), "draws");
        o.geometry      = r.count(Reader::get(d, "geom"), "draws");
        o.skin          = static_cast<int>(Reader::num(Reader::get(d, "skin"), -1));
        o.values_offset = r.count(Reader::get(d, "values"), "draws");
        if (!r.ok()) return;
        if (o.program >= f.programs.size() || o.geometry >= f.geometries.size() || o.skin < -1 || o.skin >= static_cast<int>(f.skins.size())) { r.fail("draws: 無い番号を使っている"); return; }
        const FigureProgram&  p = f.programs[o.program];
        const FigureGeometry& g = f.geometries[o.geometry];
        if (!r.span(o.values_offset, p.block_size, "draws")) return;
        if (o.skin >= 0 && checked.insert({o.geometry, o.skin}).second && !joints_fit(f, g, f.skins[o.skin].bones.size())) { r.fail("draws: " + o.name + " が無い骨を使っている"); return; }
        o.index_count = g.index_count;
        const auto& range = Reader::list(Reader::get(d, "range"));
        if (range.size() == 2) {
            o.first_index = r.count(range[0], "draws");
            o.index_count = r.count(range[1], "draws");
            if (r.ok() && (o.first_index > g.index_count || o.index_count > g.index_count - o.first_index)) r.fail("draws: 面の範囲が違う");
        }
        r.floats(Reader::get(d, "model"), o.model);
        for (const auto& i : Reader::list(Reader::get(d, "images"))) o.images.push_back(static_cast<int>(Reader::num(i, -1)));
        if (o.images.size() != p.images.size()) { r.fail("draws: 画像の数が式と違う"); return; }
        for (std::size_t i = 0; i < o.images.size(); ++i) {
            const int k = o.images[i];
            if (k < -2 || k >= static_cast<int>(f.images.size()) || (k == -2) != p.images[i]) { r.fail("draws: 画像の番号が違う"); return; }
        }
        if (!cull_of(Reader::get(d, "cull").as_string("back"), o.cull)) r.fail("draws: 面の向きが読めない");
        o.blend           = Reader::flag(Reader::get(d, "blend"));
        o.depth_write     = Reader::flag(Reader::get(d, "write"), true);
        o.depth_test      = Reader::flag(Reader::get(d, "test"), true);
        o.two_sided_twice = Reader::flag(Reader::get(d, "twice"));
        o.ground          = Reader::flag(Reader::get(d, "ground"));
        const JsonValue& s = Reader::get(d, "shadow");
        if (s.is_object()) {
            o.casts_shadow   = true;
            o.shadow_density = Reader::num(Reader::get(s, "dens"), 1);
            if (!cull_of(Reader::get(s, "cull").as_string("front"), o.shadow_cull)) r.fail("draws: 影の面の向きが読めない");
        }
        for (const auto& q : Reader::list(Reader::get(d, "px"))) {
            const auto& a = Reader::list(q);
            if (a.size() != 2) continue;
            FigureScaled z{r.count(a[0], "draws"), Reader::num(a[1])};
            if (z.offset % 4 || z.offset + 4ull > p.block_size) r.fail("draws: 値の場所が塊の外");
            o.scaled.push_back(z);
        }
        if (!r.ok()) return;
        f.draws.push_back(std::move(o));
    }
}

/// 値の行き先の並び。 読んだ値の数を返す。
std::uint64_t read_targets(Reader& r, const JsonValue& list, const Figure& f, const char* what, std::vector<FigureTarget>& out) {
    std::uint64_t total = 0;
    for (const auto& q : Reader::list(list)) {
        const auto& a = Reader::list(q);
        if (a.size() != 2) continue;
        FigureTarget z;
        z.draw = r.count(a[0], what);
        if (!r.ok() || z.draw >= f.draws.size()) { r.fail(std::string(what) + ": 無い番号を使っている"); return 0; }
        const std::uint32_t size = f.programs[f.draws[z.draw].program].block_size;
        for (const auto& k : Reader::list(a[1])) {
            z.offsets.push_back(r.count(k, what));
            if (!r.ok() || z.offsets.back() % 4 || z.offsets.back() + 4ull > size) { r.fail(std::string(what) + ": 値の場所が塊の外"); return 0; }
        }
        total += z.offsets.size();
        out.push_back(std::move(z));
    }
    return total;
}

void read_tables(Reader& r, const JsonValue& root, Figure& f, std::set<std::string>& unknown) {
    for (const auto& t : Reader::list(Reader::get(root, "tables"))) {
        FigureTable o;
        const std::string kind = Reader::get(t, "kind").as_string();
        if (kind == "view") o.axis = FigureTable::Axis::View;
        else if (kind == "light") o.axis = FigureTable::Axis::Light;
        else { unknown.insert("表 " + kind); continue; }
        o.bone = static_cast<int>(Reader::num(Reader::get(t, "bone"), -1));
        if (o.bone < -1 || o.bone >= static_cast<int>(f.bones.size()) || (o.axis == FigureTable::Axis::View && o.bone < 0)) { r.fail("tables: 骨の番号が違う"); return; }
        const auto axis = [&](const char* key, float& a, float& b, std::uint32_t& n) {
            const auto& v = Reader::list(Reader::get(t, key));
            if (v.size() != 3) { r.fail("tables: 目盛りが無い"); return; }
            a = Reader::num(v[0]); b = Reader::num(v[1]); n = r.count(v[2], "tables");
            if (r.ok() && (n < 1 || n > 4096 || (n > 1 && !(b > a)))) r.fail("tables: 目盛りが違う");
        };
        axis("x", o.x0, o.x1, o.nx);
        axis("y", o.y0, o.y1, o.ny);
        o.width  = r.count(Reader::get(t, "width"), "tables");
        o.offset = r.count(Reader::get(t, "at"), "tables");
        const std::uint64_t total = read_targets(r, Reader::get(t, "to"), f, "tables", o.targets);
        if (r.ok() && total != o.width) r.fail("tables: 値の数が合わない");
        if (!r.ok() || !r.span(o.offset, std::uint64_t(o.nx) * o.ny * o.width * 4, "tables")) return;
        f.tables.push_back(std::move(o));
    }
}

void read_controls(Reader& r, const JsonValue& root, Figure& f) {
    for (const auto& c : Reader::list(Reader::get(root, "controls"))) {
        FigureControl o;
        o.name   = Reader::get(c, "name").as_string();
        o.low    = Reader::num(Reader::get(c, "min"), 0);
        o.high   = Reader::num(Reader::get(c, "max"), 1);
        o.offset = r.count(Reader::get(c, "at"), "controls");
        if (o.name.empty() || o.high < o.low) { r.fail("controls: 名前か範囲が違う"); return; }
        for (const auto& p : Reader::list(Reader::get(c, "curve"))) {
            std::array<float, 2> q{};
            r.floats(p, q);
            if (Reader::list(p).size() != 2 || (!o.curve.empty() && q[0] < o.curve.back()[0])) { r.fail("controls: 折れ線が違う"); return; }
            o.curve.push_back(q);
        }
        const std::uint64_t total = read_targets(r, Reader::get(c, "to"), f, "controls", o.targets);
        if (!r.ok() || !r.span(o.offset, total * 4, "controls")) return;
        f.controls.push_back(std::move(o));
    }
}

void read_shapes(Reader& r, const JsonValue& root, Figure& f) {
    for (const auto& s : Reader::list(Reader::get(root, "shapes"))) {
        FigureShapes o;
        o.group = Reader::get(s, "group").as_string();
        o.from  = Reader::num(Reader::get(s, "from"), 0);
        o.image = r.count(Reader::get(s, "image"), "shapes");
        if (!r.ok()) return;
        if (o.image >= f.images.size()) { r.fail("shapes: 無い画像を使っている"); return; }
        const FigureImage& image = f.images[o.image];
        if (image.mipmaps) { r.fail("shapes: 縮めた画を持つ画像は差し替えられない"); return; }
        for (const auto& q : Reader::list(Reader::get(s, "rects"))) {
            const auto& a = Reader::list(q);
            if (a.size() != 4) { r.fail("shapes: 四角が読めない"); return; }
            const FigureRect z{r.count(a[0], "shapes"), r.count(a[1], "shapes"), r.count(a[2], "shapes"), r.count(a[3], "shapes")};
            if (!r.ok()) return;
            if (!z.width || !z.height || z.x >= image.width || z.y >= image.height || z.width > image.width - z.x || z.height > image.height - z.y) {
                r.fail("shapes: 四角が画像の外");
                return;
            }
            if (o.rects.size() >= kMaxImages) { r.fail("shapes: 四角が多すぎる"); return; }
            o.rects.push_back(z);
        }
        const std::uint64_t total = read_targets(r, Reader::get(s, "to"), f, "shapes", o.targets);
        for (const auto& k : Reader::list(Reader::get(s, "keys"))) {
            FigureShapeKey z;
            z.name          = Reader::get(k, "name").as_string();
            z.open          = Reader::num(Reader::get(k, "open"), 1);
            z.pixels_offset = r.count(Reader::get(k, "pixels"), "shapes");
            z.values_offset = r.count(Reader::get(k, "values"), "shapes");
            if (z.name.empty() || !(z.open > 0) || z.open > 1) { r.fail("shapes: 名前か開きが違う"); return; }
            if (!r.ok() || !r.span(z.pixels_offset, o.bytes(), "shapes") || !r.span(z.values_offset, total * 4, "shapes")) return;
            o.keys.push_back(std::move(z));
        }
        if (!r.ok()) return;
        f.shapes.push_back(std::move(o));
    }
}

void read_clips(Reader& r, const JsonValue& root, Figure& f) {
    for (const auto& c : Reader::list(Reader::get(root, "clips"))) {
        FigureClip o;
        o.name            = Reader::get(c, "name").as_string();
        o.seconds         = Reader::num(Reader::get(c, "span"));
        o.loop            = Reader::flag(Reader::get(c, "loop"), true);
        o.frames          = r.count(Reader::get(c, "frames"), "clips");
        o.rotation_offset = r.count(Reader::get(c, "rotAt"), "clips");
        o.position_offset = r.count(Reader::get(c, "posAt"), "clips");
        const auto bones = [&](const char* key, std::vector<std::uint32_t>& out) {
            for (const auto& i : Reader::list(Reader::get(c, key))) {
                out.push_back(r.count(i, "clips"));
                if (r.ok() && out.back() >= f.bones.size()) r.fail("clips: 無い骨を使っている");
            }
        };
        bones("rot", o.rotation_bones);
        bones("pos", o.position_bones);
        if (r.ok() && (o.frames < 1 || o.frames > 1000000 || !(o.seconds >= 0))) r.fail("clips: 長さが違う");
        if (!r.ok() || !r.span(o.rotation_offset, std::uint64_t(o.frames) * o.rotation_bones.size() * 8, "clips") ||
            !r.span(o.position_offset, std::uint64_t(o.frames) * o.position_bones.size() * 12, "clips")) return;
        f.clips.push_back(std::move(o));
    }
}

void read_light(Reader& r, const JsonValue& v, FigureLight& o) {
    if (!v.is_object()) return;
    o.yaw           = Reader::num(Reader::get(v, "yaw"), o.yaw);
    o.pitch         = Reader::num(Reader::get(v, "pitch"), o.pitch);
    o.follow_camera = Reader::flag(Reader::get(v, "followCamera"), o.follow_camera);
    o.distance      = Reader::num(Reader::get(v, "distance"), o.distance);
    r.floats(Reader::get(v, "target"), o.target);
    const auto& b = Reader::list(Reader::get(v, "box"));
    if (b.size() == 6) for (int i = 0; i < 6; ++i) o.box[i] = Reader::num(b[i], o.box[i]);
    o.map_size = static_cast<std::uint32_t>(Reader::num(Reader::get(v, "size"), 2048));
    if (o.map_size < 64 || o.map_size > 8192 || !(o.box[1] > o.box[0]) || !(o.box[3] > o.box[2]) || !(o.box[5] > o.box[4]) || !(o.distance > 0)) r.fail("light: 影の範囲が違う");
}

void read_camera(Reader& r, const JsonValue& v, FigureCamera& o) {
    if (!v.is_object()) return;
    o.valid       = true;
    o.perspective = Reader::flag(Reader::get(v, "perspective"));
    r.floats(Reader::get(v, "at"), o.at);
    const auto get = [&](const char* k, float& x) { x = Reader::num(Reader::get(v, k), x); };
    get("yaw", o.yaw); get("pitch", o.pitch); get("roll", o.roll); get("span", o.span);
    get("focalLength", o.focal_length); get("sensorX", o.sensor_x); get("sensorY", o.sensor_y);
    get("dist", o.distance); get("shiftX", o.shift_x); get("shiftY", o.shift_y);
    o.gate_fit = Reader::get(v, "gateFit").as_string(o.gate_fit);
    if (!(o.span > 0) || !(o.focal_length > 0) || !(o.sensor_x > 0) || !(o.sensor_y > 0) || !(o.distance > 0)) o.valid = false;
}

}  // namespace

std::uint32_t FigureAttribute::stride() const {
    switch (format) {
        case FigureFormat::F32: return components * 4;
        case FigureFormat::U8Norm: case FigureFormat::S8Norm: return components;
        case FigureFormat::U16Norm: case FigureFormat::S16Norm: return components * 2;
    }
    return 0;
}

const FigureAttribute* FigureGeometry::find(const std::string& name) const {
    for (const auto& a : attributes)
        if (a.name == name) return &a;
    return nullptr;
}

int Figure::find_clip(const std::string& clip) const {
    for (std::size_t i = 0; i < clips.size(); ++i)
        if (clips[i].name == clip) return static_cast<int>(i);
    return -1;
}

bool parse_figure(const std::uint8_t* data, std::size_t size, Figure& out, std::string& error) {
    if (!data || size < kHeader || std::memcmp(data, "EFIG", 4) != 0) { error = "先頭が EFIG ではない (別のソフトのファイル)"; return false; }
    if (size > kMaxFile) { error = "大きすぎる"; return false; }
    std::uint32_t head[3];
    std::memcpy(head, data + 4, 12);
    if (head[0] != kVersion) { error = "形式の版 " + std::to_string(head[0]) + " は読めない (読めるのは " + std::to_string(kVersion) + ")"; return false; }
    if (head[1] > kMaxJson || std::uint64_t(head[1]) + head[2] != size - kHeader) { error = "途中で切れている"; return false; }

    JsonValue root;
    if (!common::jsonm::parse(std::string(reinterpret_cast<const char*>(data) + kHeader, head[1]), root) || !root.is_object()) { error = "目次が読めない"; return false; }

    Figure f;
    f.bin.assign(data + kHeader + head[1], data + size);
    f.name = Reader::get(root, "name").as_string();
    f.tool = Reader::get(root, "tool").as_string();
    for (const auto& s : Reader::list(Reader::get(root, "skipped"))) f.skipped.push_back(s.as_string());

    std::set<std::string> unknown;
    static const std::set<std::string> known = {"format", "name", "tool", "skipped", "bones", "skins", "images", "programs",
        "geoms", "draws", "tables", "controls", "shapes", "clips", "light", "camera", "settings"};
    for (const auto& [key, v] : *root.o)
        if (!known.count(key)) unknown.insert("項目 " + key);

    Reader r(f, error);
    read_bones(r, root, f);
    if (r.ok()) read_programs(r, root, f, unknown);
    if (r.ok()) read_geometries(r, root, f);
    if (r.ok()) read_images(r, root, f);
    if (r.ok()) read_draws(r, root, f);
    if (r.ok()) read_tables(r, root, f, unknown);
    if (r.ok()) read_controls(r, root, f);
    if (r.ok()) read_shapes(r, root, f);
    if (r.ok()) read_clips(r, root, f);
    if (r.ok()) read_light(r, Reader::get(root, "light"), f.light);
    if (r.ok()) read_camera(r, Reader::get(root, "camera"), f.camera);
    if (r.ok() && f.draws.empty()) r.fail("描く物が無い");
    if (!r.ok()) return false;
    f.unknown.assign(unknown.begin(), unknown.end());
    out = std::move(f);
    error.clear();
    return true;
}

bool load_figure(const std::string& path, Figure& out, std::string& error) {
    std::vector<std::uint8_t> bytes;
    if (!io::read_file_bytes(path, bytes)) { error = "ファイルを開けない: " + path; return false; }
    return parse_figure(bytes.data(), bytes.size(), out, error);
}

}  // namespace ergo::figure
