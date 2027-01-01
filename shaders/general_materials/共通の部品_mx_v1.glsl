// ---- こちらで用意する struct と部品（ここから）----
struct MatIn {
  vec3 P;      // 立ち姿（動かす前）の位置 [m]。Y が上
  vec3 Nr;     // 立ち姿の法線（正規化済み）
  vec2 uv;     // 表面に沿った実寸 [m]。x = 横、y = 縦糸・木目・毛の流れの向き
  vec3 N;      // 今の法線（ワールド座標、正規化済み）
  vec3 T;      // uv.x が増える向き（ワールド座標、正規化済み）
  vec3 V;      // 表面からカメラへの向き（正規化済み）
  vec3 L;      // 表面から光への向き（正規化済み）
  vec3 base;   // 地の色（リニア）
  float px;    // 1画素が表面で何 m か
  float size;  // 模様の大きさ [mm]
  float depth; // 凹凸の強さ 0〜2
  float gloss; // つやの強さ 0〜1.5
  float rough; // 粗さ 0.05〜1
  float vary;  // 色むらの強さ 0〜1.5
};
struct MatOut {
  float h;     // 高さ [m]
  vec3 albedo; // 模様を入れた地の色（リニア）
  vec3 spec;   // つや、映り込み、ふちの光（リニア、影を掛ける前。影はこちらで掛ける）
  float ao;    // 溝の暗さ。1 = 暗くしない
  float alpha; // 透け具合。1 = 透けない
};
struct MatEx {  // 追加の入力
  vec3 sub;    // 2つ目の色（リニア）。x が負なら「2つ目の色の最初の値」を使う
  float time;  // 秒。0〜600 を繰り返す。止めた絵では 0
  float thick; // その場所の厚み [m]
  float edge;  // 出っ張った角 0〜1。角で 1、約10mm 離れて 0.5
  float cave;  // くぼみ、すき間 0〜1
};
struct MatAdd { // 追加の出力
  vec3 emit;   // 自分で光る色（リニア）
  vec3 trans;  // 裏から当たった光が表へ抜ける割合 0〜1
  vec3 tint;   // 後ろの景色に掛ける色
  vec2 bend;   // 後ろの景色をずらす量 [m]。x = m.T、y = cross(m.N, m.T) の向き
  float blur;  // 後ろの景色のぼけ 0〜1
};
struct MatLay { // 重ねる層のつまみ
  float amount; // 濃さ 0〜1
  float range;  // 範囲 0〜1。0 = どこにも無い、1 = 全面
  float scale;  // 模様の大きさ [mm]
  float soft;   // 境目のぼけ 0〜1
  float edge;   // -1〜1。プラス = 角に多い、マイナス = くぼみに多い
  float up;     // -1〜1。プラス = 上向きの面に多い、マイナス = 下向きの面に多い
  vec3 color;   // 層の色（リニア）
  int seed;     // 散らばり方の番号
};
MatEx mx_ex0() { return MatEx(vec3(-1.0), 0.0, 0.002, 0.0, 0.0); }
MatAdd mx_add0() { return MatAdd(vec3(0.0), vec3(0.0), vec3(1.0), vec2(0.0), 0.0); }
vec3 mx_safe(vec3 v, vec3 f) { float d = dot(v, v); return d < 1e-12 ? f : v * inversesqrt(d); }
// 周期 period [m] の模様を見せる割合。1 = そのまま、0 = 平均の値にする
float mx_fade(float px, float period) { return 1.0 - smoothstep(0.16, 0.46, px / max(period, 1e-6)); }
// 乱数 0〜1。升の番号（整数）と種 s から作る
float mx_hash(ivec3 i, int s) {
  uvec3 q = uvec3(i) * uvec3(1597334673u, 3812015801u, 2798796415u);
  uint n = (q.x ^ q.y ^ q.z) + uint(s + 1) * 2654435769u;
  n = (n ^ (n >> 15)) * 2246822519u; n = (n ^ (n >> 13)) * 3266489917u;
  return float((n ^ (n >> 16)) >> 8) / 16777216.0;
}
float mx_hash(ivec2 i, int s) { return mx_hash(ivec3(i, 0), s); }
// なめらかな乱数 0〜1（平均 0.5）。升1つが p の 1
float mx_noise(vec2 p, int s) {
  vec2 f = fract(p); ivec2 i = ivec2(floor(p)); f = f * f * (3.0 - 2.0 * f);
  return mix(mix(mx_hash(i, s), mx_hash(i + ivec2(1, 0), s), f.x),
             mix(mx_hash(i + ivec2(0, 1), s), mx_hash(i + ivec2(1, 1), s), f.x), f.y);
}
float mx_noise(vec3 p, int s) {   // 立体の乱数。m.P をそのまま入れられるので、3方向の投影が要らない
  vec3 f = fract(p); ivec3 i = ivec3(floor(p)); f = f * f * (3.0 - 2.0 * f); ivec2 o = ivec2(1, 0);
  return mix(mix(mix(mx_hash(i, s), mx_hash(i + o.xyy, s), f.x), mix(mx_hash(i + o.yxy, s), mx_hash(i + o.xxy, s), f.x), f.y),
             mix(mix(mx_hash(i + o.yyx, s), mx_hash(i + o.xyx, s), f.x), mix(mx_hash(i + o.yxx, s), mx_hash(i + o.xxx, s), f.x), f.y), f.z);
}
// 4段重ねの乱数 0〜1（平均 0.5）。w = 1画素が p の上でいくつか（例: m.px / 周期）。細かい段から順に、自動で平均へ消える
float mx_fbm(vec2 p, float w, int s) {
  float v = 0.5, a = 0.5333;
  for (int i = 0; i < 4; i++) { v += a * (mx_noise(p, s + i) - 0.5) * mx_fade(w, 1.0); p = mat2(0.8, -0.6, 0.6, 0.8) * p * 2.03 + 17.1; w *= 2.03; a *= 0.5; }
  return v;
}
float mx_fbm(vec3 p, float w, int s) {
  float v = 0.5, a = 0.5333;
  for (int i = 0; i < 4; i++) { v += a * (mx_noise(p, s + i) - 0.5) * mx_fade(w, 1.0); p.xy = mat2(0.8, -0.6, 0.6, 0.8) * p.xy; p = p.yzx * 2.03 + 17.1; w *= 2.03; a *= 0.5; }
  return v;
}
// 不ぞろいな粒。x = 中心までの距離、y = 2番目に近い中心との差（0 = 境、中ほど大きい）、z = 粒ごとの乱数
vec3 mx_cell(vec2 p, int s) {
  ivec2 b = ivec2(floor(p)); float d1 = 9.0, d2 = 9.0, id = 0.0;
  for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
    ivec2 c = b + ivec2(i, j);
    float d = length(vec2(c) + 0.5 + (vec2(mx_hash(c, s), mx_hash(c, s + 1)) - 0.5) * 0.76 - p);
    if (d < d1) { d2 = d1; d1 = d; id = mx_hash(c, s + 2); } else if (d < d2) { d2 = d; }
  }
  return vec3(d1, d2 - d1, id);
}
// 3方向の投影の重み。平らな面では1つだけが 1、ほかは 0 になる
vec3 mx_tri(vec3 Nr) { vec3 w = max(abs(mx_safe(Nr, vec3(0.0, 0.0, 1.0))) - 0.2, 0.0); w *= w; w *= w; return w / (w.x + w.y + w.z); }
// 3方向の投影の座標 [m]。k = 0、1、2 が、重みの x、y、z に当たる。外から見て x は右、y は上（床では奥行き）
vec2 mx_plane(MatIn m, int k) {
  return k == 0 ? vec2(m.Nr.x < 0.0 ? m.P.z : -m.P.z, m.P.y) : k == 1 ? vec2(m.Nr.y < 0.0 ? m.P.x : -m.P.x, m.P.z) : vec2(m.Nr.z < 0.0 ? -m.P.x : m.P.x, m.P.y);
}
// 値 s が表面の上で増える向きと速さ（ワールド座標）。mx_Pw は今の位置（ワールド座標）の varying
vec3 mx_grad(vec3 N, float s) {
  vec3 a = dFdx(mx_Pw), b = dFdy(mx_Pw), r = cross(b, N); float d = dot(a, r);
  return abs(d) < 1e-14 ? vec3(0.0) : (dFdx(s) * r + dFdy(s) * cross(N, a)) / d;
}
// 高さ h [m] で傾けた法線。つやはこの法線で計算する
vec3 mx_bump(vec3 N, float h) { vec3 g = mx_grad(N, h); return normalize(N - g * min(1.0, 1.5 / max(length(g), 1e-4))); }
// 3方向の投影の時の、模様の y が増える向き（木目、毛、磨き筋の向き）。w = mx_tri の結果
vec3 mx_flow(MatIn m, vec3 w) {
  vec3 f = mx_grad(m.N, m.P.y) * (w.x + w.z) + mx_grad(m.N, m.P.z) * w.y;
  return mx_safe(f - m.N * dot(f, m.N), mx_safe(cross(m.N, m.T), vec3(0.0, 1.0, 0.0)));
}
// 1つの光のつや。f0 = 正面の反射率（布、木、樹脂、石は 0.04）
float mx_ggx(vec3 N, vec3 V, vec3 L, float rough, float f0) {
  vec3 H = mx_safe(V + L, N); float a = max(rough * rough, 0.003), a2 = a * a;
  float nl = max(dot(N, L), 0.0), nv = max(dot(N, V), 0.02), nh = max(dot(N, H), 0.0), k = nh * nh * (a2 - 1.0) + 1.0;
  float f = f0 + (1.0 - f0) * pow(1.0 - clamp(dot(V, H), 0.0, 1.0), 5.0);
  return f * nl * a2 / (k * k) * 0.5 / max(nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2), 1e-4);
}
// 映り込みの強さ。mx_env に掛ける。nv = max(dot(N, V), 0.0)
float mx_fres(float nv, float rough, float f0) { return f0 + (max(1.0 - rough, f0) - f0) * pow(1.0 - clamp(nv, 0.0, 1.0), 5.0); }
// 映り込みの代わり。空、床、光の向きにある大きな照明。R = reflect(-V, N)。rough が大きいほどぼける
vec3 mx_env(vec3 R, vec3 L, float rough) {
  float k = mix(0.03, 0.8, rough);
  vec3 c = mix(vec3(0.20, 0.19, 0.18), vec3(0.50, 0.55, 0.62), smoothstep(-k, k, R.y));
  return c + vec3(1.0, 0.97, 0.92) * smoothstep(0.86 - k * 0.8, 0.90 + k * 0.5, dot(R, L)) * mix(2.2, 0.35, sqrt(rough));
}
// 重ねる層が付く割合 0〜1。n = 0〜1 の模様（平均 0.5）、f = その模様の mx_fade。遠くでは付いた量の平均に近づく
float mx_cover(MatIn m, MatEx e, MatLay k, float n, float f) {
  float b = 0.6 * (abs(k.edge) + abs(k.up)), w = mix(0.02, 0.35, k.soft);
  float v = 0.6 * k.edge * (e.edge - e.cave) + 0.6 * k.up * mx_safe(m.Nr, vec3(0.0, 1.0, 0.0)).y;
  v -= mix(1.0 + b + w, -b - w, clamp(k.range, 0.0, 1.0));
  return clamp(k.amount, 0.0, 1.0) * mix(clamp(v + 1.0, 0.0, 1.0), smoothstep(-w, w, v + smoothstep(0.2, 0.8, n)), f);
}
// ---- こちらで用意する struct と部品（ここまで）----
