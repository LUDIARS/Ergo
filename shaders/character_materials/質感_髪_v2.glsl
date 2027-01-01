// ============================================================================
// 髪 プロシージャル質感 v2 (mat_hair)
// WebGL 2 / GLSL ES 3.00 — 関数のみ（MatIn / MatOut は呼び出し側で定義）
//
// 参考にした考え方:
// - Kajiya-Kay (1989) 異方性ヘアスペキュラモデル（接線シフト付き2段ハイライト）
// - Marschner et al. (2003) 髪の R（一次反射）/ TRT（二次内部反射）の色分離とシフト
// - 対数オクターブ受け渡し (Log-domain LOD cascade) による遠距離モアレ防止と筋の維持
// - 3方向投影 (Triplanar mapping) による UV 無しメッシュ対応
// ============================================================================

#ifndef HAIR_USE_UV
#define HAIR_USE_UV 1
#endif

// 安全な正規化
vec3 hair_safe_norm(vec3 v, vec3 fallback) {
  float d = dot(v, v);
  return d < 1e-12 ? fallback : v * inversesqrt(d);
}

// 整数ハッシュ 0..1（3D / 2D / 1D）
float hair_hash3(ivec3 i, int s) {
  uvec3 q = uvec3(i) * uvec3(1597334673u, 3812015801u, 2798796415u);
  uint n = (q.x ^ q.y ^ q.z) + uint(s + 1) * 2654435769u;
  n = (n ^ (n >> 15)) * 2246822519u;
  n = (n ^ (n >> 13)) * 3266489917u;
  return float((n ^ (n >> 16)) >> 8) / 16777216.0;
}

float hair_hash2(ivec2 i, int s) {
  return hair_hash3(ivec3(i, 0), s);
}

float hair_hash1(int i, int s) {
  return hair_hash3(ivec3(i, 0, 0), s);
}

// なめらかな 2D バリューノイズ 0..1
float hair_noise2(vec2 p, int s) {
  vec2 fl = floor(p);
  vec2 fr = p - fl;
  ivec2 i = ivec2(fl);
  vec2 u = fr * fr * (3.0 - 2.0 * fr);
  float a = hair_hash2(i, s);
  float b = hair_hash2(i + ivec2(1, 0), s);
  float c = hair_hash2(i + ivec2(0, 1), s);
  float d = hair_hash2(i + ivec2(1, 1), s);
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

// なめらかな 3D バリューノイズ 0..1
float hair_noise3(vec3 p, int s) {
  vec3 fl = floor(p);
  vec3 fr = p - fl;
  ivec3 i = ivec3(fl);
  vec3 u = fr * fr * (3.0 - 2.0 * fr);
  ivec2 o = ivec2(1, 0);
  float a0 = mix(hair_hash3(i, s), hair_hash3(i + o.xyy, s), u.x);
  float a1 = mix(hair_hash3(i + o.yxy, s), hair_hash3(i + o.xxy, s), u.x);
  float b0 = mix(hair_hash3(i + o.yyx, s), hair_hash3(i + o.xyx, s), u.x);
  float b1 = mix(hair_hash3(i + o.yxx, s), hair_hash3(i + o.xxx, s), u.x);
  return mix(mix(a0, a1, u.y), mix(b0, b1, u.y), u.z);
}

// 1段分の毛筋プロフィール評価（単一高調波の滑らかな断面で、金属波板や木目を防ぐ）
// x = 筋の通し座標（1.0 = 1本分）、y = 毛の流れ方向 [m]、lenY = 筋のゆらぎ周期 [m]
// 戻り値: vec4(
//   x: 筋の明るさ・色の個体差 (-0.5..0.5, 平均0),
//   y: つや位置シフト用の個体差 (-0.5..0.5, 平均0),
//   z: 断面高さ (-0.5..0.5, 平均0、山=+、谷=-),
//   w: 谷の深さ 0..1 (1 = 谷底)
// )
vec4 hair_strand_layer(float x, float y, float lenY, int seed) {
  float invL = 1.0 / max(lenY, 1e-4);
  // 緩やかで揃った毛流れの蛇行（木目のような不規則な波を避ける）
  float sway = (hair_noise2(vec2(x * 0.18, y * invL * 0.45), seed) - 0.5) * 0.30;
  float xs = x + sway;
  float fl = floor(xs);
  float fr = xs - fl;
  int id = int(fl);

  float distEdge = abs(fr - 0.5); // 0=中央、0.5=境目
  // 滑らかな単一余弦の毛断面（平均 0、高周波折り返し無し）
  float hProf = 0.5 * cos(distEdge * 6.2831853);
  // 境目の細い谷（0..1）
  float valley = smoothstep(0.24, 0.50, distEdge);
  valley = valley * valley;

  // 筋ごとの明るさ個体差（流れ方向は滑らかに連続）
  float yIdx = floor(y * invL);
  float yFr = fract(y * invL);
  float ySm = yFr * yFr * (3.0 - 2.0 * yFr);
  float b0 = hair_hash2(ivec2(id, int(yIdx)), seed + 2);
  float b1 = hair_hash2(ivec2(id, int(yIdx) + 1), seed + 2);
  float toneRaw = mix(b0, b1, ySm) - 0.5;
  int idN = (fr < 0.5) ? (id - 1) : (id + 1);
  float bn0 = hair_hash2(ivec2(idN, int(yIdx)), seed + 2);
  float bn1 = hair_hash2(ivec2(idN, int(yIdx) + 1), seed + 2);
  float toneN = mix(bn0, bn1, ySm) - 0.5;
  // 境目で滑らかに繋いで1画素ジャギーを抑える
  float edgeMix = smoothstep(0.32, 0.50, distEdge) * 0.5;
  float tone = mix(toneRaw, toneN, edgeMix);

  // つや位置シフト用の個体差（明るさと独立）
  float s0 = hair_hash2(ivec2(id, int(yIdx)), seed + 5);
  float s1 = hair_hash2(ivec2(id, int(yIdx) + 1), seed + 5);
  float sn0 = hair_hash2(ivec2(idN, int(yIdx)), seed + 5);
  float sn1 = hair_hash2(ivec2(idN, int(yIdx) + 1), seed + 5);
  float shiftVal = mix(mix(s0, s1, ySm), mix(sn0, sn1, ySm), edgeMix) - 0.5;

  return vec4(tone, shiftVal, hProf, valley);
}

// 対数オクターブ受け渡し (調整方針 2の1)
// 1画素より細くなる前に2倍の太さの筋へ混ぜて渡し、遠距離でも45%ほど残す
vec4 hair_strand_lod(vec2 uv, float w0, float lenY, float px, int seed, float farKeep) {
  float wSafe = max(w0, 1e-5);
  float k = log2(max(px * 1.5 / wSafe, 1.0));
  float f = fract(k);
  float n = floor(k);
  float w = wSafe * exp2(n);
  float lA = lenY * exp2(n * 0.45);
  float lB = lenY * exp2((n + 1.0) * 0.45);
  vec4 a = hair_strand_layer(uv.x / w + 13.0 * n, uv.y, lA, seed);
  vec4 b = hair_strand_layer(uv.x / (w * 2.0) + 13.0 * (n + 1.0), uv.y, lB, seed);
  vec4 m = mix(a, b, f);
  float att = mix(1.0, farKeep, clamp(k * 0.34, 0.0, 1.0));
  float hAtt = mix(1.0, farKeep * 0.45, clamp(k * 0.45, 0.0, 1.0));
  return vec4(m.x * att, m.y * att, m.z * hAtt, m.w * hAtt);
}

// 1つの 2D 平面での髪模様を全部計算する
void hair_eval_2d(
  vec2 uv, float px, float sizeMm, float depth, float vary,
  out float outTone, out float outShift, out float outH,
  out float outAo, out float outSpecM, out float outRimM
) {
  float sz = max(sizeMm, 0.05) * 0.001; // [m]（規定 size=2.0mm -> 0.002m）
  float wFine  = sz * 0.16;             // 細い筋: 約0.32mm（幅10mmに約31本）
  float wMed   = sz * 0.75;             // 中の筋: 約1.5mm
  float wClump = sz * 4.0;              // 束: 約8.0mm

  // 大きな毛流れの緩いカーブ（30..50mm の段）
  float macroFlow = (hair_noise2(vec2(uv.x / 0.040, uv.y / 0.16), 101) - 0.5);
  vec2 uvFlow = vec2(uv.x + macroFlow * sz * 1.1, uv.y);

  // 1) 細い筋（LOD受け渡し、遠距離でも46%維持）
  vec4 fLay = hair_strand_lod(uvFlow, wFine, 0.065, px, 110, 0.46);
  // 2) 中の筋（LOD受け渡し、中ほど0.6mmで主役、遠距離でも52%維持）
  vec4 mLay = hair_strand_lod(uvFlow, wMed, 0.11, px, 140, 0.52);
  // 3) 束（8mm幅、遠距離2mmでも束の区別がしっかり残る）
  vec4 cLay = hair_strand_lod(uvFlow, wClump, 0.20, px, 170, 0.68);

  // 根元〜毛先方向の緩やかな流れの濃淡（今の質感に無い奥行き）
  float rootTip = (hair_noise2(vec2(uvFlow.x / 0.025, uvFlow.y / 0.12), 205) - 0.5) * 0.10;
  float bigVar  = (hair_noise2(vec2(uvFlow.x / 0.045, uvFlow.y / 0.18), 220) - 0.5) * 0.11;

  // 地の色の変化: 筋ごとに ±25〜35%（平均0）。絹のように滑らかで木目にならない比率
  float vScale = clamp(vary, 0.0, 1.5);
  float fineTone  = fLay.x * 0.56;  // 約 ±28%
  float medTone   = mLay.x * 0.24;  // 約 ±12%
  float clumpTone = cLay.x * 0.18;  // 約 ±9%
  outTone = (fineTone + medTone + clumpTone + rootTip + bigVar) * vScale;

  // 谷の ao: 3段の谷を重ね、深い谷で 0.40 まで下げる
  // 1本1本の細い谷だけを極端に黒くしないことで、金属波板や木目を防ぎつつ奥行きを出す
  float vDepth = clamp(depth, 0.0, 2.0);
  float aoDrop = (fLay.w * 0.22 + mLay.w * 0.22 + cLay.w * 0.20) * min(vDepth, 1.4);
  outAo = clamp(1.0 - aoDrop, 0.40, 1.0);

  // 高さ h [m]: 細い筋の法線暴れ（ジャギー）を抑え、中・束の丸みで立体感を作る
  float hAmp = sz * 0.14 * vDepth;
  // 細い筋の高さは 0.1mm/px でも滑らかな範囲に留め、斜め視線での粒状化を防ぐ
  float hFineFade  = 1.0 - smoothstep(0.24, 0.72, px / max(wFine, 1e-5));
  float hMedFade   = 1.0 - smoothstep(0.28, 0.90, px / max(wMed, 1e-5));
  float hClumpFade = 1.0 - smoothstep(0.32, 0.90, px / max(wClump, 1e-5));
  outH = hAmp * (
    fLay.z * 0.16 * hFineFade +
    mLay.z * 0.42 * mix(0.28, 1.0, hMedFade) +
    cLay.z * 0.78 * mix(0.55, 1.0, hClumpFade)
  );

  // つやの位置シフト: 細い筋 : 中の筋 : 束 = 1.7 : 1.5 : 1.4（ring_mask 廃止）
  float shiftRaw = (1.7 * fLay.y + 1.5 * mLay.y + 1.4 * cLay.y) / 4.6;
  outShift = shiftRaw * 0.56;

  // 細い筋の明るさでつやの強さを 0.5〜2.0 倍に変える
  float strandBright = clamp(0.5 + fLay.x * 1.10 + mLay.x * 0.40 + fLay.z * 0.25, 0.0, 1.0);
  outSpecM = mix(0.5, 2.0, strandBright * strandBright * (3.0 - 2.0 * strandBright));

  // ふちの光（rim）も筋で切る
  outRimM = clamp(0.55 + fLay.z * 0.65 + mLay.x * 0.55 - fLay.w * 0.55, 0.15, 1.35);
}

// Kajiya-Kay の接線シフト付きつや強度
float hair_kk_lobe(vec3 B, vec3 N, vec3 H, float shift, float exponent) {
  vec3 Bs = hair_safe_norm(B + N * shift, B);
  float bh = clamp(dot(Bs, H), -1.0, 1.0);
  float sinTH = sqrt(max(1.0 - bh * bh, 0.0));
  return pow(sinTH, exponent);
}

MatOut mat_hair(MatIn m) {
  MatOut o;
  o.alpha = 1.0;

  vec3 N = hair_safe_norm(m.N, vec3(0.0, 1.0, 0.0));
  vec3 T = hair_safe_norm(m.T - N * dot(m.T, N), vec3(1.0, 0.0, 0.0));
  vec3 B = hair_safe_norm(cross(N, T), vec3(0.0, 1.0, 0.0));
  vec3 V = hair_safe_norm(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = hair_safe_norm(m.L, vec3(0.0, 1.0, 0.0));
  float px = max(m.px, 1e-6);

  float tone = 0.0, shift = 0.0, h = 0.0, ao = 1.0, specM = 1.0, rimM = 1.0;

#if HAIR_USE_UV
  hair_eval_2d(m.uv, px, m.size, m.depth, m.vary, tone, shift, h, ao, specM, rimM);
#else
  vec3 nr = hair_safe_norm(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = max(abs(nr) - 0.2, 0.0);
  w = w * w * w;
  w /= max(w.x + w.y + w.z, 1e-6);
  if (w.x > 0.001) {
    float t0, s0, h0, a0, sm0, rm0;
    vec2 uv0 = vec2(nr.x < 0.0 ? m.P.z : -m.P.z, m.P.y);
    hair_eval_2d(uv0, px, m.size, m.depth, m.vary, t0, s0, h0, a0, sm0, rm0);
    tone += t0 * w.x; shift += s0 * w.x; h += h0 * w.x; ao += (a0 - 1.0) * w.x; specM += (sm0 - 1.0) * w.x; rimM += (rm0 - 1.0) * w.x;
  }
  if (w.y > 0.001) {
    float t1, s1, h1, a1, sm1, rm1;
    vec2 uv1 = vec2(nr.y < 0.0 ? m.P.x : -m.P.x, m.P.z);
    hair_eval_2d(uv1, px, m.size, m.depth, m.vary, t1, s1, h1, a1, sm1, rm1);
    tone += t1 * w.y; shift += s1 * w.y; h += h1 * w.y; ao += (a1 - 1.0) * w.y; specM += (sm1 - 1.0) * w.y; rimM += (rm1 - 1.0) * w.y;
  }
  if (w.z > 0.001) {
    float t2, s2, h2, a2, sm2, rm2;
    vec2 uv2 = vec2(nr.z < 0.0 ? -m.P.x : m.P.x, m.P.y);
    hair_eval_2d(uv2, px, m.size, m.depth, m.vary, t2, s2, h2, a2, sm2, rm2);
    tone += t2 * w.z; shift += s2 * w.z; h += h2 * w.z; ao += (a2 - 1.0) * w.z; specM += (sm2 - 1.0) * w.z; rimM += (rm2 - 1.0) * w.z;
  }
#endif

  // 3D のごく弱い大域むら（根元〜毛先・頭頂〜毛先の立体感）
  float macro3 = (hair_noise3(m.P * 8.5, 250) - 0.5) * 0.08 * clamp(m.vary, 0.0, 1.5);

  // 谷の ao による平均低下を山の側で補い、広い面の平均を base の ±5% 以内に保つ
  float aoComp = 1.0 + (1.0 - ao) * 0.12;
  float albedoMul = clamp((1.0 + tone + macro3) * aoComp, 0.58, 1.44);
  vec3 baseCol = max(m.base, vec3(0.0));
  vec3 deepBase = pow(max(baseCol, vec3(1e-5)), vec3(1.10));
  vec3 litBase = mix(baseCol, sqrt(max(baseCol, vec3(1e-5))), 0.16);
  vec3 tintedBase = tone < 0.0
    ? mix(baseCol, deepBase, clamp(-tone * 1.3, 0.0, 0.40))
    : mix(baseCol, litBase, clamp(tone * 1.0, 0.0, 0.30));
  o.albedo = max(tintedBase * albedoMul, vec3(0.0));
  o.h = h;
  o.ao = clamp(ao, 0.40, 1.0);

  // --- つや（Kajiya-Kay / Marschner 2段＋筋で切ったふちの光）---
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  vec3 H = hair_safe_norm(V + L, N);
  float nv = max(dot(N, V), 0.0);
  float vis = smoothstep(-0.10, 0.25, dot(N, L)) * smoothstep(0.0, 0.15, nv);

  // 1本目のつや (R): 地の色 0.6 : 白 0.4、強さは v1 の半分、細い筋の明るさで 0.5..2.0 倍
  float exp1 = mix(105.0, 16.0, rough * rough);
  float lobe1 = hair_kk_lobe(B, N, H, -0.05 + shift, exp1);
  float lobe1b = hair_kk_lobe(B, N, H, -0.05 + shift * 1.32, exp1 * 1.40);
  float spec1Mask = (0.60 * lobe1 + 0.40 * lobe1b) * specM;
  // 地の色 0.6 : 白 0.4（青い髪では澄んだ明るい青に光り、灰色や真っ白に浮かない）
  vec3 col1 = mix(baseCol, vec3(1.0), 0.40);
  float spec1Amt = 0.32 * spec1Mask / (1.0 + 0.38 * spec1Mask);

  // 2本目のつや (TRT): 髪の色が濃く乗る広い帯
  float exp2 = mix(26.0, 6.5, rough);
  float lobe2 = hair_kk_lobe(B, N, H, 0.12 + shift * 0.90, exp2);
  vec3 col2 = mix(baseCol, sqrt(max(baseCol, vec3(1e-5))), 0.42) * 1.30;
  float spec2Amt = 0.22 * lobe2 * mix(0.60, 1.50, clamp((specM - 0.5) / 1.5, 0.0, 1.0));

  // ふちの光 (Rim): 筋で切る
  float fres = pow(1.0 - nv, 3.2);
  float rimL = 0.35 + 0.65 * smoothstep(-0.25, 0.55, dot(N, L));
  vec3 rimCol = mix(baseCol * 1.35, vec3(1.0), 0.30);
  vec3 rimSpec = rimCol * fres * rimL * rimM * 0.20;

  float grooveDamp = mix(0.45, 1.0, (o.ao - 0.40) / 0.60);
  o.spec = max((col1 * spec1Amt + col2 * spec2Amt) * vis * grooveDamp + rimSpec, vec3(0.0)) * gloss;

  return o;
}
