// ============================================================================
// 太いニット プロシージャル質感 v2 (mat_knit)
// WebGL 2 / GLSL ES 3.00 — 関数のみ（MatIn / MatOut は呼び出し側で定義）
//
// 参考にした考え方:
// - メリヤス編み（Stockinette stitch）の段またぎ V字カプセルモデル（自段＋下2段の最大高さ合成）
// - 3プライ撚り糸の螺旋座標変換と繊維筋
// - セル限定カーブ毛羽（Flyaway wool fibers）と細幅基準のアンチエイリアス
// - Charlie Sheen (Estevez & Kulla 2017) 系の柔らかい羊毛ふち光
// ============================================================================

#ifndef KNIT_USE_UV
#define KNIT_USE_UV 1
#endif

// 安全な正規化
vec3 knit_safe_norm(vec3 v, vec3 fallback) {
  float d = dot(v, v);
  return d < 1e-12 ? fallback : v * inversesqrt(d);
}

// 整数ハッシュ 0..1
float knit_hash3(ivec3 i, int s) {
  uvec3 q = uvec3(i) * uvec3(1597334673u, 3812015801u, 2798796415u);
  uint n = (q.x ^ q.y ^ q.z) + uint(s + 1) * 2654435769u;
  n = (n ^ (n >> 15)) * 2246822519u;
  n = (n ^ (n >> 13)) * 3266489917u;
  return float((n ^ (n >> 16)) >> 8) / 16777216.0;
}

float knit_hash2(ivec2 i, int s) {
  return knit_hash3(ivec3(i, 0), s);
}

// 2D バリューノイズ 0..1
float knit_noise2(vec2 p, int s) {
  vec2 fl = floor(p);
  vec2 fr = p - fl;
  ivec2 i = ivec2(fl);
  vec2 u = fr * fr * (3.0 - 2.0 * fr);
  float a = knit_hash2(i, s);
  float b = knit_hash2(i + ivec2(1, 0), s);
  float c = knit_hash2(i + ivec2(0, 1), s);
  float d = knit_hash2(i + ivec2(1, 1), s);
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

// 3D バリューノイズ 0..1
float knit_noise3(vec3 p, int s) {
  vec3 fl = floor(p);
  vec3 fr = p - fl;
  ivec3 i = ivec3(fl);
  vec3 u = fr * fr * (3.0 - 2.0 * fr);
  ivec2 o = ivec2(1, 0);
  float a0 = mix(knit_hash3(i, s), knit_hash3(i + o.xyy, s), u.x);
  float a1 = mix(knit_hash3(i + o.yxy, s), knit_hash3(i + o.xxy, s), u.x);
  float b0 = mix(knit_hash3(i + o.yyx, s), knit_hash3(i + o.xyx, s), u.x);
  float b1 = mix(knit_hash3(i + o.yxx, s), knit_hash3(i + o.xxx, s), u.x);
  return mix(mix(a0, a1, u.y), mix(b0, b1, u.y), u.z);
}

// 少し外へふくらんだ V字の1本の足を評価する（すべて目の幅=1 の単位系）
// 指示通り: 中央の下 (0.03, 0.10) から外の上 (0.37, 1.28) へ伸びるカプセル、太さ 0.235、段の高さ 0.78
// 上端が次の段 (y=0.78..1.56) へ深く入り込み、下の目から上の目へ切れ目なく連なる
vec4 knit_eval_leg(vec2 lp, float side, ivec2 cellId, int sideIdx) {
  int legSeed = 310 + sideIdx * 17;
  // 足ごとの個体差: 太さ ±10%、明るさ ±15%、ごくわずかな手編み揺らぎ
  float rThick = knit_hash2(cellId, legSeed) * 2.0 - 1.0;     // -1..1
  float rBright = knit_hash2(cellId, legSeed + 1) * 2.0 - 1.0; // -1..1
  float rShiftX = (knit_hash2(cellId, legSeed + 2) - 0.5) * 0.024;
  float rShiftY = (knit_hash2(cellId, legSeed + 3) - 0.5) * 0.024;

  vec2 A = vec2(side * 0.03 + rShiftX, 0.10 + rShiftY);
  vec2 B = vec2(side * 0.37 + rShiftX, 1.28 + rShiftY);

  vec2 AB = B - A;
  float ab2 = max(dot(AB, AB), 1e-6);
  float t = clamp(dot(lp - A, AB) / ab2, 0.0, 1.0);

  // わずかに外へふくらんだ自然な編み糸のカーブ
  float bulge = 4.0 * t * (1.0 - t) * 0.048;
  vec2 center = mix(A, B, t) + vec2(side * bulge, 0.0);

  vec2 tang = normalize(AB + vec2(side * 4.0 * (1.0 - 2.0 * t) * 0.048, 0.0));
  vec2 perp = vec2(-tang.y, tang.x);

  vec2 rel = lp - center;
  float dist = length(rel);
  float rad = 0.235 * (1.0 + 0.10 * rThick);

  float u = clamp(dist / max(rad, 1e-4), 0.0, 1.0);
  float sAcross = clamp(dot(rel, perp) / max(rad, 1e-4), -1.0, 1.0);

  // 断面の丸み（半円）
  float crossProf = sqrt(max(1.0 - u * u, 0.0));
  // 足の両端で沈む山:
  // 下端 (t=0) は前の目の上から立ち上がり、中ほど (t=0.35..0.55) で最も高く、
  // 上端 (t=0.70..1.0) は次の段の根元 (y=0.88) の下へ滑らかに潜り込む
  float arch = sin(clamp(t, 0.0, 1.0) * 3.14159265);
  arch = pow(max(arch, 0.0), 0.72);
  // 下端の立ち上がりを少し早めにし、上端の潜り込みを深くして段の重なり順を自然にする
  float tuck = mix(1.05, 0.42, smoothstep(0.55, 1.0, t));
  float hLeg = crossProf * clamp(0.24 + 0.76 * arch * tuck, 0.0, 1.0);

  return vec4(hLeg, t, sAcross, rBright);
}

// 飛び出した繊細な羊毛の毛羽（20mm 四方に10本以上）
// 太く白い点に見えないよう、0.1mm/px で約1画素幅の繊細な半透明カーブ繊維にする
float knit_flyaway_fuzz(vec2 uv, float px, float sizeMm) {
  float cellM = max(sizeMm, 1.0) * 0.001 * 0.65; // 約4.2mmセル（20mm四方に約22セル）
  float fuzzW = max(sizeMm, 1.0) * 0.001 * 0.015; // 毛の太さ 約0.10mm（繊細な1本毛）
  // 細幅基準のフェード（1画素が毛の太さの 1.2〜2.6倍になったら滑らかに消す）
  float fade = 1.0 - smoothstep(1.2, 2.8, px / max(fuzzW, 1e-5));
  if (fade < 0.005) return 0.0;

  float acc = 0.0;
  // レイヤー1
  vec2 p1 = uv / cellM;
  ivec2 id1 = ivec2(floor(p1));
  vec2 f1 = fract(p1) - 0.5;
  if (knit_hash2(id1, 610) > 0.28) {
    float ang = knit_hash2(id1, 611) * 6.2831853;
    float ca = cos(ang), sa = sin(ang);
    vec2 q = vec2(ca * f1.x - sa * f1.y, sa * f1.x + ca * f1.y);
    float len = mix(0.22, 0.42, knit_hash2(id1, 612));
    float bend = (knit_hash2(id1, 613) - 0.5) * 0.26;
    float tx = clamp(q.x / max(len, 1e-4), -1.0, 1.0);
    float cy = bend * tx * tx;
    float d = length(vec2(q.x - tx * len, q.y - cy));
    float aa = max(px / cellM * 0.9, 0.016);
    float wNorm = max(fuzzW / cellM, 0.014);
    float taper = 1.0 - 0.72 * abs(tx);
    float m1 = (1.0 - smoothstep(wNorm * taper * 0.25, wNorm * taper + aa, d)) * (1.0 - smoothstep(0.60, 1.0, abs(tx)));
    acc = max(acc, m1);
  }
  // レイヤー2（47度回転＋半セルずらし）
  vec2 uvR = vec2(0.682 * uv.x - 0.731 * uv.y, 0.731 * uv.x + 0.682 * uv.y) + vec2(cellM * 0.53);
  vec2 p2 = uvR / (cellM * 1.08);
  ivec2 id2 = ivec2(floor(p2));
  vec2 f2 = fract(p2) - 0.5;
  if (knit_hash2(id2, 640) > 0.34) {
    float ang = knit_hash2(id2, 641) * 6.2831853;
    float ca = cos(ang), sa = sin(ang);
    vec2 q = vec2(ca * f2.x - sa * f2.y, sa * f2.x + ca * f2.y);
    float len = mix(0.20, 0.38, knit_hash2(id2, 642));
    float bend = (knit_hash2(id2, 643) - 0.5) * 0.28;
    float tx = clamp(q.x / max(len, 1e-4), -1.0, 1.0);
    float cy = bend * tx * tx;
    float d = length(vec2(q.x - tx * len, q.y - cy));
    float aa = max(px / (cellM * 1.08) * 0.9, 0.016);
    float wNorm = max(fuzzW / (cellM * 1.08), 0.014);
    float taper = 1.0 - 0.72 * abs(tx);
    float m2 = (1.0 - smoothstep(wNorm * taper * 0.25, wNorm * taper + aa, d)) * (1.0 - smoothstep(0.60, 1.0, abs(tx)));
    acc = max(acc, m2 * 0.90);
  }
  return acc * fade;
}

// 1つの 2D 平面での太いニットを評価（for ループは dr=0..2 の3回のみ）
void knit_eval_2d(
  vec2 uv, float px, float sizeMm, float depth, float vary,
  out float outH, out float outTone, out float outAo,
  out float outFuzz, out float outSpecMod
) {
  float W = max(sizeMm, 0.5) * 0.001; // 目の幅 [m]（規定 size=6.5mm -> 0.0065m）
  float Hrow = 0.78;                  // 段の高さ（目の幅に対する比）
  float rowM = W * Hrow;

  // 機械の格子に見えないよう目の並びを約 5% だけ有機的にゆがめる
  float wx = (knit_noise2(uv / (W * 5.2), 201) - 0.5) * 0.06
           + (knit_noise2(uv / (W * 11.5) + 7.3, 204) - 0.5) * 0.05;
  float wy = (knit_noise2(uv / (W * 5.6) + 3.1, 207) - 0.5) * 0.06
           + (knit_noise2(uv / (W * 12.2) + 11.7, 210) - 0.5) * 0.05;

  vec2 g = vec2(uv.x / W + wx, uv.y / W + wy);
  float colF = floor(g.x);
  int col = int(colF);
  float lx = g.x - colF - 0.5; // -0.5..0.5
  float rowF = floor(g.y / Hrow);
  int row0 = int(rowF);

  // 自分の段(dr=0)と下の2段(dr=1, 2)を調べ、いちばん高い足を残す
  // 隣列の足も1本チェックして列境の連続性を保つ
  float bestH = 0.0;
  float bestT = 0.5;
  float bestS = 0.0;
  float bestRand = 0.0;
  float bestSide = 1.0;
  float secondH = 0.0;
  ivec2 bestCell = ivec2(col, row0);

  int nColOffset = (lx >= 0.0) ? 1 : -1;
  float nSide = (lx >= 0.0) ? -1.0 : 1.0;

  for (int dr = 0; dr <= 2; dr++) {
    int r = row0 - dr;
    float ly = g.y - float(r) * Hrow;
    ivec2 c0 = ivec2(col, r);

    vec4 vL = knit_eval_leg(vec2(lx, ly), -1.0, c0, 0);
    if (vL.x > bestH) {
      secondH = bestH; bestH = vL.x; bestT = vL.y; bestS = vL.z; bestRand = vL.w; bestSide = -1.0; bestCell = c0;
    } else if (vL.x > secondH) {
      secondH = vL.x;
    }

    vec4 vR = knit_eval_leg(vec2(lx, ly), 1.0, c0, 1);
    if (vR.x > bestH) {
      secondH = bestH; bestH = vR.x; bestT = vR.y; bestS = vR.z; bestRand = vR.w; bestSide = 1.0; bestCell = c0;
    } else if (vR.x > secondH) {
      secondH = vR.x;
    }

    ivec2 cN = ivec2(col + nColOffset, r);
    vec4 vN = knit_eval_leg(vec2(lx - float(nColOffset), ly), nSide, cN, nSide < 0.0 ? 0 : 1);
    if (vN.x > bestH) {
      secondH = bestH; bestH = vN.x; bestT = vN.y; bestS = vN.z; bestRand = vN.w; bestSide = nSide; bestCell = cN;
    } else if (vN.x > secondH) {
      secondH = vN.x;
    }
  }

  // --- 細幅基準のアンチエイリアス係数 ---
  float twistPeriod = W / 4.4;
  float twistFade = 1.0 - smoothstep(0.18, 0.55, px / max(twistPeriod, 1e-5));
  float fiberPeriod = W * 0.045;
  float fiberFade = 1.0 - smoothstep(0.20, 0.65, px / max(fiberPeriod, 1e-5));
  float gapWidth = W * 0.20;
  float gapDetailFade = 1.0 - smoothstep(0.22, 0.62, px / max(gapWidth, 1e-5));
  float rowFade = 1.0 - smoothstep(0.18, 0.42, px / max(rowM, 1e-5));
  float waleFade = 1.0 - smoothstep(0.32, 0.85, px / max(W, 1e-5));

  // --- 毛糸の撚り（足の長さ方向 t と横方向 s に沿う3プライ螺旋: 1本に 4本以上の撚り）---
  float plyPhase = knit_hash2(bestCell, 410) * 6.2831853;
  float twistArg = (bestT * 4.4 + bestSide * bestS * 0.68) * 6.2831853 + plyPhase;
  float plyProfile = 0.5 + 0.5 * sin(twistArg);
  float plyCrease = pow(1.0 - plyProfile, 2.0);
  float twistH = (plyProfile - 0.5) * 0.14 * twistFade;

  // --- 足の向きに沿う細い羊毛繊維の筋 ---
  float fiberCoord = (bestS * 7.0 + bestSide * bestT * 4.4) + plyPhase * 0.4;
  float fiberN = knit_noise2(vec2(fiberCoord, bestT * 4.0 + float(bestCell.y) * 1.7), 440) - 0.5;
  float fiberH = fiberN * 0.042 * fiberFade;

  float onYarn = smoothstep(0.02, 0.22, bestH);
  float detailH01 = bestH + (twistH + fiberH) * onYarn;

  // 遠距離用の柔らかい縦畝（縞・格子を出さず、畝の明暗へ滑らかに渡す）
  float waleWave = 0.5 + 0.5 * cos(lx * 6.2831853);
  float farH01 = mix(0.50, 0.34 + 0.36 * waleWave, waleFade);
  float finalH01 = mix(farH01, detailH01, rowFade);

  // 高さは size の 0.30 倍（平均がほぼ 0 になるよう中心値を引く）
  float dScale = clamp(depth, 0.0, 2.0);
  float yarnH = (finalH01 - 0.46) * (W * 0.30) * dScale;

  // 繊細な飛び出した毛羽（近くで 20mm 四方に10本以上、白いゴミや黒影にしない）
  float fuzz = knit_flyaway_fuzz(uv, px, sizeMm);
  outFuzz = fuzz;
  outH = yarnH + fuzz * (W * 0.008) * dScale;

  // --- すき間の ao（近くは 0.30 まで、中ほどでは真っ黒な穴の点列を防ぐ）---
  float overlapSoft = smoothstep(0.0, 0.40, secondH) * 0.20;
  float crevice = smoothstep(0.0, 0.54, bestH + overlapSoft);
  float aoFloor = mix(0.58, 0.30, gapDetailFade);
  float aoClose = mix(aoFloor, 1.0, pow(crevice, 0.85));
  aoClose *= (1.0 - plyCrease * 0.14 * onYarn * twistFade);
  float aoFar = mix(0.88, 0.78 + 0.22 * waleWave, waleFade);
  outAo = clamp(mix(aoFar, aoClose, rowFade), 0.30, 1.0);

  // --- 地の色の変化（足ごとの ±15%＋撚り・毛筋＋中・大の毛糸むら）---
  float vScale = clamp(vary, 0.0, 1.5);
  float legVar = bestRand * 0.15 * rowFade;
  float twistTone = (plyProfile - 0.5) * 0.13 * onYarn * twistFade + fiberN * 0.10 * onYarn * fiberFade;
  float medVar = (knit_noise2(uv / 0.022, 510) - 0.5) * 0.11;
  float bigVar = (knit_noise2(uv / 0.055, 530) - 0.5) * 0.09;
  float farWaleTone = (waleWave - 0.5) * 0.11 * waleFade * (1.0 - rowFade);

  outTone = (legVar + twistTone + medVar + bigVar) * vScale + farWaleTone + fuzz * 0.08;

  // つやの強弱（糸の1本ごと・撚りの山ごとに ±35% 変化）
  outSpecMod = clamp(1.0 + bestRand * 0.35 * rowFade + (plyProfile - 0.5) * 0.40 * twistFade + fuzz * 0.35, 0.45, 1.65);
}

MatOut mat_knit(MatIn m) {
  MatOut o;
  o.alpha = 1.0;

  vec3 N = knit_safe_norm(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V = knit_safe_norm(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L = knit_safe_norm(m.L, vec3(0.0, 1.0, 0.0));
  float px = max(m.px, 1e-6);

  float h = 0.0, tone = 0.0, ao = 1.0, fuzz = 0.0, specMod = 1.0;

#if KNIT_USE_UV
  knit_eval_2d(m.uv, px, m.size, m.depth, m.vary, h, tone, ao, fuzz, specMod);
#else
  vec3 nr = knit_safe_norm(m.Nr, vec3(0.0, 0.0, 1.0));
  vec3 w = max(abs(nr) - 0.2, 0.0);
  w = w * w * w;
  w /= max(w.x + w.y + w.z, 1e-6);
  if (w.x > 0.001) {
    float h0, t0, a0, f0, sm0;
    vec2 uv0 = vec2(nr.x < 0.0 ? m.P.z : -m.P.z, m.P.y);
    knit_eval_2d(uv0, px, m.size, m.depth, m.vary, h0, t0, a0, f0, sm0);
    h += h0 * w.x; tone += t0 * w.x; ao += (a0 - 1.0) * w.x; fuzz += f0 * w.x; specMod += (sm0 - 1.0) * w.x;
  }
  if (w.y > 0.001) {
    float h1, t1, a1, f1, sm1;
    vec2 uv1 = vec2(nr.y < 0.0 ? m.P.x : -m.P.x, m.P.z);
    knit_eval_2d(uv1, px, m.size, m.depth, m.vary, h1, t1, a1, f1, sm1);
    h += h1 * w.y; tone += t1 * w.y; ao += (a1 - 1.0) * w.y; fuzz += f1 * w.y; specMod += (sm1 - 1.0) * w.y;
  }
  if (w.z > 0.001) {
    float h2, t2, a2, f2, sm2;
    vec2 uv2 = vec2(nr.z < 0.0 ? -m.P.x : m.P.x, m.P.y);
    knit_eval_2d(uv2, px, m.size, m.depth, m.vary, h2, t2, a2, f2, sm2);
    h += h2 * w.z; tone += t2 * w.z; ao += (a2 - 1.0) * w.z; fuzz += f2 * w.z; specMod += (sm2 - 1.0) * w.z;
  }
#endif

  float macro3 = (knit_noise3(m.P * 22.0, 580) - 0.5) * 0.06 * clamp(m.vary, 0.0, 1.5);

  vec3 baseCol = max(m.base, vec3(0.0));
  float lift = mix(1.0, 1.11, smoothstep(0.55, 0.95, ao));
  vec3 woolCol = baseCol * clamp((1.0 + tone + macro3) * lift, 0.55, 1.45);
  // 飛び出した細毛は羊毛の延長としてごく自然に明るく馴染ませる
  vec3 fuzzTint = mix(baseCol * 1.18, vec3(0.95, 0.92, 0.86), 0.16);
  o.albedo = max(mix(woolCol, fuzzTint, clamp(fuzz * 0.30, 0.0, 0.36)), vec3(0.0));
  o.h = h;
  o.ao = clamp(ao, 0.30, 1.0);

  // --- 羊毛の柔らかいふち光・毛羽散乱 ---
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float nv = max(dot(N, V), 0.0);
  float nl = max(dot(N, L), 0.0);
  vec3 H = knit_safe_norm(V + L, N);
  float nh = max(dot(N, H), 0.0);

  float sheenPow = mix(2.2, 4.2, rough);
  float sheen = pow(1.0 - nv, sheenPow) * (0.28 + 0.72 * smoothstep(-0.2, 0.6, dot(N, L)));
  float broad = pow(nh, mix(14.0, 4.0, rough)) * nl * 0.08;
  float fuzzRim = fuzz * (0.40 + 0.60 * pow(1.0 - nv, 1.6)) * (0.35 + 0.65 * nl) * 0.11;

  vec3 sheenCol = mix(baseCol, vec3(1.0), 0.30);
  o.spec = max(sheenCol * (sheen * 0.22 + broad + fuzzRim) * specMod * (0.45 + 0.55 * o.ao), vec3(0.0)) * gloss;

  return o;
}
