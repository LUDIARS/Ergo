// ============================================================================
// キャラクター用プロシージャル質感 第3組: 虹彩・眼鏡 (GLSL ES 3.00 / WebGL 2)
// ============================================================================
// 使い方:
//   このファイルをホストのフラグメントシェーダー内 (struct MatIn / MatOut の後) に
//   差し込んで使用してください。
//   各質感は #define により UV / トライプラナー投影を切り替えられます:
//     #define IRIS_USE_UV          1
//     #define GLASSES_RESIN_USE_UV 1
//     #define GLASSES_WIRE_USE_UV  1
//     #define LENS_USE_UV          1
// ============================================================================

// ============================================================================
// 6. 虹彩 (mat_iris)
// 仕様:
//   - m.uv は虹彩の中心が (0,0)、ふちが半径 1 の円。m.T は顔の右向き。
//   - 白いハイライト点(キャッチライト)は別部品で付けるため入れない。
// 参考にした考え方:
//   - 角膜屈折・奥行き視差 (Corneal Refraction Parallax, Lefohn / Jimenez Eye Rendering)
//   - 極座標の周期補間によるシームレス放射繊維パターン
//   - Hoskins (Hash without Sine): モバイル安全な疑似乱数
// ============================================================================

#ifndef IRIS_USE_UV
#define IRIS_USE_UV 1
#endif

const float iris_PI = 3.14159265;
const float iris_TAU = 6.28318530;

float iris_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float iris_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = iris_hash12(i);
  float b = iris_hash12(i + vec2(1.0, 0.0));
  float c = iris_hash12(i + vec2(0.0, 1.0));
  float d = iris_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

// 角度方向 [0..period_n) で継ぎ目の出ない周期ノイズ
float iris_periodic_noise(float ang_01, float radial, float period_n) {
  float x = ang_01 * period_n;
  float ix0 = mod(floor(x), period_n);
  float ix1 = mod(ix0 + 1.0, period_n);
  float fx = fract(x);
  float ux = fx * fx * (3.0 - 2.0 * fx);

  float iy0 = floor(radial);
  float iy1 = iy0 + 1.0;
  float fy = fract(radial);
  float uy = fy * fy * (3.0 - 2.0 * fy);

  float a = iris_hash12(vec2(ix0, iy0));
  float b = iris_hash12(vec2(ix1, iy0));
  float c = iris_hash12(vec2(ix0, iy1));
  float d = iris_hash12(vec2(ix1, iy1));
  return mix(mix(a, b, ux), mix(c, d, ux), uy);
}

vec3 iris_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

float iris_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.16, 0.46, ratio);
}

MatOut mat_iris(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  // m.size は虹彩の直径 [mm] (初期値 12.0 mm -> 半径 6.0 mm)
  float iris_diam_m = max(m.size, 2.0) * 0.001;
  float iris_rad_m  = iris_diam_m * 0.5;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = iris_safe_normalize(m.N, vec3(0.0, 0.0, 1.0));
  vec3 V = iris_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = iris_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  // m.T = 顔の右向き、B_up = 顔の上向き
  vec3 fallback_t = (abs(N.x) < 0.95) ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
  vec3 T_right = iris_safe_normalize(m.T - N * dot(m.T, N), iris_safe_normalize(cross(fallback_t, N), vec3(1.0, 0.0, 0.0)));
  vec3 B_up    = iris_safe_normalize(cross(N, T_right), vec3(0.0, 1.0, 0.0));

  vec2 uv;
#if IRIS_USE_UV
  uv = m.uv;
#else
  // UV 無し部品向け: 立ち姿座標 m.P の正面平面射影を虹彩半径で正規化
  vec3 Nr = iris_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  vec2 proj = m.P.zy * w.x + m.P.xz * w.y + m.P.xy * w.z;
  uv = proj / max(iris_rad_m, 0.002);
#endif

  // 正規化UV空間での1画素サイズ (エッジのアンチエイリアス幅)
  float px_uv = px / max(iris_rad_m, 0.001);
  float edge_aa = clamp(px_uv * 1.15, 0.012, 0.14);

  // --- 見る向きに合わせた瞳孔・虹彩の奥行き視差 ---
  float NdotV = clamp(dot(N, V), 0.12, 1.0);
  vec2 v_local = vec2(dot(V, T_right), dot(V, B_up));
  // 角膜の屈折率 (~1.336) を考慮した穏やかな奥行きシフト
  float r_surf = length(uv);
  float bowl_mask = clamp(1.0 - r_surf * r_surf, 0.0, 1.0);
  float parallax_scale = (0.14 * depth) / (NdotV + 0.42);
  vec2 uv_iris  = uv - v_local * (parallax_scale * 0.65 * bowl_mask);
  vec2 uv_pupil = uv - v_local * (parallax_scale * 1.15 * bowl_mask);

  float r = length(uv_iris);
  float r_p = length(uv_pupil);

  // 極座標 (角度 0..1、継ぎ目なし)
  float ang = atan(uv_iris.y, uv_iris.x);
  float ang01 = fract(ang / iris_TAU + 1.0);

  // 放射筋の物理円周周期を計算して距離・中心付近のちらつきを防止
  float circ_m = max(iris_TAU * max(r, 0.18) * iris_rad_m, 0.0005);
  float n_coarse = 28.0;
  float n_fine   = 72.0;
  float aa_coarse = iris_aa_weight(px, circ_m / n_coarse);
  float aa_fine   = iris_aa_weight(px, circ_m / n_fine);
  float aa_ring   = iris_aa_weight(px, iris_rad_m * 0.14);

  // 中心から外へ走る細い放射状の筋 (2層合成)
  float f_coarse = (iris_periodic_noise(ang01, r * 3.2, n_coarse) - 0.5) * aa_coarse;
  float f_fine   = (iris_periodic_noise(ang01, r * 6.5 + 11.3, n_fine) - 0.5) * aa_fine;
  // わずかな花弁状(コラレット)の輪郭
  float col_r = 0.48 + (iris_periodic_noise(ang01, 1.5, 16.0) - 0.5) * 0.07 * aa_coarse;
  float collarette = exp(-pow((r - col_r) / 0.085, 2.0)) * aa_ring;

  float fiber_sig = f_coarse * 0.58 + f_fine * 0.42;

  // --- 領域マスク ---
  // 1. 暗い瞳孔 (中心 0..0.33、視差付き座標 r_p を使用)
  float pupil_r = 0.32;
  float pupil_mask = 1.0 - smoothstep(pupil_r - edge_aa, pupil_r + edge_aa, r_p);

  // 2. 濃いふち (輪部リムリング: r ≈ 0.80..1.00)
  float limbus = smoothstep(0.76 - edge_aa * 0.5, 0.96, r_surf);
  float outer_rim = smoothstep(0.92, 1.0 + edge_aa, r_surf);

  // 3. 上は暗く、下は明るくするアニメ調の明暗グラデーション
  // uv_iris.y > 0 が上、< 0 が下
  float y_grad = clamp(uv_iris.y, -1.0, 1.0);
  float upper_dark = smoothstep(-0.08, 0.72, y_grad);
  float lower_glow = smoothstep(0.18, -0.78, y_grad) * smoothstep(0.28, 0.52, r) * (1.0 - smoothstep(0.78, 0.96, r));
  // 下側の三日月状コースティクス帯 (白い点ではなく虹彩内部の柔らかな発色光)
  float lower_crescent = pow(max(lower_glow, 0.0), 1.35) * (0.75 + 0.25 * (1.0 - abs(uv_iris.x)));

  // --- 地の色 (albedo) ---
  // すべて m.base から派生させ、固有の色を決め打ちしない
  float lum = dot(base, vec3(0.2126, 0.7152, 0.0722));
  vec3 chroma = base - vec3(lum);

  // 基本虹彩: 放射筋 + コラレットで繊細な濃淡
  vec3 iris_col = base * (1.0 + fiber_sig * (0.42 * vary) + collarette * 0.16 * vary);
  // 筋の明るい部分で彩度をわずかに引き上げ
  iris_col += chroma * (fiber_sig * 0.25 * vary);

  // 上部を落ち着かせ、下部を透明感のある明るい同系色へ
  vec3 upper_col = iris_col * mix(0.42, 0.55, 1.0 - clamp(vary, 0.0, 1.0) * 0.4);
  vec3 lower_col = iris_col * 1.42 + max(chroma, vec3(0.0)) * 0.25 + vec3(0.08 * max(lum, 0.15));
  iris_col = mix(iris_col, upper_col, upper_dark * 0.72);
  iris_col = mix(iris_col, lower_col, lower_crescent * 0.65);

  // 濃いふち (輪部)
  vec3 limbus_col = base * 0.20;
  iris_col = mix(iris_col, limbus_col, clamp(limbus * 0.85 + outer_rim * 0.15, 0.0, 1.0));

  // 暗い瞳孔 (純黒ではなく base の極めて深い暗色)
  vec3 pupil_col = base * 0.035;
  iris_col = mix(iris_col, pupil_col, pupil_mask);

  o.albedo = max(iris_col, vec3(0.0));

  // --- 高さ [m] ---
  // 放射繊維のわずかな凹凸 (瞳孔と輪部では滑らかに 0 へ)
  float iris_zone = (1.0 - pupil_mask) * (1.0 - limbus);
  float h_norm = (fiber_sig * 0.75 + (collarette - 0.12) * 0.35) * iris_zone;
  o.h = h_norm * depth * 0.00009;

  // --- 溝の暗さ (ao) ---
  float ao_drop = (clamp(-fiber_sig, 0.0, 1.0) * 0.18 * iris_zone + limbus * 0.12) * depth;
  o.ao = clamp(1.0 - ao_drop, 0.78, 1.0);

  // --- つや (spec) ---
  // 白い光の点(キャッチライト)は入れない。
  // 下側の柔らかな内部散乱光(コースティクス)と、角膜縁の極わずかな潤みのみ
  float light_wrap = 0.45 + 0.55 * smoothstep(-0.3, 0.7, dot(N, L));
  vec3 inner_caustic = max(lower_col - iris_col * 0.45, vec3(0.0)) * lower_crescent * 0.28 * (1.0 - pupil_mask);
  // 粗さに応じて内部散乱の鮮明さを穏やかに調整
  float clarity = mix(1.0, 0.45, rough);
  float edge_moisture = pow(1.0 - NdotV, 4.2) * (1.0 - outer_rim) * 0.06;
  vec3 moist_col = mix(base, vec3(max(lum, 0.3)), 0.5) * edge_moisture;

  o.spec = max((inner_caustic * clarity * light_wrap + moist_col) * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}

// ============================================================================
// 7a. 眼鏡フレーム: 樹脂 (mat_glasses_resin)
// 参考にした考え方:
//   - クリアコート誘電体 GGX + Schlick フレネル (アセテート/樹脂の艶)
//   - 薄肉エッジ透過・表面下散乱近似 (ふちが少し透けて明るくなる表現)
//   - Hoskins (Hash without Sine) / Triplanar Mapping
// ============================================================================

#ifndef GLASSES_RESIN_USE_UV
#define GLASSES_RESIN_USE_UV 1
#endif

const float glasses_resin_PI = 3.14159265;

float glasses_resin_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float glasses_resin_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = glasses_resin_hash12(i);
  float b = glasses_resin_hash12(i + vec2(1.0, 0.0));
  float c = glasses_resin_hash12(i + vec2(0.0, 1.0));
  float d = glasses_resin_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec3 glasses_resin_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

float glasses_resin_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.16, 0.46, ratio);
}

vec2 glasses_resin_eval_2d(vec2 uv, float size_m, float px) {
  float grain_w = max(size_m, 0.0002);
  float swirl_w = max(size_m * 14.0, 0.004);
  float aa_g = glasses_resin_aa_weight(px, grain_w);
  float aa_s = glasses_resin_aa_weight(px, swirl_w);
  // 樹脂の微細な磨き揺らぎ + 透明樹脂内部の穏やかな濃淡
  float micro_h = (glasses_resin_vnoise(uv / grain_w) - 0.5) * aa_g;
  float resin_var = (glasses_resin_vnoise(vec2(uv.x / (swirl_w * 2.2), uv.y / swirl_w)) - 0.5) * aa_s;
  return vec2(micro_h, resin_var);
}

float glasses_resin_d_ggx(float NdotH, float alpha) {
  float a2 = alpha * alpha;
  float d = (NdotH * NdotH) * (a2 - 1.0) + 1.0;
  return a2 / max(glasses_resin_PI * d * d, 1e-6);
}

float glasses_resin_v_smith(float NdotV, float NdotL, float alpha) {
  float k = alpha * 0.5;
  float gv = NdotV / max(NdotV * (1.0 - k) + k, 1e-5);
  float gl = NdotL / max(NdotL * (1.0 - k) + k, 1e-5);
  return gv * gl / max(4.0 * NdotV * NdotL, 1e-5);
}

MatOut mat_glasses_resin(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  float size_m = max(m.size, 0.05) * 0.001;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = glasses_resin_safe_normalize(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = glasses_resin_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = glasses_resin_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  vec2 pat;
#if GLASSES_RESIN_USE_UV
  pat = glasses_resin_eval_2d(m.uv, size_m, px);
#else
  vec3 Nr = glasses_resin_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  vec2 px_p = glasses_resin_eval_2d(m.P.zy, size_m, px);
  vec2 py_p = glasses_resin_eval_2d(m.P.xz, size_m, px);
  vec2 pz_p = glasses_resin_eval_2d(m.P.xy, size_m, px);
  pat = px_p * w.x + py_p * w.y + pz_p * w.z;
#endif

  // 極浅い艶出し面の微細凹凸 (~0.008 mm)
  o.h = pat.x * depth * 0.000008;

  // 地の色: 半透明樹脂らしい深い発色 + ごく穏やかなアセテート濃淡
  float lum = dot(base, vec3(0.2126, 0.7152, 0.0722));
  vec3 chroma = base - vec3(lum);
  o.albedo = max(base * (1.0 + pat.y * 0.14 * vary), vec3(0.0));
  o.ao = 1.0;

  // --- つや + ふちの透け感 (spec) ---
  vec3 H = glasses_resin_safe_normalize(L + V, N);
  float NdotL_raw = dot(N, L);
  float NdotL = clamp(NdotL_raw, 0.0, 1.0);
  float NdotV = clamp(dot(N, V), 0.001, 1.0);
  float NdotH = clamp(dot(N, H), 0.0, 1.0);
  float VdotH = clamp(dot(V, H), 0.0, 1.0);

  // 樹脂の誘電体フレネル (IOR ≈ 1.5 -> F0 = 0.04)
  float F_dir = 0.04 + 0.96 * pow(1.0 - VdotH, 5.0);
  float F_env = 0.04 + 0.96 * pow(1.0 - NdotV, 5.0);
  float alpha = clamp(rough * rough, 0.012, 1.0);

  float D = glasses_resin_d_ggx(NdotH, alpha);
  float Vis = glasses_resin_v_smith(NdotV, max(NdotL, 0.001), alpha);
  vec3 spec_direct = vec3(1.0) * (D * Vis * F_dir * NdotL) * 1.15;

  // 樹脂表面の滑らかな環境映り込み (空・床の簡易帯)
  vec3 R = reflect(-V, N);
  float sky_b = smoothstep(-0.15 - rough * 0.4, 0.25 + rough * 0.4, R.y);
  vec3 env_simple = mix(vec3(0.14, 0.14, 0.16), vec3(0.85, 0.88, 0.94), sky_b);
  vec3 spec_env = env_simple * F_env * (1.0 - rough * 0.55) * 0.55;

  // ふちが少し透けて明るくなる透過散乱 (m.base の彩度・明度を引き出した色)
  float thin_edge = pow(1.0 - NdotV, 2.35);
  float back_wrap = 0.35 + 0.65 * smoothstep(-0.45, 0.65, NdotL_raw);
  // 透過光は m.base を鮮やかに明るく抜けた色にする (固有色を混ぜない)
  vec3 trans_col = clamp(pow(max(base, vec3(1e-4)), vec3(0.72)) * 1.35 + max(chroma, vec3(0.0)) * 0.55, vec3(0.0), vec3(1.8));
  vec3 edge_glow = trans_col * thin_edge * back_wrap * (0.42 + 0.15 * clamp(vary, 0.0, 1.5));

  o.spec = max((spec_direct + spec_env + edge_glow) * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}

// ============================================================================
// 7b. 眼鏡フレーム: 細い金属枠 (mat_glasses_wire)
// 仕様:
//   - 直径 1mm 前後の細い金の枠。細くても光が途切れてちらつかないようにする。
// 参考にした考え方:
//   - Kaplanyan & Hill (2016) / Toksvig 幾何スペキュラ・アンチエイリアシング
//     (曲率半径と画面空間法線微分 dFdx/dFdy から最小粗さを自動補償)
//   - Cook-Torrance GGX + Schlick 導体フレネル + 連続帯スタジオ反射
// ============================================================================

#ifndef GLASSES_WIRE_USE_UV
#define GLASSES_WIRE_USE_UV 1
#endif

const float glasses_wire_PI = 3.14159265;

float glasses_wire_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float glasses_wire_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = glasses_wire_hash12(i);
  float b = glasses_wire_hash12(i + vec2(1.0, 0.0));
  float c = glasses_wire_hash12(i + vec2(0.0, 1.0));
  float d = glasses_wire_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec3 glasses_wire_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

float glasses_wire_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.15, 0.44, ratio);
}

float glasses_wire_d_ggx(float NdotH, float alpha) {
  float a2 = alpha * alpha;
  float d = (NdotH * NdotH) * (a2 - 1.0) + 1.0;
  return a2 / max(glasses_wire_PI * d * d, 1e-6);
}

float glasses_wire_v_smith(float NdotV, float NdotL, float alpha) {
  float k = alpha * 0.5;
  float gv = NdotV / max(NdotV * (1.0 - k) + k, 1e-5);
  float gl = NdotL / max(NdotL * (1.0 - k) + k, 1e-5);
  return gv * gl / max(4.0 * NdotV * NdotL, 1e-5);
}

MatOut mat_glasses_wire(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  // m.size はワイヤー直径 [mm] (初期値 1.0 mm)
  float wire_diam_m = max(m.size, 0.2) * 0.001;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = glasses_wire_safe_normalize(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = glasses_wire_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = glasses_wire_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  // ごく細かい引き抜き磨き筋 (ワイヤー長手方向。遠景では完全に 0 へ)
  float brush_w = max(wire_diam_m * 0.18, 0.00008);
  float aa_brush = glasses_wire_aa_weight(px, brush_w);
  float brush_n;
#if GLASSES_WIRE_USE_UV
  brush_n = (glasses_wire_vnoise(vec2(m.uv.x / (brush_w * 16.0), m.uv.y / brush_w)) - 0.5) * aa_brush;
#else
  vec3 Nr = glasses_wire_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  float bx = glasses_wire_vnoise(vec2(m.P.z / (brush_w * 16.0), m.P.y / brush_w)) - 0.5;
  float by = glasses_wire_vnoise(vec2(m.P.x / (brush_w * 16.0), m.P.z / brush_w)) - 0.5;
  float bz = glasses_wire_vnoise(vec2(m.P.x / (brush_w * 16.0), m.P.y / brush_w)) - 0.5;
  brush_n = (bx * w.x + by * w.y + bz * w.z) * aa_brush;
#endif

  o.h = brush_n * depth * 0.000009;
  o.ao = 1.0;

  // 金属拡散成分 (gloss=0 でも破綻しないよう滑らかに遷移)
  float metallic_vis = smoothstep(0.0, 0.35, gloss);
  o.albedo = base * mix(0.22, 0.07, metallic_vis) * (1.0 + brush_n * 0.05 * vary);

  // --- 細い枠でも光が途切れてちらつかない幾何スペキュラ AA ---
  // 1) 直径 wire_diam_m に対する 1 画素の被覆比から曲率分散を推定
  float curv_ratio = clamp(px / max(wire_diam_m * 0.75, 1e-4), 0.0, 1.5);
  // 2) 画面空間の法線微分 (実メッシュで細く曲がった箇所を自動検出)
  vec3 dNdx = dFdx(N);
  vec3 dNdy = dFdy(N);
  float normal_var = clamp(max(dot(dNdx, dNdx), dot(dNdy, dNdy)), 0.0, 1.0);

  // 細くなるほど粗さを滑らかに広げてハイライトの点滅・途切れを防ぐ
  float aa_r2 = clamp(curv_ratio * curv_ratio * 0.24 + normal_var * 0.65, 0.0, 0.58);
  float eff_rough = clamp(sqrt(rough * rough + aa_r2), 0.14, 0.90);
  float alpha = eff_rough * eff_rough;

  vec3 H = glasses_wire_safe_normalize(L + V, N);
  float NdotL = clamp(dot(N, L), 0.0, 1.0);
  float NdotV = clamp(dot(N, V), 0.001, 1.0);
  float NdotH = clamp(dot(N, H), 0.0, 1.0);
  float VdotH = clamp(dot(V, H), 0.0, 1.0);

  vec3 F0 = clamp(base * 0.96, vec3(0.04), vec3(0.99));
  vec3 F_dir = F0 + (max(vec3(1.0 - eff_rough * 0.5), F0) - F0) * pow(1.0 - VdotH, 5.0);
  vec3 F_env = F0 + (max(vec3(1.0 - eff_rough * 0.5), F0) - F0) * pow(1.0 - NdotV, 5.0);

  float D = glasses_wire_d_ggx(NdotH, alpha);
  float Vis = glasses_wire_v_smith(NdotV, max(NdotL, 0.001), alpha);
  vec3 spec_direct = F_dir * (D * Vis * NdotL) * 0.95;

  // 途切れにくい滑らかなスタジオ環境反射 (広い帯状ライト + 空・床)
  vec3 R = reflect(-V, N);
  float blur = mix(0.08, 0.62, alpha);
  float hemi = smoothstep(-blur, blur, R.y);
  vec3 env = mix(vec3(0.18, 0.18, 0.20), vec3(0.84, 0.88, 0.95), hemi);
  // 上半分の広い帯状照明 (細い枠でも角度を問わず安定してキラッと光る)
  float band = exp(-pow((R.y - 0.52) / max(0.24 + blur * 0.65, 0.18), 2.0));
  float key_lobe = pow(clamp(dot(R, L), 0.0, 1.0), mix(14.0, 2.5, eff_rough));
  env += vec3(1.02, 1.00, 0.98) * (band * 0.95 + key_lobe * 0.70);

  // 細いワイヤーが遠景で暗く沈まないよう、AA 補償量に応じて安定した連続光沢を補う
  float wire_steady = 0.72 + 0.28 * smoothstep(0.0, 0.5, curv_ratio);
  vec3 spec_env = env * F_env * (1.0 - eff_rough * 0.22) * wire_steady;

  o.spec = max((spec_direct + spec_env) * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}

// ============================================================================
// 7c. 眼鏡レンズ (mat_lens)
// 仕様:
//   - ほぼ透明な板。斜めの薄い映り込みと、ごく薄い反射防止(AR)の色のみ。
//   - 目が見えることを優先し、正面 (NdotV ≈ 1) で alpha <= 0.12。
// 参考にした考え方:
//   - Schlick 誘電体フレネル (ガラス IOR ≈ 1.5)
//   - 単層薄膜干渉の簡易近似 (AR コーティングの淡い緑〜青紫シフト)
// ============================================================================

#ifndef LENS_USE_UV
#define LENS_USE_UV 1
#endif

const float lens_PI = 3.14159265;

float lens_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

vec3 lens_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

MatOut mat_lens(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);

  vec3 N = lens_safe_normalize(m.N, vec3(0.0, 0.0, 1.0));
  vec3 V = lens_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = lens_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  // 光学レンズのため表面は平坦・AO 無し
  o.h = 0.0;
  o.ao = 1.0;

  // ごく薄いレンズ透過色 (目がはっきり見えるよう極低濃度)
  o.albedo = base * 0.10;

  float NdotV = clamp(dot(N, V), 0.001, 1.0);
  float grazing = 1.0 - NdotV;
  // 斜めになるほど増えるガラス反射 (正面は AR コートにより極めて低い)
  float fresnel_oblique = pow(grazing, 3.2);
  float fresnel_sharp   = pow(grazing, 5.0);

  // --- ごく薄い反射防止(AR)コートの色 (薄膜干渉の簡易近似) ---
  // 正面〜中角では淡い緑寄り、斜めでは青〜わずかに紫寄りに変化
  // m.base の明度・色味とも穏やかに調和させ、別色テストでも破綻しない
  float phase = 2.6 + grazing * 2.1;
  vec3 ar_film = 0.5 + 0.5 * cos(phase + vec3(2.2, 0.0, 4.1));
  vec3 ar_tint = mix(vec3(0.85, 0.96, 0.92), ar_film, clamp(0.45 + 0.25 * vary, 0.0, 0.85));
  ar_tint = mix(ar_tint, base + vec3(0.35), 0.25);

  // --- 斜めの薄い映り込み (空と窓の淡い筋) ---
  vec3 R = reflect(-V, N);
  float blur = mix(0.03, 0.42, rough * rough);
  float sky_hemi = smoothstep(-blur, blur, R.y);
  vec3 env_soft = mix(vec3(0.08, 0.09, 0.11), vec3(0.65, 0.72, 0.82), sky_hemi);
  // レンズを横切る淡い窓反射 (斜め視線でうっすら浮かぶ)
  vec3 win_dir = normalize(vec3(0.65, 0.42, 0.63));
  float win_glint = pow(clamp(dot(R, win_dir), 0.0, 1.0), mix(36.0, 4.0, rough));
  // 直接光の極めて控えめな反射 (AR コート済みのため眩しすぎない)
  vec3 H = lens_safe_normalize(L + V, N);
  float NdotH = clamp(dot(N, H), 0.0, 1.0);
  float NdotL = clamp(dot(N, L), 0.0, 1.0);
  float dir_glint = pow(NdotH, mix(140.0, 10.0, rough * rough)) * NdotL * (0.04 + 0.30 * fresnel_oblique);

  vec3 refl = (env_soft * (0.04 + 0.42 * fresnel_oblique)
            + vec3(0.95, 0.98, 1.0) * (win_glint * (0.08 + 0.36 * fresnel_oblique) + dir_glint));
  // AR コートの淡い色味を薄く乗せる
  vec3 ar_sheen = ar_tint * (0.025 + 0.11 * fresnel_oblique) * (0.55 + 0.45 * sky_hemi);

  // 極めて薄い反射に留めて目を優先
  o.spec = max((refl * 0.42 + ar_sheen) * gloss, vec3(0.0));

  // --- 透け具合 (alpha) ---
  // 正面 (grazing = 0) では gloss=1.5 でも必ず 0.11 以下 (仕様: <= 0.12)
  float front_alpha = clamp(0.045 + 0.035 * clamp(gloss, 0.0, 1.5), 0.03, 0.105);
  float edge_alpha  = clamp(0.22 * fresnel_oblique + 0.14 * fresnel_sharp, 0.0, 0.30) * clamp(gloss, 0.0, 1.5);
  o.alpha = clamp(front_alpha + edge_alpha, 0.03, 0.42);
  return o;
}
