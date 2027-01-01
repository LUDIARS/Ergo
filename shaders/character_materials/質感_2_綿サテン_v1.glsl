// ============================================================================
// キャラクター用プロシージャル質感 第2組: 綿の平織り・サテン (GLSL ES 3.00 / WebGL 2)
// ============================================================================
// 使い方:
//   このファイルをホストのフラグメントシェーダー内 (struct MatIn / MatOut の後) に
//   差し込んで使用してください。
//   各質感は #define により UV / トライプラナー投影を切り替えられます:
//     #define COTTON_USE_UV 1  // 1: m.uv を使用, 0: m.P / m.Nr による3方向投影
//     #define SATIN_USE_UV  1  // 1: m.uv を使用, 0: m.P / m.Nr による3方向投影
// ============================================================================

// ============================================================================
// 4. 綿の平織り (mat_cotton)
// 参考にした考え方:
//   - 1/1 平織り (Plain Weave) の縦糸・横糸交互交差プロファイル
//   - Estevez & Kulla (2017) Charlie 型の柔らかい布地エッジ散乱 (極めて控えめな綿毛感)
//   - Hoskins (Hash without Sine): sin を使わないモバイル安全な疑似乱数
//   - Triplanar Mapping: 立ち姿座標 (m.P, m.Nr) からの3方向ブレンド投影
// ============================================================================

#ifndef COTTON_USE_UV
#define COTTON_USE_UV 1
#endif

const float cotton_PI = 3.14159265;

float cotton_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float cotton_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = cotton_hash12(i);
  float b = cotton_hash12(i + vec2(1.0, 0.0));
  float c = cotton_hash12(i + vec2(0.0, 1.0));
  float d = cotton_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec3 cotton_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

float cotton_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.16, 0.46, ratio);
}

// 1/1 平織りパターン評価 (uv [m]: x = 横糸向き, y = 縦糸向き)
// 戻り値: x = 高さオフセット (平均 0), y = 糸の隙間・溝係数 (0..1),
//         z = 糸の太さ・明暗の微細むら (平均 0), w = 広域の自然な織りむら (平均 0)
vec4 cotton_eval_weave_2d(vec2 uv, float size_m, float px, float vary) {
  float pitch = max(size_m, 0.00018);        // 糸1本分のピッチ (初期値 0.55 mm)
  float slub_w = max(pitch * 12.0, 0.004);   // 糸の太さむらスケール (~6.6 mm)
  float macro_w = max(pitch * 48.0, 0.018);  // ゆるやかな布面の表情 (~26 mm)

  float aa_thread = cotton_aa_weight(px, pitch);
  float aa_slub   = cotton_aa_weight(px, slub_w);
  float aa_macro  = cotton_aa_weight(px, macro_w);

  vec2 cell_coord = uv / pitch;
  vec2 cid = floor(cell_coord);
  vec2 f = fract(cell_coord);

  // 縦糸 (cid.x 固定、y 方向にゆっくり変化) と横糸 (cid.y 固定、x 方向にゆっくり変化) の太さむら
  float warp_slub = (cotton_vnoise(vec2(cid.x * 0.73, uv.y / slub_w)) - 0.5) * 0.24 * clamp(vary, 0.0, 1.5) * aa_slub;
  float weft_slub = (cotton_vnoise(vec2(uv.x / slub_w, cid.y * 0.73 + 19.1)) - 0.5) * 0.24 * clamp(vary, 0.0, 1.5) * aa_slub;

  float warp_half_w = clamp(0.41 + warp_slub, 0.28, 0.49);
  float weft_half_w = clamp(0.41 + weft_slub, 0.28, 0.49);

  // 1/1 交互交差の偶奇 (0 = 縦糸が上, 1 = 横糸が上)
  float parity = mod(cid.x + cid.y, 2.0);
  float warp_top = 1.0 - parity;
  float weft_top = parity;

  // 糸の丸い断面 (中心 f=0.5 で最大 1、端で 0)
  float dx_warp = abs(f.x - 0.5) / max(warp_half_w, 0.1);
  float dy_weft = abs(f.y - 0.5) / max(weft_half_w, 0.1);
  float warp_cross = sqrt(max(1.0 - dx_warp * dx_warp, 0.0));
  float weft_cross = sqrt(max(1.0 - dy_weft * dy_weft, 0.0));

  // 交差時の浮き沈み (上に来る区間で膨らみ、下をくぐる区間で少し沈む)
  float arch_y = 0.5 + 0.5 * sin(f.y * cotton_PI);
  float arch_x = 0.5 + 0.5 * sin(f.x * cotton_PI);
  float warp_h = warp_cross * mix(0.48, 1.00, mix(1.0 - arch_y, arch_y, warp_top));
  float weft_h = weft_cross * mix(0.48, 1.00, mix(1.0 - arch_x, arch_x, weft_top));

  // 滑らかな最大値 (糸の交差境界がギザつかない)
  float weave_raw = max(warp_h, weft_h) + 0.06 * min(warp_h, weft_h);
  // 平均値 (~0.66) を引いてゼロ平均化
  float h_norm = (weave_raw - 0.66) * aa_thread;

  // 糸の隙間・谷 (白シャツが灰色にならないよう後段で浅く掛ける)
  float gap = clamp(1.0 - weave_raw, 0.0, 1.0) * aa_thread;

  // 糸ごとのわずかな明度差 (ゼロ平均なので白布の明るさを落とさない)
  float warp_tone = (cotton_hash12(vec2(cid.x, 7.1)) - 0.5) + warp_slub * 0.8;
  float weft_tone = (cotton_hash12(vec2(13.7, cid.y)) - 0.5) + weft_slub * 0.8;
  float thread_tone = mix(weft_tone, warp_tone, step(weft_h, warp_h)) * aa_thread;

  float macro_var = (cotton_vnoise(uv / macro_w) - 0.5) * aa_macro;
  return vec4(h_norm, gap, thread_tone, macro_var);
}

MatOut mat_cotton(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  float size_m = max(m.size, 0.05) * 0.001;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = cotton_safe_normalize(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = cotton_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = cotton_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  vec4 pat;
#if COTTON_USE_UV
  pat = cotton_eval_weave_2d(m.uv, size_m, px, vary);
#else
  vec3 Nr = cotton_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  vec4 px_pat = cotton_eval_weave_2d(m.P.zy, size_m, px, vary);
  vec4 py_pat = cotton_eval_weave_2d(m.P.xz, size_m, px, vary);
  vec4 pz_pat = cotton_eval_weave_2d(m.P.xy, size_m, px, vary);
  pat = px_pat * w.x + py_pat * w.y + pz_pat * w.z;
#endif

  float h_norm      = pat.x;
  float gap         = pat.y;
  float thread_tone = pat.z;
  float macro_var   = pat.w;

  // --- 高さ [m] ---
  // 繊細な平織りの凹凸 (~0.085 mm @ depth=1)。遠景で平らに収束
  o.h = h_norm * depth * 0.000085;

  // --- 地の色 (albedo) ---
  // 白いシャツが灰色に汚れないよう、振幅をごく控えめかつゼロ平均に維持
  float lum = dot(base, vec3(0.2126, 0.7152, 0.0722));
  // 明るい白布ほど暗転方向の揺らぎを抑え、清涼感を保つ
  float bright_guard = mix(1.0, 0.55, smoothstep(0.65, 0.95, lum));
  float tone_delta = (thread_tone * 0.045 + macro_var * 0.035) * vary * bright_guard;
  o.albedo = max(base * (1.0 + tone_delta), vec3(0.0));

  // --- 溝の暗さ (ao) ---
  // 白布が薄汚れないよう極めて清潔に抑える (depth=0 で必ず 1.0)
  float ao_drop = gap * depth * mix(0.08, 0.045, smoothstep(0.6, 0.95, lum));
  o.ao = clamp(1.0 - ao_drop, 0.89, 1.0);

  // --- つや・ふちの綿毛感 (spec) ---
  // つやはほとんど無く、角度が浅い縁だけごく柔らかなマット綿毛の散乱を載せる
  vec3 H = cotton_safe_normalize(L + V, N);
  float NdotL = clamp(dot(N, L), 0.0, 1.0);
  float NdotV = clamp(dot(N, V), 0.001, 1.0);
  float NdotH = clamp(dot(N, H), 0.0, 1.0);

  float eff_r = clamp(max(rough, 0.65), 0.65, 1.0);
  float a2 = eff_r * eff_r * eff_r * eff_r;
  float denom = (NdotH * NdotH) * (a2 - 1.0) + 1.0;
  float broad_d = a2 / max(cotton_PI * denom * denom, 1e-6);
  float soft_spec = broad_d * 0.018 * NdotL;

  // 極浅い布地エッジの産毛散乱 (Charlie 風の逆角度ソフトシーム)
  float sinV = sqrt(max(1.0 - NdotV * NdotV, 0.0));
  float fuzz = pow(sinV, 3.2) * (0.30 + 0.70 * smoothstep(-0.25, 0.8, dot(N, L))) * 0.075;
  vec3 sheen_col = mix(vec3(1.0), base + vec3(0.18), 0.45);

  o.spec = max(sheen_col * (soft_spec + fuzz) * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}

// ============================================================================
// 5. サテン・絹 (mat_satin)
// 参考にした考え方:
//   - Burley (2012) 異方性 GGX 分布 (幅広の絹光沢ローブへ調整)
//   - Sadeghi et al. (2013) 織布の異方性・地色寄りの透過散乱ハイライト
//   - Estevez & Kulla (2017) 布地の柔らかなエッジ光沢 (Sheen)
//   - Hoskins (Hash without Sine): モバイル安全な疑似乱数
//   - Triplanar Mapping: 立ち姿座標 (m.P, m.Nr) からの3方向ブレンド投影
// ============================================================================

#ifndef SATIN_USE_UV
#define SATIN_USE_UV 1
#endif

const float satin_PI = 3.14159265;

float satin_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float satin_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = satin_hash12(i);
  float b = satin_hash12(i + vec2(1.0, 0.0));
  float c = satin_hash12(i + vec2(0.0, 1.0));
  float d = satin_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec3 satin_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

float satin_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.16, 0.45, ratio);
}

// 朱子織り (5枚朱子風の長い浮き糸) のごく繊細な微細テクスチャ
// 織り目はほとんど見せず、接写時に絹糸の流れがわずかに分かる程度に抑える
vec3 satin_eval_micro_2d(vec2 uv, float size_m, float px) {
  float thread_w = max(size_m, 0.00012);       // 極めて細い絹糸ピッチ (初期値 0.25 mm)
  float drape_w  = max(size_m * 60.0, 0.015);  // 絹のゆるやかな光沢むら (~15 mm)

  float aa_thread = satin_aa_weight(px, thread_w);
  float aa_drape  = satin_aa_weight(px, drape_w);

  // 縦方向 (uv.y) に長く浮く絹糸の微細な筋
  float float_strand = sin((uv.x / thread_w) * 2.0 * satin_PI) * 0.5;
  // 5枚朱子のわずかな組織点 (ほとんど目立たない)
  vec2 cell = floor(uv / thread_w);
  float bind_phase = mod(cell.x * 2.0 + cell.y, 5.0);
  float bind_dip = (1.0 - step(0.5, bind_phase)) * 0.25;
  vec2 cf = fract(uv / thread_w) - 0.5;
  float bind_soft = exp(-dot(cf, cf) * 14.0) * bind_dip;

  float h_norm = (float_strand * 0.55 - (bind_soft - 0.03) * 0.45) * aa_thread;
  // 糸方向のわずかな流れ揺らぎ (光沢の帯に有機的な揺れを与える)
  float flow_n = (satin_vnoise(vec2(uv.x / (drape_w * 0.65), uv.y / (drape_w * 2.2))) - 0.5) * aa_drape;
  float slub_n = (satin_vnoise(vec2(uv.x / (thread_w * 3.5), uv.y / (thread_w * 35.0))) - 0.5) * aa_thread;

  return vec3(h_norm, flow_n, slub_n);
}

// 異方性 GGX 分布
float satin_d_ggx_aniso(float NdotH, float TdotH, float BdotH, float ax, float ay) {
  float a = TdotH / max(ax, 0.02);
  float b = BdotH / max(ay, 0.02);
  float d = a * a + b * b + NdotH * NdotH;
  return 1.0 / max(satin_PI * ax * ay * d * d, 1e-6);
}

// 異方性 Smith 可視性関数
float satin_v_smith_aniso(float NdotV, float NdotL, float TdotV, float BdotV, float TdotL, float BdotL, float ax, float ay) {
  float lv = NdotL * sqrt(max((ax * TdotV) * (ax * TdotV) + (ay * BdotV) * (ay * BdotV) + NdotV * NdotV, 1e-6));
  float ll = NdotV * sqrt(max((ax * TdotL) * (ax * TdotL) + (ay * BdotL) * (ay * BdotL) + NdotL * NdotL, 1e-6));
  return 0.5 / max(lv + ll, 1e-5);
}

MatOut mat_satin(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  float size_m = max(m.size, 0.05) * 0.001;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = satin_safe_normalize(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = satin_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = satin_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  vec3 fallback_t = (abs(N.y) < 0.95) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
  vec3 T_u = satin_safe_normalize(m.T - N * dot(m.T, N), satin_safe_normalize(cross(fallback_t, N), vec3(1.0, 0.0, 0.0)));
  vec3 B_v = satin_safe_normalize(cross(N, T_u), vec3(0.0, 1.0, 0.0));

  vec3 pat;
#if SATIN_USE_UV
  pat = satin_eval_micro_2d(m.uv, size_m, px);
#else
  vec3 Nr = satin_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  vec3 px_pat = satin_eval_micro_2d(m.P.zy, size_m, px);
  vec3 py_pat = satin_eval_micro_2d(m.P.xz, size_m, px);
  vec3 pz_pat = satin_eval_micro_2d(m.P.xy, size_m, px);
  pat = px_pat * w.x + py_pat * w.y + pz_pat * w.z;
#endif

  float h_norm = pat.x;
  float flow_n = pat.y;
  float slub_n = pat.z;

  // --- 高さ [m] ---
  // 織り目はほとんど見せない極めて浅い絹の微細凹凸 (~0.016 mm @ depth=1)
  o.h = h_norm * depth * 0.000016;

  // --- 地の色 (albedo) ---
  // 絹特有の深みのある発色を維持しつつ、ごく緩やかな流れむらのみ (ゼロ平均)
  float lum = dot(base, vec3(0.2126, 0.7152, 0.0722));
  vec3 chroma = base - vec3(lum);
  float v_mod = (flow_n * 0.07 + slub_n * 0.03) * vary;
  o.albedo = max(base * (1.0 + v_mod), vec3(0.0));

  // --- 溝の暗さ (ao) ---
  // 滑らかなサテンなのでほぼ 1.0 (depth=0 で必ず 1.0)
  o.ao = clamp(1.0 - max(-h_norm, 0.0) * depth * 0.03, 0.96, 1.0);

  // --- 帯のように流れる異方性サテン光沢 (spec) ---
  // 金属やビニールに見えないよう、最小粗さの下限を広めに保つ
  float base_r = clamp(mix(0.26, 0.88, rough) + flow_n * 0.04 * vary, 0.24, 0.95);
  // 糸向き (B_v) に沿って長く伸び、横幅も柔らかめな帯 (縦横比 約 2.6:1)
  float ax = clamp(base_r * 0.56, 0.14, 0.88);
  float ay = clamp(base_r * 1.48, 0.34, 1.00);

  // ごく微細な糸流れの揺らぎで帯の輪郭を有機的に
  vec3 T_flow = satin_safe_normalize(T_u + B_v * (flow_n * 0.16 * vary), T_u);
  vec3 B_flow = satin_safe_normalize(cross(N, T_flow), B_v);

  vec3 H = satin_safe_normalize(L + V, N);
  float NdotL_raw = dot(N, L);
  float NdotL = clamp(NdotL_raw, 0.0, 1.0);
  float NdotV = clamp(dot(N, V), 0.001, 1.0);
  float NdotH = clamp(dot(N, H), 0.0, 1.0);
  float VdotH = clamp(dot(V, H), 0.0, 1.0);

  float TdotH = dot(T_flow, H);
  float BdotH = dot(B_flow, H);
  float TdotV = dot(T_flow, V);
  float BdotV = dot(B_flow, V);
  float TdotL = dot(T_flow, L);
  float BdotL = dot(B_flow, L);

  // 主帯ローブ (幅広異方性 GGX)
  float D1 = satin_d_ggx_aniso(NdotH, TdotH, BdotH, ax, ay);
  float V1 = satin_v_smith_aniso(NdotV, max(NdotL, 0.001), TdotV, BdotV, TdotL, BdotL, ax, ay);
  // 副ローブ (さらに広い絹の柔らかい拡散光沢。ビニール的な硬いハイライトを防ぐ)
  float ax2 = clamp(ax * 1.65, 0.28, 1.0);
  float ay2 = clamp(ay * 1.35, 0.50, 1.0);
  float D2 = satin_d_ggx_aniso(NdotH, TdotH, BdotH, ax2, ay2);
  float V2 = satin_v_smith_aniso(NdotV, max(NdotL, 0.001), TdotV, BdotV, TdotL, BdotL, ax2, ay2);

  // 絹の誘電体フレネル (硬い鏡面反射にならないよう斜め上限を穏やかに)
  float F = 0.045 + 0.55 * pow(1.0 - VdotH, 4.0);
  // 絹繊維内部を通る色付き光沢: 地色を明るく鮮やかに混ぜ、白プラスチック感を防ぐ
  vec3 silk_tint = clamp(base * 1.25 + chroma * 0.35 + vec3(0.14 * max(lum, 0.12)), vec3(0.0), vec3(1.5));
  vec3 spec_col1 = mix(vec3(1.0), silk_tint, 0.52);
  vec3 spec_col2 = mix(vec3(1.0), silk_tint, 0.78);

  // 地平線付近でも絹の帯が途切れず滑らかに流れるよう穏やかな可視係数
  float wrap_vis = smoothstep(-0.15, 0.25, NdotL_raw);
  vec3 ribbon_spec = (spec_col1 * (D1 * V1 * 0.55) + spec_col2 * (D2 * V2 * 0.48))
                   * (0.35 + 0.65 * F) * max(NdotL, 0.08 * wrap_vis) * wrap_vis;

  // ふちに沿って流れる柔らかな絹の光沢 (向きを変えると帯のように動く)
  float grazing = pow(1.0 - NdotV, 2.6);
  float thread_align = 0.55 + 0.45 * abs(BdotV);
  float rim_light = 0.32 + 0.68 * smoothstep(-0.30, 0.75, NdotL_raw);
  vec3 sheen_rim = spec_col2 * grazing * thread_align * rim_light * 0.26;

  o.spec = max((ribbon_spec + sheen_rim) * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}
