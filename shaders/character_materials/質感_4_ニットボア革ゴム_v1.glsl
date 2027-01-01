// ============================================================================
// キャラクター用プロシージャル質感 第4組: 太いニット・ボア・革・ゴム (GLSL ES 3.00 / WebGL 2)
// ============================================================================
// 使い方:
//   このファイルをホストのフラグメントシェーダー内 (struct MatIn / MatOut の後) に
//   差し込んで使用してください。
//   各質感は #define により UV / トライプラナー投影を切り替えられます:
//     #define KNIT_USE_UV    1
//     #define BOA_USE_UV     1
//     #define LEATHER_USE_UV 1
//     #define RUBBER_USE_UV  1
// ============================================================================

// ============================================================================
// 8. 太いニット (mat_knit)
// 仕様:
//   - マフラー向け。V字の編み目が縦に並ぶメリヤス編み (幅 5〜8mm)。
//   - 毛糸の撚り(3本撚り調)と短い毛羽を入れる。
// 参考にした考え方:
//   - メリヤス編み(Stockinette)の V 字ループ幾何モデル
//   - 撚り糸(Yarn Ply)の螺旋位相変調 + Charlie 型ウール毛羽リム散乱
//   - Hoskins (Hash without Sine) / Triplanar Mapping
// ============================================================================

#ifndef KNIT_USE_UV
#define KNIT_USE_UV 1
#endif

const float knit_PI = 3.14159265;
const float knit_TAU = 6.28318530;

float knit_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float knit_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = knit_hash12(i);
  float b = knit_hash12(i + vec2(1.0, 0.0));
  float c = knit_hash12(i + vec2(0.0, 1.0));
  float d = knit_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec3 knit_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

float knit_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.16, 0.46, ratio);
}

// メリヤス編み 2D 評価 (uv [m]: x = 編み目幅方向, y = 縦の目方向)
// 戻り値: x = 高さオフセット (平均 0), y = 編み目の谷/影 (0..1),
//         z = 糸の色むら (平均 0), w = 表面の毛羽強度 (0..1)
vec4 knit_eval_stitch_2d(vec2 uv, float size_m, float px) {
  float wale_w   = max(size_m, 0.0015);          // 編み目の幅 (初期値 6.5 mm)
  float course_h = wale_w * 0.78;                // 縦1段の高さ (~5.1 mm)
  float ply_p    = max(wale_w * 0.19, 0.0004);   // 毛糸の撚り周期 (~1.2 mm)
  float fuzz_p   = max(wale_w * 0.09, 0.00025);  // 短い毛羽スケール (~0.6 mm)

  float aa_stitch = knit_aa_weight(px, course_h);
  float aa_ply    = knit_aa_weight(px, ply_p);
  float aa_fuzz   = knit_aa_weight(px, fuzz_p);

  vec2 cell_uv = vec2(uv.x / wale_w, uv.y / course_h);
  vec2 cid = floor(cell_uv);
  vec2 f = fract(cell_uv);

  // 手編みらしいごくわずかな目の揺らぎ
  float jitter_x = (knit_vnoise(cell_uv * 0.35 + vec2(4.1, 2.7)) - 0.5) * 0.06 * aa_stitch;
  float fx = clamp(f.x + jitter_x, 0.0, 1.0);
  float fy = f.y;

  // V字の左右の脚: 下 (fy=0) で中央に寄り、上 (fy=1) で左右に開く
  float side = sign(fx - 0.5);
  float ax = abs(fx - 0.5);
  // 下端から上端へ緩やかに外へ開くメリヤスVカーブ
  float v_center = 0.17 + 0.21 * pow(fy, 0.82);
  float d_leg = abs(ax - v_center);
  float leg_r = 0.23;

  // 糸の丸い断面 (脚の中心で 1、端で 0)
  float leg_norm = clamp(d_leg / leg_r, 0.0, 1.0);
  float leg_prof = sqrt(max(1.0 - leg_norm * leg_norm, 0.0));

  // 縦に重なり合う立体感 (上下の繋ぎ目で下の目へ潜り込む)
  float tuck = 0.62 + 0.38 * sin(fy * knit_PI);
  // 上下の隣接段の頭が少し顔を出す橋渡し
  float loop_bridge = exp(-pow((fy - 0.05) / 0.18, 2.0)) * (1.0 - smoothstep(0.08, 0.28, ax)) * 0.32;
  float stitch_base = clamp(leg_prof * tuck + loop_bridge, 0.0, 1.05);

  // --- 毛糸の撚り (3本撚り調の斜め螺旋筋) ---
  // 左右の脚で逆向きに斜行する撚り座標
  float along_yarn = fy * 1.25 + ax * 0.65;
  float across_yarn = (ax - v_center) * side;
  float twist_phase = (along_yarn * 4.2 + across_yarn * 3.8) * knit_TAU;
  float ply_wave = (sin(twist_phase) * 0.5 + 0.18 * sin(twist_phase * 2.0 + 0.6)) * leg_prof * aa_ply;

  // --- 短い毛羽 (表面の細かい繊維ノイズ) ---
  float fuzz_n = (knit_vnoise(uv / fuzz_p) - 0.5) * 0.7
               + (knit_vnoise(uv / (fuzz_p * 0.55) + vec2(17.2, 8.9)) - 0.5) * 0.3;
  float fuzz_h = fuzz_n * aa_fuzz;

  // 高さ (平均値 ~0.52 を引いてゼロ平均化)
  float h_norm = ((stitch_base - 0.52) * 0.85 + ply_wave * 0.16 + fuzz_h * 0.09) * aa_stitch;

  // 谷の暗さ (Vの中央割れ目・目と目の隙間・撚りの溝)
  float valley_stitch = clamp(1.0 - stitch_base, 0.0, 1.0) * aa_stitch;
  float valley_ply = clamp(-ply_wave, 0.0, 1.0) * 0.35;
  float ao_valley = clamp(valley_stitch * 0.82 + valley_ply, 0.0, 1.0);

  // 毛糸の自然な杢(メランジ)色むら (ゼロ平均)
  float yarn_var = (knit_vnoise(vec2(cid.x * 0.45, uv.y / (course_h * 5.0))) - 0.5) * aa_stitch * 0.7
                 + fuzz_n * 0.35 * aa_fuzz;
  float fuzz_vis = clamp(0.5 + fuzz_n * aa_fuzz, 0.0, 1.0);

  return vec4(h_norm, ao_valley, yarn_var, fuzz_vis);
}

MatOut mat_knit(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  float size_m = max(m.size, 0.5) * 0.001;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = knit_safe_normalize(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = knit_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = knit_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  vec4 pat;
#if KNIT_USE_UV
  pat = knit_eval_stitch_2d(m.uv, size_m, px);
#else
  vec3 Nr = knit_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  vec4 px_p = knit_eval_stitch_2d(m.P.zy, size_m, px);
  vec4 py_p = knit_eval_stitch_2d(m.P.xz, size_m, px);
  vec4 pz_p = knit_eval_stitch_2d(m.P.xy, size_m, px);
  pat = px_p * w.x + py_p * w.y + pz_p * w.z;
#endif

  float h_norm    = pat.x;
  float ao_valley = pat.y;
  float yarn_var  = pat.z;
  float fuzz_vis  = pat.w;

  // --- 高さ [m] ---
  // 太い毛糸のふっくらした起伏 (~1.35 mm @ depth=1)
  o.h = h_norm * depth * 0.00135;

  // --- 地の色 (albedo) ---
  o.albedo = max(base * (1.0 + yarn_var * 0.16 * vary), vec3(0.0));

  // --- 溝の暗さ (ao) ---
  // depth=0 で必ず 1.0
  o.ao = clamp(1.0 - ao_valley * depth * 0.28, 0.66, 1.0);

  // --- 短い毛羽の柔らかいふち光 (spec) ---
  float NdotV = clamp(dot(N, V), 0.001, 1.0);
  float NdotL_raw = dot(N, L);
  float sinV = sqrt(max(1.0 - NdotV * NdotV, 0.0));
  float fuzz_rim = pow(sinV, mix(2.8, 1.9, rough)) * (0.34 + 0.66 * smoothstep(-0.35, 0.75, NdotL_raw));
  // 毛羽は地色をふわっと明るくした色
  float lum = dot(base, vec3(0.2126, 0.7152, 0.0722));
  vec3 fuzz_col = base * 0.72 + vec3(0.22 + 0.25 * lum);
  float fuzz_tex = 0.85 + 0.30 * fuzz_vis;

  o.spec = max(fuzz_col * fuzz_rim * fuzz_tex * 0.24 * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}

// ============================================================================
// 9. ボア (mat_boa)
// 仕様:
//   - コートの袖口・裾、ブーツの折り返し。丸まった短い毛の房 (4〜10mm)。
//   - 形は増やさず、高さと明暗・ふちの柔らかい光だけで厚みを出す。
// 参考にした考え方:
//   - Worley (1996) 2x2 セルラーボロノイによる丸い毛房の充填 (最大 4〜12 回反復)
//   - 房内部の渦巻きカール繊維変調 + 柔らかなボアリム散乱
//   - Hoskins (Hash without Sine) / Triplanar Mapping
// ============================================================================

#ifndef BOA_USE_UV
#define BOA_USE_UV 1
#endif

const float boa_PI = 3.14159265;

float boa_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

vec2 boa_hash22(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.xx + p3.yz) * p3.zy);
}

float boa_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = boa_hash12(i);
  float b = boa_hash12(i + vec2(1.0, 0.0));
  float c = boa_hash12(i + vec2(0.0, 1.0));
  float d = boa_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec3 boa_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

float boa_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.16, 0.46, ratio);
}

// 2x2 セルラーボロノイで丸まったボアの房を評価 (ループ 4 回/面)
// 戻り値: x = 高さオフセット (平均 0), y = 房の隙間・影 (0..1),
//         z = 房ごとの色・明暗むら (平均 0), w = 房の頂部膨らみ (0..1)
vec4 boa_eval_tufts_2d(vec2 uv, float size_m, float px) {
  float tuft_w = max(size_m, 0.0015);          // 房の標準径 (初期値 7.0 mm, 4〜10mm に分布)
  float curl_w = max(tuft_w * 0.22, 0.0004);   // 房内の丸まった毛筋

  float aa_tuft = boa_aa_weight(px, tuft_w);
  float aa_curl = boa_aa_weight(px, curl_w);

  // 座標を少しだけゆがめて格子感を消す
  vec2 p = uv / tuft_w;
  vec2 warp = vec2(
    boa_vnoise(p * 0.48 + vec2(3.7, 9.1)) - 0.5,
    boa_vnoise(p * 0.48 + vec2(14.3, 1.9)) - 0.5
  ) * 0.42 * aa_tuft;
  vec2 pw = p + warp;

  // 2x2 近傍探索 (オフセット -0.5..+0.5 周囲、ジッター 0.36 で境界途切れなし)
  vec2 base_cell = floor(pw - 0.5);
  float f1 = 10.0;
  float f2 = 10.0;
  vec2 best_diff = vec2(0.0);
  float best_id = 0.0;
  float best_rad = 1.0;

  for (int j = 0; j <= 1; j++) {
    for (int i = 0; i <= 1; i++) {
      vec2 cell = base_cell + vec2(float(i), float(j));
      vec2 rnd = boa_hash22(cell);
      vec2 center = cell + vec2(0.5) + (rnd - 0.5) * 0.72;
      vec2 diff = pw - center;
      // 房ごとの大きさばらつき (4〜10mm 相当)
      float rad_w = 0.78 + 0.46 * boa_hash12(cell + vec2(31.7, 17.3));
      float d = length(diff) / rad_w;
      if (d < f1) {
        f2 = f1;
        f1 = d;
        best_diff = diff;
        best_id = boa_hash12(cell + vec2(7.3, 41.1));
        best_rad = rad_w;
      } else if (d < f2) {
        f2 = d;
      }
    }
  }

  // 丸まった毛房のドーム形状 (縁がふっくら丸まり、房同士の境界に深い谷ができる)
  float edge_dist = clamp(f2 - f1, 0.0, 1.0);
  float dome = pow(clamp(1.0 - f1 * 1.15, 0.0, 1.0), 0.68) * smoothstep(0.0, 0.28, edge_dist);

  // 房の中でくるんと巻いた短い毛の渦 (カール感)
  float local_r = length(best_diff) / max(best_rad, 0.5);
  float local_a = atan(best_diff.y, best_diff.x);
  float swirl_dir = (best_id > 0.5) ? 1.0 : -1.0;
  float curl = sin(local_r * 13.0 + local_a * 2.0 * swirl_dir + best_id * 6.28318) * 0.5;
  float fine_fluff = (boa_vnoise(uv / curl_w) - 0.5) * 0.75;

  // 高さ (平均値 ~0.46 を引いてゼロ平均化)
  float h_norm = ((dome - 0.46) * 0.86 + (curl * 0.14 + fine_fluff * 0.18) * aa_curl) * aa_tuft;

  // 房と房の隙間の深い陰影 (形を増やさずに厚みを出す要)
  float valley = clamp(1.0 - dome * 1.08, 0.0, 1.0) * aa_tuft;
  float tuft_var = ((best_id - 0.5) * 0.7 + fine_fluff * 0.35 * aa_curl) * aa_tuft;
  float crown = mix(0.55, clamp(dome, 0.0, 1.0), aa_tuft);

  return vec4(h_norm, valley, tuft_var, crown);
}

MatOut mat_boa(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  float size_m = max(m.size, 1.0) * 0.001;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = boa_safe_normalize(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = boa_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = boa_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  vec4 pat;
#if BOA_USE_UV
  pat = boa_eval_tufts_2d(m.uv, size_m, px);
#else
  vec3 Nr = boa_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  vec4 px_p = boa_eval_tufts_2d(m.P.zy, size_m, px);
  vec4 py_p = boa_eval_tufts_2d(m.P.xz, size_m, px);
  vec4 pz_p = boa_eval_tufts_2d(m.P.xy, size_m, px);
  pat = px_p * w.x + py_p * w.y + pz_p * w.z;
#endif

  float h_norm   = pat.x;
  float valley   = pat.y;
  float tuft_var = pat.z;
  float crown    = pat.w;

  // --- 高さ [m] ---
  // ふっくらした毛房の立体感 (~2.2 mm @ depth=1)。遠景では平らに収束
  o.h = h_norm * depth * 0.0022;

  // --- 地の色 (albedo) ---
  // 房の頂部をわずかに明るく、全体をゼロ平均の自然な色むらに
  float crown_lift = (crown - 0.52) * 0.14 * clamp(depth, 0.0, 1.5);
  o.albedo = max(base * (1.0 + tuft_var * 0.14 * vary + crown_lift), vec3(0.0));

  // --- 溝の暗さ (ao) ---
  // 房の隙間にしっかり奥行きを出しつつ、白ボアでも黒汚れにならない下限を維持
  float lum = dot(base, vec3(0.2126, 0.7152, 0.0722));
  float ao_str = mix(0.36, 0.24, smoothstep(0.6, 0.95, lum));
  o.ao = clamp(1.0 - valley * depth * ao_str, 0.58, 1.0);

  // --- ふちの柔らかい光 (spec) ---
  float NdotV = clamp(dot(N, V), 0.001, 1.0);
  float NdotL_raw = dot(N, L);
  float sinV = sqrt(max(1.0 - NdotV * NdotV, 0.0));
  // 厚みのあるボア毛先が逆光・斜光でふわっと光る広いリム
  float rim_pow = mix(2.4, 1.65, rough);
  float soft_rim = pow(sinV, rim_pow) * (0.36 + 0.64 * smoothstep(-0.42, 0.72, NdotL_raw));
  float crown_catch = 0.72 + 0.45 * crown;
  vec3 rim_col = base * 0.75 + vec3(0.26 + 0.24 * lum);

  o.spec = max(rim_col * soft_rim * crown_catch * 0.34 * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}

// ============================================================================
// 10a. 革 (mat_leather)
// 仕様:
//   - しぼのある半つやの革のブーツ。しぼの大きさは 1〜3mm で、大きさをそろえすぎない。
// 参考にした考え方:
//   - ドメインワープ + 重み付き 2x2 Worley ボロノイ (不均一なしぼ粒と皺の谷)
//   - Cook-Torrance GGX + Schlick フレネル (しぼの頂部は艶やか、皺の谷はややマット)
//   - Hoskins (Hash without Sine) / Triplanar Mapping
// ============================================================================

#ifndef LEATHER_USE_UV
#define LEATHER_USE_UV 1
#endif

const float leather_PI = 3.14159265;

float leather_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

vec2 leather_hash22(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.xx + p3.yz) * p3.zy);
}

float leather_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = leather_hash12(i);
  float b = leather_hash12(i + vec2(1.0, 0.0));
  float c = leather_hash12(i + vec2(0.0, 1.0));
  float d = leather_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec3 leather_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

float leather_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.16, 0.46, ratio);
}

// 不均一なしぼ革パターン評価 (2x2 セルラー探索 = 4 回反復/面)
// 戻り値: x = 高さオフセット (平均 0), y = 皺・谷の深さ (0..1),
//         z = 革の自然な色むら (平均 0), w = しぼ頂部の艶度 (0..1)
vec4 leather_eval_grain_2d(vec2 uv, float size_m, float px) {
  float pebble_w = max(size_m, 0.0004);          // しぼ平均径 (初期値 2.0 mm, 1〜3mm 分布)
  float micro_w  = max(pebble_w * 0.30, 0.0002); // 微細なシボ表皮のゆらぎ
  float mottle_w = max(pebble_w * 14.0, 0.015);  // 革の染めむら (~28 mm)

  float aa_pebble = leather_aa_weight(px, pebble_w);
  float aa_micro  = leather_aa_weight(px, micro_w);
  float aa_mottle = leather_aa_weight(px, mottle_w);

  // 広域ドメインワープ + 局所スケール変調で、しぼの大きさが揃いすぎるのを防ぐ
  vec2 p = uv / pebble_w;
  float scale_mod = 0.72 + 0.56 * leather_vnoise(p * 0.22 + vec2(5.2, 11.4));
  vec2 warp = vec2(
    leather_vnoise(p * 0.38 + vec2(2.3, 8.7)) - 0.5,
    leather_vnoise(p * 0.38 + vec2(15.1, 4.2)) - 0.5
  ) * 0.58 * aa_pebble;
  vec2 pw = p * mix(1.0, scale_mod, 0.55 * aa_pebble) + warp;

  vec2 base_cell = floor(pw - 0.5);
  float f1 = 10.0;
  float f2 = 10.0;
  float best_id = 0.0;

  for (int j = 0; j <= 1; j++) {
    for (int i = 0; i <= 1; i++) {
      vec2 cell = base_cell + vec2(float(i), float(j));
      vec2 rnd = leather_hash22(cell);
      vec2 center = cell + vec2(0.5) + (rnd - 0.5) * 0.76;
      // セルごとの重みばらつきで 1mm〜3mm の不揃いなしぼ粒を形成
      float w_size = 0.65 + 0.75 * leather_hash12(cell + vec2(23.1, 9.7));
      float d = length(pw - center) / w_size;
      if (d < f1) {
        f2 = f1;
        f1 = d;
        best_id = leather_hash12(cell + vec2(13.4, 37.9));
      } else if (d < f2) {
        f2 = d;
      }
    }
  }

  // しぼの境界の皺 (f2 - f1 が小さい箇所が細い谷)
  float crease = 1.0 - smoothstep(0.02, 0.24, f2 - f1);
  // しぼ粒の丸い頭 (なだらかに膨らんだ丘)
  float pebble_dome = smoothstep(0.0, 0.26, f2 - f1) * (0.78 + 0.22 * clamp(1.0 - f1 * 0.9, 0.0, 1.0));
  // 微細な革のシボ肌
  float micro_n = (leather_vnoise(uv / micro_w) - 0.5) * aa_micro;
  float mottle = (leather_vnoise(uv / mottle_w) - 0.5) * aa_mottle;

  float h_norm = ((pebble_dome - 0.68) * 0.85 + micro_n * 0.14) * aa_pebble;
  float valley = clamp(crease * 0.88 + clamp(-micro_n, 0.0, 1.0) * 0.15, 0.0, 1.0) * aa_pebble;
  float tone_var = mottle * 0.72 + (best_id - 0.5) * 0.28 * aa_pebble;
  float dome_gloss = mix(0.65, clamp(pebble_dome, 0.0, 1.0), aa_pebble);

  return vec4(h_norm, valley, tone_var, dome_gloss);
}

float leather_d_ggx(float NdotH, float alpha) {
  float a2 = alpha * alpha;
  float d = (NdotH * NdotH) * (a2 - 1.0) + 1.0;
  return a2 / max(leather_PI * d * d, 1e-6);
}

float leather_v_smith(float NdotV, float NdotL, float alpha) {
  float k = alpha * 0.5;
  float gv = NdotV / max(NdotV * (1.0 - k) + k, 1e-5);
  float gl = NdotL / max(NdotL * (1.0 - k) + k, 1e-5);
  return gv * gl / max(4.0 * NdotV * NdotL, 1e-5);
}

MatOut mat_leather(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  float size_m = max(m.size, 0.2) * 0.001;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = leather_safe_normalize(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = leather_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = leather_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  vec4 pat;
#if LEATHER_USE_UV
  pat = leather_eval_grain_2d(m.uv, size_m, px);
#else
  vec3 Nr = leather_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  vec4 px_p = leather_eval_grain_2d(m.P.zy, size_m, px);
  vec4 py_p = leather_eval_grain_2d(m.P.xz, size_m, px);
  vec4 pz_p = leather_eval_grain_2d(m.P.xy, size_m, px);
  pat = px_p * w.x + py_p * w.y + pz_p * w.z;
#endif

  float h_norm     = pat.x;
  float valley     = pat.y;
  float tone_var   = pat.z;
  float dome_gloss = pat.w;

  // --- 高さ [m] ---
  // しぼの確かな凹凸 (~0.28 mm @ depth=1)
  o.h = h_norm * depth * 0.00028;

  // --- 地の色 (albedo) ---
  o.albedo = max(base * (1.0 + tone_var * 0.14 * vary), vec3(0.0));

  // --- 溝の暗さ (ao) ---
  // depth=0 で必ず 1.0
  o.ao = clamp(1.0 - valley * depth * 0.20, 0.78, 1.0);

  // --- 半つや革のスペキュラ (spec) ---
  // しぼの頭は艶があり、皺の谷は粗くなる革特有のコントラスト
  float aa_pebble = leather_aa_weight(px, max(size_m, 0.0004));
  float rough_mod = mix(0.12, -0.05, dome_gloss) * clamp(depth, 0.0, 1.5);
  float aa_comp = (1.0 - aa_pebble) * depth * 0.05;
  float eff_rough = clamp(sqrt(rough * rough + aa_comp * aa_comp) + rough_mod, 0.10, 0.96);
  float alpha = eff_rough * eff_rough;

  vec3 H = leather_safe_normalize(L + V, N);
  float NdotL = clamp(dot(N, L), 0.0, 1.0);
  float NdotV = clamp(dot(N, V), 0.001, 1.0);
  float NdotH = clamp(dot(N, H), 0.0, 1.0);
  float VdotH = clamp(dot(V, H), 0.0, 1.0);

  // 半つや革の誘電体フレネル (F0 = 0.045)
  float F_dir = 0.045 + 0.955 * pow(1.0 - VdotH, 5.0);
  float F_env = 0.045 + 0.955 * pow(1.0 - NdotV, 5.0);

  float D = leather_d_ggx(NdotH, alpha);
  float Vis = leather_v_smith(NdotV, max(NdotL, 0.001), alpha);
  vec3 spec_col = mix(vec3(1.0), base + vec3(0.45), 0.16);
  vec3 spec_direct = spec_col * (D * Vis * F_dir * NdotL) * 0.92;

  // 穏やかな環境光反射 (半つやブーツの立体感)
  vec3 R = reflect(-V, N);
  float sky_b = smoothstep(-0.2 - eff_rough * 0.45, 0.25 + eff_rough * 0.45, R.y);
  vec3 env = mix(vec3(0.11, 0.11, 0.12), vec3(0.68, 0.72, 0.78), sky_b);
  vec3 spec_env = env * F_env * (1.0 - eff_rough * 0.52) * o.ao * 0.45;

  o.spec = max((spec_direct + spec_env) * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}

// ============================================================================
// 10b. ゴム (mat_rubber)
// 仕様:
//   - つやのない靴底。細かい粒と、うっすらした色むらだけにする。
// 参考にした考え方:
//   - 2 オクターブ値ノイズによる微細加硫ゴム粒 + 広域の控えめな色むら
//   - 低艶誘電体マット反射 (広い GGX 分布)
//   - Hoskins (Hash without Sine) / Triplanar Mapping
// ============================================================================

#ifndef RUBBER_USE_UV
#define RUBBER_USE_UV 1
#endif

const float rubber_PI = 3.14159265;

float rubber_hash12(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float rubber_vnoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = rubber_hash12(i);
  float b = rubber_hash12(i + vec2(1.0, 0.0));
  float c = rubber_hash12(i + vec2(0.0, 1.0));
  float d = rubber_hash12(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

vec3 rubber_safe_normalize(vec3 v, vec3 fallback) {
  float len2 = dot(v, v);
  if (len2 < 1e-10) {
    return fallback;
  }
  return v * inversesqrt(len2);
}

float rubber_aa_weight(float px, float period) {
  float ratio = max(px, 0.0) / max(period, 1e-6);
  return 1.0 - smoothstep(0.16, 0.46, ratio);
}

vec3 rubber_eval_2d(vec2 uv, float size_m, float px) {
  float gran_w   = max(size_m, 0.00015);        // 細かいゴム粒 (初期値 0.45 mm)
  float fine_w   = max(gran_w * 0.48, 0.00010); // さらに細かい微粒
  float mottle_w = max(gran_w * 42.0, 0.016);   // うっすらした色むら (~19 mm)

  float aa_gran   = rubber_aa_weight(px, gran_w);
  float aa_fine   = rubber_aa_weight(px, fine_w);
  float aa_mottle = rubber_aa_weight(px, mottle_w);

  float g1 = (rubber_vnoise(uv / gran_w) - 0.5) * aa_gran;
  float g2 = (rubber_vnoise(uv / fine_w + vec2(19.3, 7.1)) - 0.5) * aa_fine;
  float mottle = (rubber_vnoise(uv / mottle_w + vec2(3.7, 13.9)) - 0.5) * aa_mottle;

  float h_norm = g1 * 0.65 + g2 * 0.35;
  float micro_dip = clamp(-h_norm, 0.0, 1.0);
  return vec3(h_norm, micro_dip, mottle);
}

MatOut mat_rubber(MatIn m) {
  MatOut o;
  vec3 base = max(m.base, vec3(0.0));
  float size_m = max(m.size, 0.05) * 0.001;
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = max(m.vary, 0.0);
  float px    = max(m.px, 0.0);

  vec3 N = rubber_safe_normalize(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = rubber_safe_normalize(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = rubber_safe_normalize(m.L, vec3(0.0, 1.0, 0.0));

  vec3 pat;
#if RUBBER_USE_UV
  pat = rubber_eval_2d(m.uv, size_m, px);
#else
  vec3 Nr = rubber_safe_normalize(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = pow(abs(Nr), vec3(4.0));
  w /= max(w.x + w.y + w.z, 1e-6);
  vec3 px_p = rubber_eval_2d(m.P.zy, size_m, px);
  vec3 py_p = rubber_eval_2d(m.P.xz, size_m, px);
  vec3 pz_p = rubber_eval_2d(m.P.xy, size_m, px);
  pat = px_p * w.x + py_p * w.y + pz_p * w.z;
#endif

  float h_norm    = pat.x;
  float micro_dip = pat.y;
  float mottle    = pat.z;

  // --- 高さ [m] ---
  // 細かい靴底ゴム粒 (~0.075 mm @ depth=1)
  o.h = h_norm * depth * 0.000075;

  // --- 地の色 (albedo) ---
  // うっすらした色むらのみ (ゼロ平均)
  o.albedo = max(base * (1.0 + (mottle * 0.11 + h_norm * 0.04) * vary), vec3(0.0));

  // --- 溝の暗さ (ao) ---
  // depth=0 で必ず 1.0
  o.ao = clamp(1.0 - micro_dip * depth * 0.08, 0.90, 1.0);

  // --- つやの無いマットゴム (spec) ---
  vec3 H = rubber_safe_normalize(L + V, N);
  float NdotL = clamp(dot(N, L), 0.0, 1.0);
  float NdotV = clamp(dot(N, V), 0.001, 1.0);
  float NdotH = clamp(dot(N, H), 0.0, 1.0);
  float VdotH = clamp(dot(V, H), 0.0, 1.0);

  float eff_r = clamp(max(rough, 0.68), 0.68, 1.0);
  float a2 = eff_r * eff_r * eff_r * eff_r;
  float d = (NdotH * NdotH) * (a2 - 1.0) + 1.0;
  float D = a2 / max(rubber_PI * d * d, 1e-6);
  float F = 0.035 + 0.35 * pow(1.0 - VdotH, 5.0);
  float broad_spec = D * F * NdotL * 0.18;

  // 極浅いマットな斜め反射のみ
  float grazing_matte = pow(1.0 - NdotV, 4.0) * 0.035;
  vec3 matte_col = mix(vec3(0.85), base + vec3(0.15), 0.35);

  o.spec = max(matte_col * (broad_spec + grazing_matte) * gloss, vec3(0.0));
  o.alpha = 1.0;
  return o;
}
