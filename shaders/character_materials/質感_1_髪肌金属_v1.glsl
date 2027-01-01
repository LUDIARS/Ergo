// ============================================================================
// キャラクター用プロシージャル質感 第1組: 髪・肌・金属 (GLSL ES 3.00 / WebGL 2)
// ============================================================================
// 使い方:
//   このファイルをホストのフラグメントシェーダー内 (struct MatIn / MatOut の後) に
//   差し込んで使用してください。
//   各質感は #define により UV / トライプラナー投影を切り替えられます:
//     #define HAIR_USE_UV  1  // 1: m.uv を使用, 0: m.P / m.Nr による3方向投影
//     #define SKIN_USE_UV  1  // 1: m.uv を使用, 0: m.P / m.Nr による3方向投影
//     #define METAL_USE_UV 1  // 1: m.uv を使用, 0: m.P / m.Nr による3方向投影
//     #define METAL_KIND   0  // 0: 銀, 1: 真鍮, 2: 金
// ============================================================================

// ============================================================================
// 1. 髪 (mat_hair)
// 参考にした考え方:
//   - Kajiya & Kay (1989): 接線(毛流れ)ベースの異方性ハイライト
//   - Marschner et al. (2003): 1次(R: 白色キューティクル反射) + 2次(TRT: 地色内部散乱)の2段ローブ
//   - Scheuermann (2004): 法線方向への接線シフトによる毛束ごとのハイライト位置ずらし
//   - Hoskins (Hash without Sine): sin を使わないモバイル安全な疑似乱数
//   - Triplanar Mapping: 立ち姿座標 (m.P, m.Nr) からの3方向ブレンド投影
// ============================================================================

#ifndef HAIR_USE_UV
#define HAIR_USE_UV 1
#endif

const float hair_PI = 3.14159265;

float hair_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float hair_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = hair_hash12(i);
  float b = hair_hash12(i + vec2(1.0, 0.0));
  float c = hair_hash12(i + vec2(0.0, 1.0));
  float d = hair_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec3 hair_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

// 周期 period [m] に対して画素サイズ px [m] がナイキスト限界に近づいたら
// 0 へなだらかに落とすフィルタ係数 (ちらつき止め)
float hair_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.16, 0.46, ratio);
}

// 2D座標 uv [m] (x = 横方向, y = 毛の流れ方向) 上の髪パターンを評価
// 戻り値:
//   x: 高さオフセット (無次元, 平均 0)
//   y: 地の色むら (無次元, 平均 0)
//   z: 接線シフト用オフセット (無次元, 平均 0)
//   w: 天使の輪の毛束途切れマスク (0〜1, 遠景では平均 0.82 へ収束)
vec4 hair_eval_pattern_2d(vec2 uv, float size_m, float px, out float ao_valley) {
  // スケール設計:
  //   size_m: 中間の毛筋グループ幅 (初期値 1.8 mm)
  //   fine_w: 細い毛の筋 (~0.45 mm)
  //   bundle_w: 太い毛束 (~8.0 mm)
  float fine_w = max(size_m * 0.28, 0.00015);
  float mid_w  = max(size_m, 0.0004);
  float bun_w  = max(size_m * 4.5, 0.0018);

  float aa_fine = hair_aa_weight(px, fine_w);
  float aa_mid  = hair_aa_weight(px, mid_w);
  float aa_bun  = hair_aa_weight(px, bun_w);

  // 毛流れに沿ったゆるやかなうねり (三つ編みや自然な毛束の揺らぎ)
  float sway_period = max(bun_w * 3.0, 0.006);
  float aa_sway = hair_aa_weight(px, sway_period);
  float sway = (hair_vnoise(vec2(uv.x / bun_w * 0.65, uv.y / (bun_w * 5.0))) - 0.5) * bun_w * 0.42 * aa_sway;
  float u_warped = uv.x + sway;

  // --- 1. 太い毛束 (Bundle) ---
  float bun_coord = u_warped / bun_w;
  float bun_id = floor(bun_coord);
  float bun_f = fract(bun_coord);
  // 毛束の丸い断面 (0..1 -> -0.5..+0.5、平均 0)
  float bun_arch = sin(bun_f * hair_PI) - 0.63662;
  // 毛束ごとのランダムな個体差 (高さ・色・シフト)
  float bun_rand_v = hair_vnoise(vec2(bun_id * 1.37, uv.y / (bun_w * 9.0)));
  float bun_rand_s = hair_hash12(vec2(bun_id, 17.3));
  float bun_rand_c = hair_hash12(vec2(bun_id, 53.7));
  float bun_vary = (bun_rand_v * 0.55 + bun_rand_c * 0.45) - 0.5;

  // --- 2. 中間の筋 (Sub-clump) ---
  float mid_coord = u_warped / mid_w;
  float mid_v = uv.y / (mid_w * 14.0);
  float mid_wave = (hair_vnoise(vec2(mid_coord, mid_v)) - 0.5) * 1.15
                 + 0.25 * sin(mid_coord * 2.0 * hair_PI + bun_rand_s * 6.28318);

  // --- 3. 細い毛の筋 (Fine strands) ---
  float fine_coord = u_warped / fine_w;
  float fine_v = uv.y / (fine_w * 28.0);
  float fine_n = hair_vnoise(vec2(fine_coord, fine_v)) - 0.5;
  float fine_sin = 0.5 * sin(fine_coord * 2.0 * hair_PI + mid_wave * 1.4);
  float fine_sig = (fine_n * 0.7 + fine_sin * 0.3);

  // 高さ (平均 0、画素サイズで段階的にフラット化)
  float h_norm = bun_arch * 0.62 * aa_bun
               + mid_wave * 0.26 * aa_mid
               + fine_sig * 0.14 * aa_fine;

  // 地の色むら (平均 0)
  float color_var = bun_vary * 0.70 * aa_bun
                  + mid_wave * 0.22 * aa_mid
                  + fine_sig * 0.12 * aa_fine;

  // 接線シフト量 (毛束ごとに段差をつけて天使の輪をずらす + 細い毛の繊細な揺らぎ)
  // 毛束の境界で少しなだらかに繋ぎつつ、束ごとの段差を作る
  float bun_edge_blend = smoothstep(0.0, 0.14, bun_f) * (1.0 - smoothstep(0.86, 1.0, bun_f));
  float bun_shift_id = (bun_rand_s - 0.5) * 2.0;
  float shift_val = bun_shift_id * (0.45 + 0.55 * bun_edge_blend) * 0.68 * aa_bun
                  + mid_wave * 0.24 * aa_mid
                  + fine_sig * 0.10 * aa_fine;

  // アニメの天使の輪: 毛束の頂部で強く光り、毛束と毛束の継ぎ目で途切れるマスク
  // 束ごとのわずかな明るさ差も加え、遠景では平均値 (0.82) へなだらかに収束
  float crown = pow(max(sin(bun_f * hair_PI), 0.0), 0.65);
  float gap_cut = smoothstep(0.06, 0.22, bun_f) * (1.0 - smoothstep(0.78, 0.94, bun_f));
  float strand_spark = 0.85 + 0.30 * (0.5 + fine_sig);
  float raw_ring_mask = clamp((0.18 + 0.82 * gap_cut) * (0.65 + 0.45 * crown) * (0.82 + 0.36 * bun_rand_v), 0.0, 1.25);
  raw_ring_mask *= mix(1.0, strand_spark, aa_fine * 0.55);
  float ring_mask = mix(0.82, raw_ring_mask, aa_bun);

  // 溝の暗さ用 (0 = 山頂, 1 = 深い谷)
  float bun_valley = (1.0 - crown) * aa_bun;
  float fine_valley = clamp(0.5 - fine_sig, 0.0, 1.0) * aa_fine;
  ao_valley = clamp(bun_valley * 0.72 + fine_valley * 0.28, 0.0, 1.0);

  return vec4(h_norm, color_var, shift_val, ring_mask);
}

// Kajiya-Kay + Scheuermann 接線シフトローブ
float hair_strand_lobe(vec3 B_shifted, vec3 H, float exponent) {
  float BdotH = clamp(dot(B_shifted, H), -1.0, 1.0);
  float sinTH = sqrt(max(1.0 - BdotH * BdotH, 0.0));
  return pow(max(sinTH, 0.0), max(exponent, 1.0));
}

MatOut mat_hair(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  float size_m = max(m.size, 0.05) * 0.001;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = hair_safe_normalize(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = hair_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = hair_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  // 正規直交接線フレーム: T_u = 横向き (uv.x), B_v = 毛流れ向き (uv.y)
  vec3 fallback_t = (abs(N.y) < 0.95) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
  vec3 T_raw = m.T - N * dot(m.T, N);
  vec3 T_u = hair_safe_normalize(T_raw, hair_safe_normalize(cross(fallback_t, N), vec3(1.0, 0.0, 0.0)));
  vec3 B_v = hair_safe_normalize(cross(N, T_u), vec3(0.0, 1.0, 0.0));

  // パターン評価 (UV または立ち姿トライプラナー投影)
  float ao_valley = 0.0;
  vec4 pat;
#if HAIR_USE_UV
  pat = hair_eval_pattern_2d(m.uv, size_m, px, ao_valley);
#else
  vec3 Nr = hair_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  float v_x = 0.0, v_y = 0.0, v_z = 0.0;
  // X面・Z面は Y を毛流れ、Y面(頭頂)は放射方向に近い XZ でブレンド
  vec4 px_pat = hair_eval_pattern_2d(vec2(m.P.z, m.P.y), size_m, px, v_x);
  vec4 py_pat = hair_eval_pattern_2d(vec2(m.P.x, m.P.z), size_m, px, v_y);
  vec4 pz_pat = hair_eval_pattern_2d(vec2(m.P.x, m.P.y), size_m, px, v_z);
  pat = px_pat * w.x + py_pat * w.y + pz_pat * w.z;
  ao_valley = v_x * w.x + v_y * w.y + v_z * w.z;
#endif

  float h_norm    = pat.x;
  float color_var = pat.y;
  float shift_val = pat.z;
  float ring_mask = pat.w;

  // --- 高さ [m] ---
  // 最大高低差およそ 0.28 mm (depth=1 時)。遠景では h_norm -> 0 で平らになる
  o.h = h_norm * depth * 0.00028;

  // --- 地の色 (albedo) ---
  // base の明度・彩度を保ちつつ、毛束・筋の繊細な明暗とわずかな彩度差を付与
  float lum = dot(base, vec3(0.2126, 0.7152, 0.0722));
  vec3 chroma = base - vec3(lum);
  float tone_mul = 1.0 + color_var * 0.16 * vary;
  float sat_mul  = 1.0 - color_var * 0.14 * vary;
  o.albedo = max(vec3(lum) * tone_mul + chroma * (tone_mul * sat_mul), vec3(0.0));

  // --- 溝の暗さ (ao) ---
  // アニメ調の明るい髪でも黒ずまないよう控えめに設定 (depth=0 で必ず 1.0)
  float ao_strength = clamp(depth * 0.16, 0.0, 0.28);
  o.ao = clamp(1.0 - ao_valley * ao_strength, 0.72, 1.0);

  // --- つや・天使の輪 (spec) ---
  // 遠景フィルタリング時の微小法線分散を粗さへ逃がす (Toksvig / 粗さ補償の考え方)
  float aa_fine = hair_aa_weight(px, max(size_m * 0.28, 0.00015));
  float eff_rough = clamp(sqrt(rough * rough + (1.0 - aa_fine) * 0.015), 0.05, 1.0);

  vec3 H = hair_safe_normalize(L + V, N);
  float NdotL = dot(N, L);
  float NdotV = clamp(dot(N, V), 0.0, 1.0);
  // 背面からの光のにじみ防止 (明暗の段ではなく滑らかな地平線減衰)
  float light_vis = smoothstep(-0.12, 0.22, NdotL);
  // 視線と光の角度に応じたキューティクルのフレネル
  float VdotH = clamp(dot(V, H), 0.0, 1.0);
  float fresnel = 0.04 + 0.96 * pow(1.0 - VdotH, 5.0);

  // 1本目 (R ローブ): 細く白いキューティクル反射。毛束ごとに位置シフトし途切れさせる
  float shift1 = -0.06 + shift_val * (0.14 + 0.06 * vary);
  vec3 B1 = hair_safe_normalize(B_v + N * shift1, B_v);
  float exp1 = mix(220.0, 14.0, eff_rough * eff_rough);
  float lobe1 = hair_strand_lobe(B1, H, exp1);
  // アニメの天使の輪らしい、少し締まった帯の輪郭 (ただし遠景や高粗さでは滑らか)
  float crisp = (1.0 - smoothstep(0.35, 0.85, eff_rough)) * 0.55;
  float band1 = mix(lobe1, smoothstep(0.22, 0.78, lobe1) * lobe1 * 1.35, crisp);
  band1 *= ring_mask;

  // 2本目 (TRT ローブ): 髪の色が混ざった広い帯。1本目よりわずかにずらす
  float shift2 = 0.14 + shift_val * (0.18 + 0.08 * vary);
  vec3 B2 = hair_safe_normalize(B_v + N * shift2, B_v);
  float r2 = clamp(eff_rough * 1.55 + 0.12, 0.14, 1.0);
  float exp2 = mix(48.0, 5.0, r2 * r2);
  float lobe2 = hair_strand_lobe(B2, H, exp2);
  // 2本目は1本目よりなだらかに毛束をまたいで繋がる
  float band2 = lobe2 * mix(0.88, ring_mask, 0.45);

  // 1本目はほぼ白、2本目は m.base から色相・彩度を引き出した髪色ティント
  vec3 base_norm = base / max(lum, 0.04);
  vec3 primary_col = mix(vec3(1.0), clamp(base_norm, 0.5, 1.2), 0.10);
  vec3 secondary_col = clamp(base * 1.15 + chroma * 0.55, vec3(0.0), vec3(1.6));

  // エネルギー感の調整 (粗いほどピークを抑え、細いほど鋭く)
  float norm1 = mix(0.58, 0.18, eff_rough);
  float norm2 = mix(0.34, 0.14, r2);

  // わずかなふちの絹光沢 (リムの柔らかいつや)
  float rim = pow(1.0 - NdotV, 3.8) * (0.28 + 0.72 * light_vis);
  vec3 rim_col = mix(vec3(1.0), base + vec3(0.25), 0.45) * rim * 0.16;

  vec3 spec_direct = (primary_col * band1 * norm1 * (0.65 + 0.75 * fresnel)
                    + secondary_col * band2 * norm2) * light_vis;

  o.spec = max((spec_direct + rim_col) * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}

// ============================================================================
// 2. 肌 (mat_skin / skin_flush)
// 参考にした考え方:
//   - Beer-Lambert 吸収則 (ヘモグロビンによる緑・青吸収の近似: skin_flush)
//   - Kelemen & Szirmay-Kalos / Jimenez (2015) の2層ソフトスペキュラ (皮脂 + 産毛/微細面)
//   - Cook-Torrance GGX マイクロファセット分布 + Schlick フレネル
//   - Hoskins (Hash without Sine): モバイル安全な疑似乱数
//   - Triplanar Mapping: 立ち姿座標 (m.P, m.Nr) からの3方向ブレンド投影
// ============================================================================

#ifndef SKIN_USE_UV
#define SKIN_USE_UV 1
#endif

const float skin_PI = 3.14159265;

float skin_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float skin_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = skin_hash12(i);
  float b = skin_hash12(i + vec2(1.0, 0.0));
  float c = skin_hash12(i + vec2(0.0, 1.0));
  float d = skin_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec3 skin_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

float skin_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.15, 0.44, ratio);
}

// ほお・ひざ・指先などの血色を足す関数
// base: 地の色 (リニア), amount: 赤みの強さ (0 = 変化なし、通常 0.1〜0.8)
vec3 skin_flush(vec3 base, float amount) {
  vec3 b = max(base, vec3(0.0));
  float a = clamp(amount, 0.0, 2.0);
  if (a <= 0.0) {
    return b;
  }
  // ヘモグロビン吸収に倣い、緑を強め・青を中程度に吸収し、赤はわずかに散乱持ち上げ
  float t = 1.0 - exp(-a * 0.92);
  vec3 absorb = exp(-t * vec3(0.03, 0.70, 0.52));
  float lum = dot(b, vec3(0.2126, 0.7152, 0.0722));
  vec3 scatter_lift = vec3(0.085, 0.0, 0.012) * lum * t;
  return max(b * absorb + scatter_lift, vec3(0.0));
}

// 極浅い肌のきめ (皮丘の柔らかい微細格子。毛穴やしわのような暗い点は作らない)
// 戻り値: x = 高さオフセット (平均 0), y = 広域のわずかな色むら (平均 0), z = 浅い溝係数 (0..1)
vec3 skin_eval_grain_2d(vec2 uv, float size_m, float px) {
  float cell_w = max(size_m, 0.00015);       // きめ間隔 (初期値 0.45 mm)
  float macro_w = max(size_m * 45.0, 0.015); // ゆるやかな肌トーン揺らぎ (~20 mm)

  float aa_cell  = skin_aa_weight(px, cell_w);
  float aa_macro = skin_aa_weight(px, macro_w);

  // 2方向を斜めに交差させた柔らかい皮丘パターン (角張らず、穴が開かない)
  vec2 p = uv / cell_w;
  // 座標をわずかに揺らして幾何学的なモアレを消す
  vec2 jitter = vec2(
    skin_vnoise(p * 0.37 + vec2(3.1, 7.4)) - 0.5,
    skin_vnoise(p * 0.37 + vec2(11.7, 2.3)) - 0.5
  ) * 0.45;
  vec2 pj = p + jitter;

  // 60度系に近い2軸の滑らかな丸み (三角網目状のきめ)
  vec2 g1 = vec2(pj.x * 0.866025 + pj.y * 0.5, -pj.x * 0.5 + pj.y * 0.866025);
  float w1 = abs(sin(g1.x * skin_PI));
  float w2 = abs(sin(g1.y * skin_PI));
  float w3 = abs(sin((g1.x - g1.y) * skin_PI));
  // 鋭い溝を避け、柔らかい丸い丘にする (平均値 ~0.64 付近を引いて平均 0 化)
  float pillow = pow(max(w1 * w2 * w3, 0.0), 0.28);
  float micro_n = skin_vnoise(pj * 1.45) - 0.5;
  float grain_h = ((pillow - 0.65) * 0.78 + micro_n * 0.32) * aa_cell;

  // ごく穏やかな生きた肌のトーン変化 (しみにならない広域低振幅)
  float macro_var = (skin_vnoise(uv / macro_w) - 0.5) * aa_macro;

  // 溝の深さは極めて浅い
  float groove = clamp(0.65 - pillow, 0.0, 1.0) * aa_cell;
  return vec3(grain_h, macro_var, groove);
}

// 等方性 GGX マイクロファセット分布
float skin_d_ggx(float NdotH, float alpha) {
  float a2 = alpha * alpha;
  float d = (NdotH * NdotH) * (a2 - 1.0) + 1.0;
  return a2 / max(skin_PI * d * d, 1e-6);
}

// Schlick-GGX 幾何減衰 (Smith 可視性近似)
float skin_v_smith(float NdotV, float NdotL, float alpha) {
  float k = alpha * 0.5;
  float gv = NdotV / max(NdotV * (1.0 - k) + k, 1e-5);
  float gl = NdotL / max(NdotL * (1.0 - k) + k, 1e-5);
  return gv * gl / max(4.0 * NdotV * NdotL, 1e-5);
}

MatOut mat_skin(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  float size_m = max(m.size, 0.05) * 0.001;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = skin_safe_normalize(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = skin_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = skin_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  vec3 pat;
#if SKIN_USE_UV
  pat = skin_eval_grain_2d(m.uv, size_m, px);
#else
  vec3 Nr = skin_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  vec3 px_pat = skin_eval_grain_2d(m.P.zy, size_m, px);
  vec3 py_pat = skin_eval_grain_2d(m.P.xz, size_m, px);
  vec3 pz_pat = skin_eval_grain_2d(m.P.xy, size_m, px);
  pat = px_pat * w.x + py_pat * w.y + pz_pat * w.z;
#endif

  float grain_h   = pat.x;
  float macro_var = pat.y;
  float groove    = pat.z;

  // --- 高さ [m] ---
  // ごく浅い 14 マイクロメートル級 (depth=1)。少し離れると完全に滑らかになる
  o.h = grain_h * depth * 0.000014;

  // --- 地の色 (albedo) ---
  // しみを出さない極微細な明度・血色ゆらぎのみ (平均は厳密に m.base)
  float luma_var = 1.0 + macro_var * 0.045 * vary;
  float warm_var = clamp(macro_var * 0.08 * vary, 0.0, 0.12);
  vec3 varied = skin_flush(base * luma_var, warm_var);
  o.albedo = max(varied, vec3(0.0));

  // --- 溝の暗さ (ao) ---
  // 毛穴を黒く見せないよう極めて浅く抑える (depth=0 で 1.0)
  o.ao = clamp(1.0 - groove * depth * 0.035, 0.94, 1.0);

  // --- つやとふちの血色 (spec) ---
  vec3 H = skin_safe_normalize(L + V, N);
  float NdotL_raw = dot(N, L);
  float NdotL = clamp(NdotL_raw, 0.0, 1.0);
  float NdotV = clamp(dot(N, V), 0.001, 1.0);
  float NdotH = clamp(dot(N, H), 0.0, 1.0);
  float VdotH = clamp(dot(V, H), 0.0, 1.0);

  // 誘電体フレネル (表皮の屈折率 ~1.4 -> F0 = 0.028)
  float F0 = 0.028;
  float F = F0 + (1.0 - F0) * pow(1.0 - VdotH, 5.0);

  // 2層ソフトスペキュラ: 柔らかい主ローブ + さらに広い産毛・表皮ローブ
  float a1 = clamp(rough * rough, 0.08, 1.0);
  float r2 = clamp(rough * 1.35 + 0.22, 0.25, 1.0);
  float a2 = r2 * r2;

  float spec1 = skin_d_ggx(NdotH, a1) * skin_v_smith(NdotV, max(NdotL, 0.001), a1);
  float spec2 = skin_d_ggx(NdotH, a2) * skin_v_smith(NdotV, max(NdotL, 0.001), a2);
  // NdotL で滑らかに立ち上げ、硬いプラスチック感を防ぐ
  float spec_direct = (spec1 * 0.55 + spec2 * 0.45) * F * NdotL * 0.85;
  // 肌のつやは白ベースにほんの少しだけ地色を馴染ませる
  vec3 spec_tint = mix(vec3(1.0), base + vec3(0.35), 0.14);

  // ふちのわずかな血色 (表面下散乱を模した柔らかいリム光)
  // skin_flush から地色由来の血色成分を取り出すため、別色ベースでも色が残らない
  vec3 flushed_ref = skin_flush(base, 0.75);
  vec3 blood_rim_col = max(flushed_ref * 1.25 - base * 0.35, vec3(0.0));
  float rim_edge = pow(1.0 - NdotV, 3.2);
  float wrap_light = 0.30 + 0.70 * smoothstep(-0.35, 0.85, NdotL_raw);
  vec3 rim_glow = blood_rim_col * rim_edge * wrap_light * 0.24;

  o.spec = max((spec_tint * spec_direct + rim_glow) * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}

// ============================================================================
// 3. 金属 (mat_metal)
// 参考にした考え方:
//   - Cook-Torrance 異方性 GGX (Burley 2012)
//   - F82-Tint 導体フレネル近似 (Lazanyi & Szirmay-Kalos 2005 / Hoffman 2019)
//   - 解析的プリフィルタ環境マップ (空・床・大きな照明・細い窓の球面射影近似)
//   - Toksvig 風の遠景粗さ補償 (微小磨き筋が消える距離で粗さへ分散を逃がす)
//   - Hoskins (Hash without Sine): モバイル安全な疑似乱数
//   - Triplanar Mapping: 立ち姿座標 (m.P, m.Nr) からの3方向ブレンド投影
// ============================================================================

#ifndef METAL_USE_UV
#define METAL_USE_UV 1
#endif

// 0 = 銀, 1 = 真鍮, 2 = 金
#ifndef METAL_KIND
#define METAL_KIND 0
#endif

const float metal_PI = 3.14159265;

float metal_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float metal_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = metal_hash12(i);
  float b = metal_hash12(i + vec2(1.0, 0.0));
  float c = metal_hash12(i + vec2(0.0, 1.0));
  float d = metal_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec3 metal_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

float metal_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.16, 0.46, ratio);
}

// 磨き筋 + くぼみのくすみを 2D 座標 [m] 上で評価
// 戻り値: x = 高さオフセット (平均 0), y = くすみ・くぼみマスク (0..1),
//         z = 磨き筋の有効度 (0..1), w = 磨き筋を横切る微小傾き (平均 0)
vec4 metal_eval_surface_2d(vec2 uv, float size_m, float px, out float tone_var) {
  float streak_w = max(size_m, 0.00012);        // 磨き筋の間隔 (初期値 0.35 mm)
  float micro_w  = max(size_m * 0.45, 0.00008); // さらに細かいヘアライン
  float wear_w   = max(size_m * 16.0, 0.004);   // ゆるやかな鍛造・くぼみむら (~5.6 mm)

  float aa_streak = metal_aa_weight(px, streak_w);
  float aa_micro  = metal_aa_weight(px, micro_w);
  float aa_wear   = metal_aa_weight(px, wear_w);

  // 横方向 (x) に細長く伸びる磨き筋 (縦横比 約 14:1)
  vec2 p_st = vec2(uv.x / (streak_w * 14.0), uv.y / streak_w);
  float s1 = metal_vnoise(p_st) - 0.5;
  float s1_dy = metal_vnoise(p_st + vec2(0.0, 0.25)) - 0.5;
  float s2 = metal_vnoise(vec2(uv.x / (micro_w * 10.0) + 5.7, uv.y / micro_w + 13.1)) - 0.5;

  // わずかに傾いた交差磨き筋を薄く混ぜて自然な金属感に
  vec2 rot_uv = vec2(uv.x * 0.9659 - uv.y * 0.2588, uv.x * 0.2588 + uv.y * 0.9659);
  float s_cross = metal_vnoise(vec2(rot_uv.x / (streak_w * 18.0) + 21.3, rot_uv.y / (streak_w * 1.4))) - 0.5;

  // 広域の浅いくぼみ・微細な表面揺らぎ
  float wear_n = metal_vnoise(uv / wear_w);
  float wear_detail = metal_vnoise(uv / (wear_w * 0.42) + vec2(9.2, 4.7));
  float basin = (wear_n * 0.65 + wear_detail * 0.35) - 0.5;

  // 高さ (平均 0)
  float h_norm = s1 * 0.48 * aa_streak
               + s2 * 0.24 * aa_micro
               + s_cross * 0.14 * aa_streak
               + basin * 0.36 * aa_wear;

  // くぼみに残るわずかなくすみ (凹部ほど大きい 0..1)
  float cavity_wear = smoothstep(0.08, -0.34, basin) * aa_wear;
  float cavity_groove = smoothstep(0.05, -0.35, s1) * aa_streak * 0.45;
  float tarnish = clamp(cavity_wear * 0.78 + cavity_groove * 0.32, 0.0, 1.0);

  // 遠景フィルタリング前の筋強度 (粗さ補償・異方性制御に使用)
  float streak_vis = clamp(aa_streak * 0.7 + aa_micro * 0.3, 0.0, 1.0);
  float slope_v = (s1_dy - s1) * 2.2 * aa_streak;
  tone_var = basin * 0.75 * aa_wear + s1 * 0.25 * aa_streak;

  return vec4(h_norm, tarnish, streak_vis, slope_v);
}

// 導体用 F82-Tint フレネル (m.base のみから色を作る)
vec3 metal_fresnel_conductor(float cosTheta, vec3 F0, vec3 edgeTint, float rough) {
  float c = clamp(cosTheta, 0.0, 1.0);
  float omc = 1.0 - c;
  float omc5 = omc * omc * omc * omc * omc;
  // Schlick 基本項 (粗い面では斜め反射の過度な持ち上がりを緩和)
  vec3 F_schlick = F0 + (max(vec3(1.0 - rough * 0.55), F0) - F0) * omc5;
  // 82度付近の導体特有のわずかな色沈み・彩度変化 (F82-Tint 項)
  float grazing_dip = c * omc5 * (1.0 - rough * 0.65);
  vec3 F_tinted = F_schlick - (vec3(1.0) - edgeTint) * F0 * grazing_dip * 2.2;
  return clamp(F_tinted, vec3(0.0), vec3(1.0));
}

// 球面上の長方形ライト (大きな照明・細い窓) を解析的に評価
float metal_rect_light(vec3 R, vec3 centerDir, vec3 rightAxis, vec3 upAxis, float halfW, float halfH, float blur) {
  float denom = dot(R, centerDir);
  if (denom <= 0.08) {
    return 0.0;
  }
  // 接平面へ射影 (角サイズをそのまま扱える)
  vec3 proj = R / denom - centerDir;
  float u = abs(dot(proj, rightAxis));
  float v = abs(dot(proj, upAxis));
  float feather = max(blur, 0.015);
  float rx = 1.0 - smoothstep(max(halfW - feather * 0.35, 0.0), halfW + feather, u);
  float ry = 1.0 - smoothstep(max(halfH - feather * 0.35, 0.0), halfH + feather, v);
  // 粗さで光が広がる分、エネルギー保存のためピークを下げる
  float area_orig = max(halfW * halfH, 0.004);
  float area_blur = (halfW + feather) * (halfH + feather);
  float energy = clamp(area_orig / max(area_blur, 1e-4), 0.06, 1.0);
  // 前方半球の穏やかな減衰
  float front = smoothstep(0.08, 0.35, denom);
  return rx * ry * energy * front;
}

// 画像を使わないプロシージャル環境反射: 空・床・大きな照明・細い窓
vec3 metal_eval_env(vec3 R, float rough) {
  float r2 = rough * rough;
  float blur = mix(0.018, 0.58, r2);

  // 1. 空 (上半分: 天頂の爽やかな青み〜地平線の明るい霞)
  float sky_t = smoothstep(0.0, 0.85, max(R.y, 0.0));
  vec3 horizon_col = vec3(0.86, 0.89, 0.94);
  vec3 zenith_col  = vec3(0.34, 0.48, 0.72);
  vec3 sky_col = mix(horizon_col, zenith_col, pow(sky_t, 0.72));
  // 粗い時は空の色も平均へ近づく
  sky_col = mix(sky_col, vec3(0.62, 0.70, 0.82), r2 * 0.45);

  // 2. 床 (下半分: 落ち着いたスタジオ床と地平線付近の跳ね返り)
  float gnd_t = smoothstep(0.0, 0.75, max(-R.y, 0.0));
  vec3 floor_near = vec3(0.26, 0.25, 0.26);
  vec3 floor_far  = vec3(0.09, 0.095, 0.11);
  vec3 floor_col = mix(floor_near, floor_far, gnd_t);
  floor_col = mix(floor_col, vec3(0.18, 0.18, 0.19), r2 * 0.45);

  // 空と床の地平線ブレンド (粗さでぼかす)
  float hemi = smoothstep(-blur * 0.9 - 0.02, blur * 0.9 + 0.02, R.y);
  vec3 env = mix(floor_col, sky_col, hemi);

  // 3. 大きな照明 (上前方左の広いソフトボックス)
  vec3 big_dir = normalize(vec3(-0.34, 0.78, 0.53));
  vec3 big_r   = normalize(cross(vec3(0.0, 1.0, 0.0), big_dir));
  vec3 big_u   = cross(big_dir, big_r);
  float big_l  = metal_rect_light(R, big_dir, big_r, big_u, 0.54, 0.34, blur * 0.95);
  env += vec3(1.04, 1.01, 0.97) * big_l * 2.15;

  // 4. 細い窓 (右前方に縦長に走る細い窓 + 中央の細い桟)
  vec3 win_dir = normalize(vec3(0.76, 0.20, 0.62));
  vec3 win_r   = normalize(cross(vec3(0.0, 1.0, 0.0), win_dir));
  vec3 win_u   = cross(win_dir, win_r);
  float win_l  = metal_rect_light(R, win_dir, win_r, win_u, 0.075, 0.52, blur * 0.85);
  // 窓の細い横桟 (粗さが低い時だけシャープに映り込む)
  float denom_w = max(dot(R, win_dir), 0.1);
  float v_win = dot(R / denom_w - win_dir, win_u);
  float mullion = 1.0 - (1.0 - smoothstep(0.015, 0.045 + blur * 0.3, abs(v_win - 0.04))) * (1.0 - smoothstep(0.08, 0.38, rough));
  env += vec3(0.98, 1.02, 1.08) * win_l * mullion * 3.10;

  // 反対側の弱い補助バウンス (影側が真っ黒になりすぎないよう控えめに)
  vec3 fill_dir = normalize(vec3(-0.78, -0.05, -0.62));
  vec3 fill_r   = normalize(cross(vec3(0.0, 1.0, 0.0), fill_dir));
  vec3 fill_u   = cross(fill_dir, fill_r);
  float fill_l  = metal_rect_light(R, fill_dir, fill_r, fill_u, 0.38, 0.22, blur * 1.15);
  env += vec3(0.88, 0.90, 0.95) * fill_l * 0.42;

  return env;
}

// 異方性 GGX 分布 (Burley 2012)
float metal_d_ggx_aniso(float NdotH, float TdotH, float BdotH, float ax, float ay) {
  float a = TdotH / max(ax, 0.004);
  float b = BdotH / max(ay, 0.004);
  float d = a * a + b * b + NdotH * NdotH;
  return 1.0 / max(metal_PI * ax * ay * d * d, 1e-6);
}

// 異方性 Smith 可視性関数
float metal_v_smith_aniso(float NdotV, float NdotL, float TdotV, float BdotV, float TdotL, float BdotL, float ax, float ay) {
  float lv = NdotL * sqrt(max((ax * TdotV) * (ax * TdotV) + (ay * BdotV) * (ay * BdotV) + NdotV * NdotV, 1e-6));
  float ll = NdotV * sqrt(max((ax * TdotL) * (ax * TdotL) + (ay * BdotL) * (ay * BdotL) + NdotL * NdotL, 1e-6));
  return 0.5 / max(lv + ll, 1e-5);
}

MatOut mat_metal(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  float size_m = max(m.size, 0.03) * 0.001;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = metal_safe_normalize(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = metal_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = metal_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  vec3 fallback_t = (abs(N.y) < 0.95) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
  vec3 T_u = metal_safe_normalize(m.T - N * dot(m.T, N), metal_safe_normalize(cross(fallback_t, N), vec3(1.0, 0.0, 0.0)));
  vec3 B_v = metal_safe_normalize(cross(N, T_u), vec3(0.0, 1.0, 0.0));

  float tone_var = 0.0;
  vec4 pat;
#if METAL_USE_UV
  pat = metal_eval_surface_2d(m.uv, size_m, px, tone_var);
#else
  vec3 Nr = metal_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  float tv_x = 0.0, tv_y = 0.0, tv_z = 0.0;
  vec4 px_pat = metal_eval_surface_2d(m.P.zy, size_m, px, tv_x);
  vec4 py_pat = metal_eval_surface_2d(m.P.xz, size_m, px, tv_y);
  vec4 pz_pat = metal_eval_surface_2d(m.P.xy, size_m, px, tv_z);
  pat = px_pat * w.x + py_pat * w.y + pz_pat * w.z;
  tone_var = tv_x * w.x + tv_y * w.y + tv_z * w.z;
#endif

  float h_norm     = pat.x;
  float tarnish    = pat.y;
  float streak_vis = pat.z;
  float slope_v    = pat.w;

  // --- METAL_KIND (0=銀, 1=真鍮, 2=金) ごとの光学・表面特性 ---
  // 反射の色相自体はすべて m.base から作り、固有色を決め打ちしない
  float kind_refl_gain;
  float kind_diff_frac;
  float kind_aniso;
  float kind_tarnish_amt;
  float kind_h_scale;
  vec3  kind_edge_tint;
  vec3  base_clamped = clamp(base, vec3(0.0), vec3(1.0));
#if METAL_KIND == 1
  // 1: 真鍮 — ややサテン寄り、磨き筋が明確、くぼみのくすみが出やすい
  kind_refl_gain   = 0.92;
  kind_diff_frac   = 0.09;
  kind_aniso       = 0.42;
  kind_tarnish_amt = 0.22;
  kind_h_scale     = 0.000024;
  kind_edge_tint   = mix(vec3(0.76), base_clamped * base_clamped, 0.45);
#elif METAL_KIND == 2
  // 2: 金 — 高彩度の導体光沢、滑らかな磨き、酸化しにくくくすみはごく弱い
  kind_refl_gain   = 0.97;
  kind_diff_frac   = 0.06;
  kind_aniso       = 0.28;
  kind_tarnish_amt = 0.10;
  kind_h_scale     = 0.000018;
  kind_edge_tint   = mix(vec3(0.84), pow(max(base_clamped, vec3(1e-4)), vec3(1.35)), 0.55);
#else
  // 0: 銀 — 最も高い反射率と澄んだ縁、細かな磨き筋、くぼみに繊細なくすみ
  kind_refl_gain   = 0.99;
  kind_diff_frac   = 0.05;
  kind_aniso       = 0.34;
  kind_tarnish_amt = 0.16;
  kind_h_scale     = 0.000020;
  kind_edge_tint   = mix(vec3(0.92), base_clamped, 0.25);
#endif
  kind_edge_tint = clamp(kind_edge_tint, vec3(0.0), vec3(1.0));

  // くすみ強度 (depth と vary に応じて凹部に少しだけ残る)
  float dull = clamp(tarnish * (0.45 + 0.55 * clamp(vary, 0.0, 1.5)) * (0.35 + 0.65 * clamp(depth, 0.0, 1.5)), 0.0, 1.0);
  float dull_factor = dull * kind_tarnish_amt;

  // --- 高さ [m] ---
  o.h = h_norm * depth * kind_h_scale;

  // --- 溝の暗さ (ao) ---
  // depth=0 のときは 1.0
  float ao_drop = tarnish * kind_tarnish_amt * 0.85 * clamp(depth, 0.0, 2.0);
  o.ao = clamp(1.0 - ao_drop, 0.78, 1.0);

  // --- 地の色 (albedo) ---
  // 金属の拡散成分は小さいが、gloss=0 時でも真っ黒な異物にならないよう穏やかに遷移
  float metallic_vis = smoothstep(0.0, 0.35, gloss);
  float diff_lvl = mix(0.22, kind_diff_frac + dull_factor * 0.28, metallic_vis);
  vec3 var_base = max(base * (1.0 + tone_var * 0.08 * vary), vec3(0.0));
  o.albedo = var_base * diff_lvl;

  // --- つや・映り込み (spec) ---
  // 遠景で磨き筋がフィルタリングされた分の微小傾き分散を粗さに加算 (ちらつき止め)
  float aa_comp = (1.0 - streak_vis) * depth * 0.04;
  float eff_rough = clamp(sqrt(rough * rough + aa_comp * aa_comp) + dull_factor * 0.55, 0.05, 1.0);

  // F0 は m.base から導出 (くぼみのくすみ部分では反射率をわずかに落とす)
  vec3 F0 = clamp(var_base * kind_refl_gain, vec3(0.02), vec3(0.99));
  F0 *= (1.0 - dull_factor * 0.75);

  // 異方性粗さ (磨き筋が視認できる距離では筋方向に直交する光が少し伸びる)
  float aniso = kind_aniso * streak_vis * clamp(depth, 0.0, 1.5) * (1.0 - eff_rough * 0.6);
  float r2 = eff_rough * eff_rough;
  float aspect = sqrt(max(1.0 - 0.85 * aniso, 0.15));
  float ax = clamp(r2 / aspect, 0.006, 1.0);
  float ay = clamp(r2 * aspect, 0.006, 1.0);

  vec3 H = metal_safe_normalize(L + V, N);
  float NdotL = clamp(dot(N, L), 0.0, 1.0);
  float NdotV = clamp(dot(N, V), 0.001, 1.0);
  float NdotH = clamp(dot(N, H), 0.0, 1.0);
  float VdotH = clamp(dot(V, H), 0.0, 1.0);

  float TdotH = dot(T_u, H);
  float BdotH = dot(B_v, H);
  float TdotV = dot(T_u, V);
  float BdotV = dot(B_v, V);
  float TdotL = dot(T_u, L);
  float BdotL = dot(B_v, L);

  // 直接光の異方性 GGX スペキュラ
  float D = metal_d_ggx_aniso(NdotH, TdotH, BdotH, ax, ay);
  float Vis = metal_v_smith_aniso(NdotV, max(NdotL, 0.001), TdotV, BdotV, TdotL, BdotL, ax, ay);
  vec3 F_dir = metal_fresnel_conductor(VdotH, F0, kind_edge_tint, eff_rough);
  vec3 spec_direct = F_dir * (D * Vis * NdotL) * 0.92;

  // 環境映り込み (磨き筋を横切る微小傾きで反射を自然に揺らす)
  vec3 bent_N = metal_safe_normalize(N + B_v * (slope_v * depth * 0.065), N);
  vec3 R = reflect(-V, bent_N);
  vec3 env_col = metal_eval_env(R, eff_rough);
  vec3 F_env = metal_fresnel_conductor(NdotV, F0, kind_edge_tint, eff_rough);
  // くぼみのくすみ (ao) とエネルギー減衰を反映
  float env_atten = (1.0 - eff_rough * 0.28) * o.ao;
  vec3 spec_env = env_col * F_env * env_atten;

  o.spec = max((spec_direct + spec_env) * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}
