#pragma once
// 検査用の小さな .ergofig。 三角形 1 枚、 骨 2 本、 動き 1 つ、 表 1 つ。 外のデータは使わない。

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace figure_test {

inline const char* kVertex = R"(#version 450
layout(set=0,binding=0,std140) uniform FgValues{layout(offset=0) mat4 mvp;layout(offset=64) vec4 tint;layout(offset=80) vec2 target;layout(offset=88) float line;layout(offset=92) float turn;};
layout(set=0,binding=1,std430) readonly buffer FgBones{mat4 fgBones[];};
layout(location=0) in vec3 position;
layout(location=1) in vec4 skinIndex;
void main(){gl_Position=mvp*(fgBones[int(skinIndex.x)]*vec4(position,1.));gl_Position.y=-gl_Position.y;gl_Position.z=(gl_Position.z+gl_Position.w)*.5;}
)";
inline const char* kFragment = R"(#version 450
layout(set=0,binding=0,std140) uniform FgValues{layout(offset=0) mat4 mvp;layout(offset=64) vec4 tint;layout(offset=80) vec2 target;layout(offset=88) float line;layout(offset=92) float turn;};
layout(location=0) out vec4 color;
void main(){color=tint;}
)";

struct Parts {
    std::string              json;
    std::vector<std::uint8_t> bin;
    std::uint32_t            version = 1;
};

template <class T>
std::uint32_t put(std::vector<std::uint8_t>& bin, const std::vector<T>& v) {
    const auto at = static_cast<std::uint32_t>(bin.size());
    bin.resize(at + v.size() * sizeof(T));
    if (!v.empty()) std::memcpy(bin.data() + at, v.data(), v.size() * sizeof(T));
    while (bin.size() % 4) bin.push_back(0);
    return at;
}

inline std::string num(std::uint32_t v) { return std::to_string(v); }

inline Parts make_parts() {
    Parts p;
    auto& b = p.bin;
    const std::string vs = kVertex, fs = kFragment;
    const auto vat = put(b, std::vector<char>(vs.begin(), vs.end())), fat = put(b, std::vector<char>(fs.begin(), fs.end()));
    const auto pos = put(b, std::vector<float>{0, 0, 0, 1, 0, 0, 0, 1, 0});
    const auto joint = put(b, std::vector<float>{0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0});
    const auto index = put(b, std::vector<std::uint16_t>{0, 1, 2});
    std::vector<float> ident = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    std::vector<float> inv = ident;
    inv.insert(inv.end(), ident.begin(), ident.end());
    const auto inverse = put(b, inv);
    std::vector<float> values(24, 0.0f);
    values[16] = 0.25f; values[17] = 0.5f; values[18] = 0.75f; values[19] = 1; values[22] = 2;
    const auto block = put(b, values);
    // 骨 1 が、 1 秒で Z まわりに 90 度回る
    const auto rot = put(b, std::vector<std::int16_t>{0, 0, 0, 32767, 0, 0, 23170, 23170});
    const auto move = put(b, std::vector<float>{0, 1, 0, 0, 2, 0});
    const auto table = put(b, std::vector<float>{-9, 0, 9});
    p.json = "{\"format\":1,\"name\":\"probe\",\"tool\":\"test\",\"skipped\":[\"背景\"],"
        "\"bones\":[{\"name\":\"root\",\"parent\":-1,\"t\":[0,0,0],\"q\":[0,0,0,1],\"s\":[1,1,1]},"
        "{\"name\":\"tip\",\"parent\":0,\"t\":[0,1,0],\"q\":[0,0,0,1],\"s\":[1,1,1]}],"
        "\"skins\":[{\"bones\":[0,1],\"inv\":" + num(inverse) + "}],"
        "\"images\":[],"
        "\"programs\":[{\"vert\":[" + num(vat) + "," + num(static_cast<std::uint32_t>(vs.size())) + "],\"frag\":[" + num(fat) + "," + num(static_cast<std::uint32_t>(fs.size())) + "],"
        "\"size\":96,\"sys\":[[\"target\",80,2],[\"wind\",92,1]],\"images\":[],\"inputs\":[[\"position\",3],[\"skinIndex\",4]],"
        "\"gles\":{\"vert\":[" + num(vat) + ",12],\"frag\":[" + num(fat) + ",12],\"images\":[]}}],"
        "\"geoms\":[{\"verts\":3,\"attrs\":{\"position\":[" + num(pos) + ",\"f32\",3],\"skinIndex\":[" + num(joint) + ",\"f32\",4]},\"index\":[" + num(index) + ",2,3]}],"
        "\"draws\":[{\"name\":\"tri\",\"program\":0,\"geom\":0,\"skin\":0,\"values\":" + num(block) + ",\"images\":[],\"cull\":\"none\",\"blend\":0,\"write\":1,\"test\":1,\"order\":0,\"px\":[[88,2]],\"shadow\":{\"cull\":\"front\",\"dens\":0.5}}],"
        "\"tables\":[{\"kind\":\"view\",\"bone\":0,\"x\":[-90,90,3],\"y\":[0,0,1],\"width\":1,\"to\":[[0,[92]]],\"at\":" + num(table) + "}],"
        "\"clips\":[{\"name\":\"bend\",\"span\":1,\"loop\":0,\"frames\":2,\"rot\":[1],\"pos\":[1],\"rotAt\":" + num(rot) + ",\"posAt\":" + num(move) + "}],"
        "\"light\":{\"yaw\":34,\"pitch\":36,\"followCamera\":1},"
        "\"camera\":null,\"settings\":null,\"weather\":{\"rain\":1}}";
    return p;
}

inline std::vector<std::uint8_t> pack(const Parts& p) {
    std::string json = p.json;
    while (json.size() % 4) json += ' ';
    std::vector<std::uint8_t> out(16);
    const std::uint32_t head[3] = {p.version, static_cast<std::uint32_t>(json.size()), static_cast<std::uint32_t>(p.bin.size())};
    std::memcpy(out.data(), "EFIG", 4);
    std::memcpy(out.data() + 4, head, 12);
    out.insert(out.end(), json.begin(), json.end());
    out.insert(out.end(), p.bin.begin(), p.bin.end());
    return out;
}

inline std::vector<std::uint8_t> make_file() { return pack(make_parts()); }

/// 目次の文字を 1 か所だけ置き換えた物。
inline std::vector<std::uint8_t> with(const std::string& from, const std::string& to) {
    Parts p = make_parts();
    const std::size_t at = p.json.find(from);
    if (at == std::string::npos) return {};
    p.json.replace(at, from.size(), to);
    return pack(p);
}

}  // namespace figure_test
