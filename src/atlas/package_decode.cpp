#include "package_decode.h"
#include "ergo/common/json_min.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <stdexcept>

namespace ergo::atlas::detail {
namespace {
using J = common::jsonm::JsonValue;
constexpr std::size_t input_limit = 16u * 1024u * 1024u;
[[noreturn]] void bad(const char* reason) { throw std::invalid_argument(reason); }
void keys(const J& v, std::initializer_list<const char*> allowed) {
    if (!v.is_object() || !v.o) bad("object required");
    for (const auto& pair : *v.o)
        if (std::none_of(allowed.begin(), allowed.end(), [&](const char* key){return pair.first == key;}))
            bad("unknown object field");
}
const J& need(const J& v, const char* key) {
    auto p = v.find(key);
    if (!p) bad(key);
    return *p;
}
const common::jsonm::JsonArray& arr(const J& v) {
    if (!v.is_array() || !v.a) bad("array required");
    return *v.a;
}
std::string str(const J& v) {
    if (!v.is_string() || v.s.size() > 4096 ||
        std::any_of(v.s.begin(), v.s.end(), [](unsigned char c){ return c < 32; }))
        bad("bounded string required");
    return v.s;
}
float number(const J& v) {
    if (!v.is_number() || !std::isfinite(v.n) ||
        std::abs(v.n) > std::numeric_limits<float>::max()) bad("finite float required");
    return static_cast<float>(v.n);
}
std::uint32_t u32(const J& v) {
    if (!v.is_number() || !std::isfinite(v.n) || v.n < 0 ||
        v.n > std::numeric_limits<std::uint32_t>::max() || std::floor(v.n) != v.n)
        bad("uint32 required");
    return static_cast<std::uint32_t>(v.n);
}
bool boolean(const J& v) {
    if (!v.is_bool()) bad("bool required");
    return v.b;
}
template<std::size_t N> std::array<float,N> floats(const J& v) {
    const auto& src = arr(v);
    if (src.size() != N) bad("float vector length");
    std::array<float,N> out{};
    for (std::size_t i=0;i<N;++i) out[i] = number(src[i]);
    return out;
}
Semantic semantic(const J& v) {
    const auto s = str(v);
    if (s == "baseColor") return Semantic::BaseColor;
    if (s == "emission") return Semantic::Emission;
    if (s == "metallicRoughness") return Semantic::MetallicRoughness;
    if (s == "normal") return Semantic::Normal;
    bad("semantic invalid");
}
Wrap wrap(const J& v) {
    const auto s = str(v);
    if (s == "clamp") return Wrap::Clamp;
    if (s == "repeat") return Wrap::Repeat;
    if (s == "mirror") return Wrap::Mirror;
    bad("wrap invalid");
}
Alpha alpha(const J& v) {
    const auto s = str(v);
    if (s == "opaque") return Alpha::Opaque;
    if (s == "mask") return Alpha::Mask;
    if (s == "blend") return Alpha::Blend;
    bad("alpha invalid");
}
unsigned hex_digit(char c) {
    if (c >= '0' && c <= '9') return static_cast<unsigned>(c-'0');
    if (c >= 'a' && c <= 'f') return static_cast<unsigned>(c-'a'+10);
    if (c >= 'A' && c <= 'F') return static_cast<unsigned>(c-'A'+10);
    bad("RGBA8 hex invalid");
}
Texture texture(const J& v) {
    keys(v, {"id","semantic","wrapU","wrapV","width","height","rgba8"});
    Texture out;
    out.id = str(need(v,"id"));
    out.semantic = semantic(need(v,"semantic"));
    out.wrap_u = wrap(need(v,"wrapU")); out.wrap_v = wrap(need(v,"wrapV"));
    out.width = u32(need(v,"width")); out.height = u32(need(v,"height"));
    const auto& image = need(v,"rgba8");
    const auto count = static_cast<std::uint64_t>(out.width) * out.height;
    if (!image.is_string() || count == 0 || count > input_limit / 8 ||
        image.s.size() != count * 8) bad("RGBA8 size invalid");
    out.pixels.resize(static_cast<std::size_t>(count));
    for (std::size_t i = 0; i < out.pixels.size(); ++i)
        for (std::size_t c = 0; c < 4; ++c) {
            const auto offset = i*8+c*2;
            out.pixels[i][c] = static_cast<std::uint8_t>(hex_digit(image.s[offset])*16+hex_digit(image.s[offset+1]));
        }
    return out;
}
Material material(const J& v) {
    keys(v, {"id","textures","baseColor","emission","metallic","roughness","alphaCutoff","alpha","doubleSided","independent","pipeline"});
    Material out;
    out.id = str(need(v,"id"));
    out.pipeline = str(need(v,"pipeline"));
    if (const auto* p = v.find("textures")) {
        const auto& items = arr(*p);
        if(items.size()!=4) bad("textures length");
        for(std::size_t i=0;i<4;++i) out.textures[i]=str(items[i]);
    }
    if (const auto* p=v.find("baseColor")) out.base_color=floats<4>(*p);
    if (const auto* p=v.find("emission")) out.emission=floats<3>(*p);
    if (const auto* p=v.find("metallic")) out.metallic=number(*p);
    if (const auto* p=v.find("roughness")) out.roughness=number(*p);
    if (const auto* p=v.find("alphaCutoff")) out.alpha_cutoff=number(*p);
    if (const auto* p=v.find("alpha")) out.alpha=alpha(*p);
    if (const auto* p=v.find("doubleSided")) out.double_sided=boolean(*p);
    if (const auto* p=v.find("independent")) out.independent=boolean(*p);
    return out;
}
Vertex vertex(const J& v) {
    keys(v,{"position","normal","uv","color"});
    return {floats<3>(need(v,"position")),floats<3>(need(v,"normal")),
            floats<2>(need(v,"uv")),floats<4>(need(v,"color"))};
}
Primitive primitive(const J& v) {
    keys(v,{"id","material","vertices","indices"});
    Primitive out;
    out.id=str(need(v,"id")); out.material=str(need(v,"material"));
    for(const auto& x:arr(need(v,"vertices"))) out.vertices.push_back(vertex(x));
    for(const auto& x:arr(need(v,"indices"))) out.indices.push_back(u32(x));
    return out;
}
Asset asset(const J& v) {
    keys(v,{"id","partition","primitives"});
    Asset out;
    out.id=str(need(v,"id")); out.partition=str(need(v,"partition"));
    for(const auto& x:arr(need(v,"primitives"))) out.primitives.push_back(primitive(x));
    return out;
}
}
Input decode_package_input(const std::string& text) {
    J root;
    common::jsonm::ParseLimits limits;
    limits.max_input_bytes = input_limit;
    limits.reject_ambiguous_syntax = true;
    if (!common::jsonm::parse(text,root,limits)) bad("invalid JSON or input budget");
    keys(root,{"schema","textures","materials","assets"});
    if (str(need(root,"schema")) != "ergo-atlas-input/1") bad("unsupported schema");
    Input out;
    for(const auto& x:arr(need(root,"textures"))) out.textures.push_back(texture(x));
    for(const auto& x:arr(need(root,"materials"))) out.materials.push_back(material(x));
    for(const auto& x:arr(need(root,"assets"))) out.assets.push_back(asset(x));
    return out;
}
} // namespace ergo::atlas::detail
