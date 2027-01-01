// ============================================================================
// 汎用プロシージャル質感 EX: Matsynth着想・自然/3D実心/動的地面 5種 v1
// (GLSL ES 3.00 / WebGL 2 — 関数のみ。事前に 共通の部品_mx_v1.glsl を読み込むこと)
//
// 収録マテリアル:
//   1. mat_cobblestone    / mat_cobblestone_ex    : 花崗岩の石畳（超近接結晶・目地苔）
//   2. mat_weathered_rock / mat_weathered_rock_ex : 風化した層状岩（UV不要3D実心・亀裂・地衣類）
//   3. mat_leaf_litter    / mat_leaf_litter_ex    : 落葉・腐葉土（多段階腐敗スタック）
//   4. mat_solid_timber   / mat_solid_timber_ex   : 3D実心木材（任意切断面に年輪・放射組織が貫通）
//   5. mat_dynamic_ground / mat_dynamic_ground_ex : 動的地面（車轍・積水・乾燥ひび・草再生）
// ============================================================================

// ----------------------------------------------------------------------------
// 1. 花崗岩の石畳 (mat_cobblestone)
// 参考にした考え方:
//   - Worley (1996) 3x3 セルラーボロノイ + 欧州扇形(Bogenpflaster)極座標配置
//   - 対数オクターブ微細結晶 LOD（超近接 0.05mm/px まで結晶感を保持）
//   - Cook-Torrance GGX + Schlick Fresnel による鉱物粒キラつき
// ----------------------------------------------------------------------------

#ifndef COBBLESTONE_USE_UV
#define COBBLESTONE_USE_UV 0
#endif
#ifndef COBBLESTONE_KIND
#define COBBLESTONE_KIND 0
#endif

// 不揃いな石畳セル評価（3x3探索、戻り値: x=石内距離0..1, y=石縁幅, z=石ID乱数, w=石高さ0..1）
vec4 cobble_layout_2d(vec2 p, float stoneM, int kind, out vec2 stoneLocal, out float stoneTilt) {
  float invS = 1.0 / max(stoneM, 1e-4);
  vec2 q = p * invS;

  if (kind == 1) {
    // 扇形（欧州風小舗石 Bogenpflaster）
    float archW = 6.2;
    vec2 g = q / archW;
    float row = floor(g.y);
    float gx = g.x + mod(row, 2.0) * 0.5;
    float col = floor(gx);
    vec2 loc = vec2(fract(gx) - 0.5, fract(g.y));
    float r = length(loc) * archW;
    float ang = atan(loc.y, loc.x);
    float ring = floor(r);
    float rf = fract(r);
    float count = max(floor(ring * 3.14159 + 3.0), 3.0);
    float aCoord = (ang + 3.14159265) / 6.2831853 * count + ring * 0.37;
    float seg = floor(aCoord);
    float af = fract(aCoord);
    ivec2 cid = ivec2(int(col * 31.0 + seg), int(row * 19.0 + ring));
    float id = mx_hash(cid, 7101);
    float jx = (mx_hash(cid, 7102) - 0.5) * 0.08;
    float jy = (mx_hash(cid, 7103) - 0.5) * 0.08;
    vec2 dEdge = vec2(min(af, 1.0 - af), min(rf, 1.0 - rf));
    float edge = min(dEdge.x, dEdge.y);
    float warp = (mx_noise(q * 2.8, 7104) - 0.5) * 0.07;
    float eDist = max(edge + warp, 0.0);
    float bevel = smoothstep(0.055, 0.20, eDist);
    float dome = sqrt(max(1.0 - clamp(length((vec2(af, rf) - 0.5) * 1.45), 0.0, 1.0), 0.0));
    stoneLocal = vec2(af + jx, rf + jy);
    stoneTilt = (mx_hash(cid, 7105) - 0.5) * 0.35 * (af - 0.5) + (mx_hash(cid, 7106) - 0.5) * 0.35 * (rf - 0.5);
    float h = bevel * (0.62 + 0.26 * dome + (mx_hash(cid, 7107) - 0.5) * 0.20 + stoneTilt);
    return vec4(bevel, eDist, id, clamp(h, 0.0, 1.15));
  }

  // 乱張り・千鳥敷き花崗岩石畳（3x3 ボロノイを縦横比 1.35:1 で有機的に配置）
  vec2 qs = vec2(q.x * 0.78, q.y * 1.05);
  // 石の輪郭に自然な手割り感を与える微弱ワープ
  vec2 wOff = vec2(mx_noise(qs * 2.4, 7110) - 0.5, mx_noise(qs * 2.4 + 13.7, 7111) - 0.5) * 0.14;
  vec2 qw = qs + wOff;
  ivec2 b = ivec2(floor(qw));
  float d1 = 9.0, d2 = 9.0;
  float id = 0.0;
  vec2 bestRel = vec2(0.0);
  ivec2 bestC = b;

  for (int j = -1; j <= 1; j++) {
    for (int i = -1; i <= 1; i++) {
      ivec2 c = b + ivec2(i, j);
      float rowShift = mod(float(c.y), 2.0) * 0.38;
      vec2 rnd = vec2(mx_hash(c, 7120), mx_hash(c, 7121));
      vec2 center = vec2(c) + vec2(0.5 + (rnd.x - 0.5) * 0.44 + rowShift - 0.19, 0.5 + (rnd.y - 0.5) * 0.46);
      vec2 rel = qw - center;
      // 少し角張った石板（L2 と L∞ のブレンド）
      float dl2 = length(rel);
      float dlinf = max(abs(rel.x), abs(rel.y));
      float d = mix(dl2, dlinf, 0.36);
      if (d < d1) {
        d2 = d1; d1 = d;
        id = mx_hash(c, 7122);
        bestRel = rel;
        bestC = c;
      } else if (d < d2) {
        d2 = d;
      }
    }
  }

  float edgeDist = max(d2 - d1, 0.0);
  // 石の欠け・面取り
  float chip = (mx_noise(qs * 9.5 + bestRel * 2.0, 7130) - 0.5) * 0.035;
  float e = max(edgeDist + chip, 0.0);
  float stoneMask = smoothstep(0.065, 0.175, e);
  float pillow = smoothstep(0.065, 0.36, e);
  float rndH = (mx_hash(bestC, 7124) - 0.5) * 0.22;
  float tx = (mx_hash(bestC, 7125) - 0.5) * 0.32;
  float ty = (mx_hash(bestC, 7126) - 0.5) * 0.32;
  stoneTilt = bestRel.x * tx + bestRel.y * ty;
  stoneLocal = bestRel;
  float h = stoneMask * (0.64 + 0.24 * pillow + rndH + stoneTilt);
  return vec4(stoneMask, e, id, clamp(h, 0.0, 1.15));
}

// 花崗岩の無限ズーム結晶詳細（0.05mm/px でも石英・長石・黒雲母の結晶感を維持）
void cobble_granite_crystals(vec3 P, float px, float stoneId, out float cAlbedo, out float cSparkle, out float cMicroH) {
  // 対数LODで2段の結晶スケールを滑らかに受け渡す
  float w0 = 0.0014; // 1.4mm 基準結晶（0.05mm/px では極微細結晶も追加）
  float k = log2(max(px * 1.6 / w0, 1.0));
  float f = fract(k);
  float n = floor(k);
  float wA = w0 * exp2(n);
  vec3 off = vec3(stoneId * 17.3, stoneId * 31.7, stoneId * 11.1);

  float gA = mx_noise(P / wA + off, 7140);
  float gB = mx_noise(P / (wA * 2.0) + off + 9.1, 7141);
  float gMid = mix(gA, gB, f);

  // 超近接（0.05〜0.3mm/px）用の極微細結晶 0.28mm
  float fUltra = mx_fade(px, 0.00028);
  float gUltra = mx_noise(P / 0.00028 + off * 1.7, 7145);

  // 黒雲母の黒点・石英の明点・長石の中間粒
  float biotite = smoothstep(0.76, 0.90, gMid) * 0.45 + smoothstep(0.78, 0.92, gUltra) * 0.35 * fUltra;
  float quartz  = smoothstep(0.74, 0.92, mx_noise(P / (wA * 0.85) + off + 21.3, 7148));
  float fadeK = mix(1.0, 0.30, clamp(k * 0.28, 0.0, 1.0));

  cAlbedo = ((quartz * 0.22 - biotite * 0.38) + (gUltra - 0.5) * 0.16 * fUltra) * fadeK;
  cSparkle = clamp(quartz * (0.45 + 0.55 * smoothstep(0.65, 0.92, gUltra) * fUltra), 0.0, 1.0) * fadeK;
  cMicroH = ((gMid - 0.5) * 0.65 + (gUltra - 0.5) * 0.45 * fUltra) * fadeK;
}

MatOut mat_cobblestone_ex(MatIn m, MatEx e, out MatAdd a) {
  a = mx_add0();
  MatOut o;
  o.alpha = 1.0;

  vec3 N0 = mx_safe(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V  = mx_safe(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L  = mx_safe(m.L, vec3(0.0, 1.0, 0.0));
  float px = max(m.px, 1e-6);
  float stoneM = max(m.size, 5.0) * 0.001; // 既定 90mm -> 0.09m
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = clamp(m.vary, 0.0, 1.5);

  vec3 baseCol = max(m.base, vec3(0.0));
  // 2つ目の色: 目地・苔の混じった砂色（既定 #5b574e リニア）
  vec3 mortarDef = vec3(0.1046, 0.0953, 0.0762);
  vec3 mortarCol = (e.sub.x < 0.0) ? mortarDef : max(e.sub, vec3(0.0));

  vec4 st = vec4(0.0);
  vec2 stLoc = vec2(0.0);
  float stTilt = 0.0;

#if COBBLESTONE_USE_UV
  st = cobble_layout_2d(m.uv, stoneM, COBBLESTONE_KIND, stLoc, stTilt);
#else
  vec3 w = mx_tri(m.Nr);
  if (w.x > 0.001) {
    vec2 l0; float t0;
    vec4 s0 = cobble_layout_2d(mx_plane(m, 0), stoneM, COBBLESTONE_KIND, l0, t0);
    st += s0 * w.x; stLoc += l0 * w.x; stTilt += t0 * w.x;
  }
  if (w.y > 0.001) {
    vec2 l1; float t1;
    vec4 s1 = cobble_layout_2d(mx_plane(m, 1), stoneM, COBBLESTONE_KIND, l1, t1);
    st += s1 * w.y; stLoc += l1 * w.y; stTilt += t1 * w.y;
  }
  if (w.z > 0.001) {
    vec2 l2; float t2;
    vec4 s2 = cobble_layout_2d(mx_plane(m, 2), stoneM, COBBLESTONE_KIND, l2, t2);
    st += s2 * w.z; stLoc += l2 * w.z; stTilt += t2 * w.z;
  }
#endif

  float fStone = mx_fade(px, stoneM * 0.25);
  float fJoint = mx_fade(px, stoneM * 0.10);
  float stoneMask = mix(0.84, st.x, fJoint);
  float stoneId = st.z;

  // 花崗岩の結晶詳細（3D実心、無限ズーム）
  float cAlb, cSpark, cMicroH;
  cobble_granite_crystals(m.P, px, stoneId, cAlb, cSpark, cMicroH);

  // 10m 四方でも繰り返さない大域むら（0.6m / 2.2m）
  float macro1 = mx_fbm(m.P / 0.55, px / 0.55, 7150) - 0.5;
  float macro2 = mx_noise(m.P / 2.2, 7160) - 0.5;

  // 石ごとの鉱物色差（暖グレー〜冷グレー・明暗差）
  float idBright = (stoneId - 0.5) * 0.30 * vary * fStone;
  float idWarm   = (fract(stoneId * 13.73) - 0.5) * 0.10 * vary * fStone;
  vec3 stoneTone = baseCol * (1.0 + idBright + cAlb * (0.55 + 0.45 * vary) + macro1 * 0.18 * vary + macro2 * 0.14 * vary);
  stoneTone *= vec3(1.0 + idWarm, 1.0 + idWarm * 0.25, 1.0 - idWarm);

  // 踏み減り・角の微細な白み（縁が少し明るく擦れる）
  float edgeWear = smoothstep(0.22, 0.08, st.y) * stoneMask * fJoint;
  stoneTone = mix(stoneTone, stoneTone * 1.12 + vec3(0.015), edgeWear * 0.35);

  // 目地の砂粒と湿った苔（e.cave で目地の苔・暗さが強まる）
  float sandGrit = (mx_noise(m.P / 0.0025, 7170) - 0.5) * mx_fade(px, 0.0025);
  float mossNoise = mx_fbm(m.P / 0.045, px / 0.045, 7180);
  float mossMask = smoothstep(0.56 - e.cave * 0.22, 0.78 - e.cave * 0.15, mossNoise) * (1.0 - stoneMask);
  vec3 mossCol = vec3(0.06, 0.11, 0.03);
  vec3 jointCol = mix(mortarCol * (1.0 + sandGrit * 0.35), mossCol, mossMask * 0.65);

  // 高さ [m]: 石の立体（既定 4.5mm）＋微細結晶凹凸＋目地砂粒
  float hAmp = stoneM * 0.050 * depth;
  float hStone = (mix(0.62, st.w, fStone) - 0.58) * hAmp;
  float hMicro = (cMicroH * stoneMask * 0.00028 + sandGrit * (1.0 - stoneMask) * 0.00045) * depth * (stoneM / 0.09);
  o.h = hStone + hMicro;

  // 法線・つや（石の面は結晶キラつき、目地は完全マット）
  vec3 N = mx_bump(N0, o.h);
  float nv = max(dot(N, V), 0.0);
  float effRough = clamp(mix(0.95, rough + (1.0 - fStone) * 0.12 - cSpark * 0.22, stoneMask), 0.08, 1.0);
  float specBase = mx_ggx(N, V, L, effRough, 0.04);
  vec3 env = mx_env(reflect(-V, N), L, effRough) * mx_fres(nv, effRough, 0.04);
  // 石英粒の微細な輝き
  float glint = mx_ggx(N, V, L, max(effRough * 0.38, 0.06), 0.06) * cSpark * stoneMask * 0.55;
  o.spec = max((vec3(specBase + glint) + env) * gloss * mix(0.12, 1.0, stoneMask), vec3(0.0));

  o.albedo = max(mix(jointCol, stoneTone, stoneMask), vec3(0.0));
  float jointAo = mix(0.36, 1.0, smoothstep(0.02, 0.24, st.y));
  o.ao = clamp(mix(0.90, jointAo, fJoint) * (1.0 - e.cave * 0.22), 0.32, 1.0);
  return o;
}

MatOut mat_cobblestone(MatIn m) {
  MatAdd a; MatOut o = mat_cobblestone_ex(m, mx_ex0(), a);
  o.spec += a.emit; return o;
}

// ----------------------------------------------------------------------------
// 2. 風化した層状岩 (mat_weathered_rock)
// 参考にした考え方:
//   - 3D 実心堆積地層関数（UV完全不要・任意切断面で地層と亀裂が連続貫通）
//   - ドメインワープ付き3D亀裂網 + 物理風化（上向き面の地衣類・角の欠け白化）
// ----------------------------------------------------------------------------

#ifndef WEATHEREDROCK_USE_UV
#define WEATHEREDROCK_USE_UV 0
#endif
#ifndef WEATHEREDROCK_KIND
#define WEATHEREDROCK_KIND 0
#endif

MatOut mat_weathered_rock_ex(MatIn m, MatEx e, out MatAdd a) {
  a = mx_add0();
  MatOut o;
  o.alpha = 1.0;

  vec3 N0 = mx_safe(m.N, vec3(0.0, 1.0, 0.0));
  vec3 Nr = mx_safe(m.Nr, vec3(0.0, 1.0, 0.0));
  vec3 V  = mx_safe(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L  = mx_safe(m.L, vec3(0.0, 1.0, 0.0));
  float px = max(m.px, 1e-6);
  float sc = max(m.size, 2.0) * 0.001; // 既定 35mm -> 0.035m（地層/割目スケール）
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = clamp(m.vary, 0.0, 1.5);

  vec3 baseCol = max(m.base, vec3(0.0));
  // 2つ目の色: 地衣類・風化苔（既定 #6b7650 リニア）
  vec3 lichenDef = vec3(0.147, 0.181, 0.080);
  vec3 lichenCol = (e.sub.x < 0.0) ? lichenDef : max(e.sub, vec3(0.0));

  // UV不要の3D実心座標（USE_UV=1 でも 3D空間座標に uv を反映して整合性を維持）
#if WEATHEREDROCK_USE_UV
  vec3 P3 = vec3(m.uv.x, m.uv.y, m.P.z * 0.35);
#else
  vec3 P3 = m.P;
#endif

  // 1) 褶曲した3D堆積地層
  float fold1 = mx_fbm(P3 / (sc * 6.5), px / (sc * 6.5), 7200) - 0.5;
  float fold2 = mx_noise(P3 / 0.85, 7210) - 0.5;
  float strataY = P3.y / sc + fold1 * 3.8 + fold2 * 4.5 + P3.x * 0.15 / sc;
  float fStrata = mx_fade(px, sc * 0.35);
  float strataWave = sin(strataY * 6.2831853);
  float strataStep = fract(strataY * 0.5);
  float strataBand = (mx_noise(vec2(floor(strataY * 1.3), fold1 * 2.0), 7220) - 0.5) * fStrata;

  // 2) 3D亀裂・剥離面（リッジドFBM）
  float r1 = abs(mx_fbm(P3 / (sc * 1.6) + vec3(fold1 * 0.8), px / (sc * 1.6), 7230) - 0.5) * 2.0;
  float r2 = abs(mx_fbm(P3.yzx / (sc * 0.55) + 11.4, px / (sc * 0.55), 7240) - 0.5) * 2.0;
  float fCrack1 = mx_fade(px, sc * 0.18);
  float fCrack2 = mx_fade(px, sc * 0.08);
  float crackMajor = (1.0 - smoothstep(0.02, 0.13, r1)) * fCrack1;
  float crackFine  = (1.0 - smoothstep(0.02, 0.10, r2)) * fCrack2;
  float crack = clamp(crackMajor + crackFine * 0.65, 0.0, 1.0);

  // 3) 無限ズーム微細鉱物ざらつき（0.05mm/px まで破綻しない対数LOD）
  float gW0 = 0.0005;
  float gk = log2(max(px * 1.6 / gW0, 1.0));
  float gA = mx_noise(P3 / (gW0 * exp2(floor(gk))), 7250);
  float gB = mx_noise(P3 / (gW0 * exp2(floor(gk) + 1.0)) + 5.7, 7251);
  float microGrain = (mix(gA, gB, fract(gk)) - 0.5) * mix(1.0, 0.25, clamp(gk * 0.30, 0.0, 1.0));

  // 4) 種類切り替え（0=層状堆積岩, 1=角張った風化花崗岩塊）
  float rockRelief = 0.0;
  if (WEATHEREDROCK_KIND == 0) {
    float ledge = (smoothstep(0.15, 0.85, strataStep) - 0.5) * 0.72 * fStrata + strataWave * 0.24 * fStrata;
    rockRelief = ledge * 0.65 + (r1 - 0.45) * 0.45 * fCrack1 - crack * 0.55 + microGrain * 0.14;
  } else {
    float blockH = (r1 * 0.65 + r2 * 0.35 - 0.45) * fCrack1;
    rockRelief = blockH * 0.85 - crack * 0.65 + microGrain * 0.18;
  }

  // 高さ [m]（既定 ~3.2mm）
  o.h = rockRelief * (sc * 0.095) * depth;

  // 5) 物理風化: 上向き面の地衣類・角の欠け白化・くぼみの暗さ
  float upMask = smoothstep(0.28, 0.72, Nr.y);
  float lichN = mx_fbm(P3 / (sc * 2.4), px / (sc * 2.4), 7260);
  float lichDot = mx_noise(P3 / 0.004, 7270) * mx_fade(px, 0.004);
  float lichMask = smoothstep(0.50, 0.72, lichN + upMask * 0.18 + (lichDot - 0.5) * 0.25 - crack * 0.35) * upMask;
  float macroCol = (mx_noise(P3 / 1.4, 7280) - 0.5) * 0.18 * vary;

  // 層ごとの鉱物色差（酸化鉄の暖み・頁岩の冷たみ）
  vec3 warmTint = vec3(1.12, 0.99, 0.88);
  vec3 coolTint = vec3(0.89, 0.95, 1.04);
  vec3 strataTint = mix(coolTint, warmTint, clamp(0.5 + strataBand * 1.4, 0.0, 1.0));
  vec3 rockCol = baseCol * strataTint * (1.0 + strataBand * 0.42 * vary + microGrain * 0.24 * vary + macroCol);
  // 出っ張った角（e.edge）は風化剥離でわずかに明るく乾く
  rockCol = mix(rockCol, rockCol * 1.18 + vec3(0.02), clamp(e.edge * 0.45, 0.0, 0.45));
  // 亀裂内は暗く風化土が溜まる
  rockCol = mix(rockCol, rockCol * 0.42, crack * 0.72);
  // 地衣類合成
  vec3 lCol = lichenCol * (0.85 + 0.30 * lichDot);
  o.albedo = max(mix(rockCol, lCol, lichMask * 0.65), vec3(0.0));

  vec3 N = mx_bump(N0, o.h);
  float nv = max(dot(N, V), 0.0);
  float effRough = clamp(mix(rough, 0.96, lichMask) + (1.0 - fCrack1) * 0.08 + crack * 0.12, 0.10, 1.0);
  float ggx = mx_ggx(N, V, L, effRough, 0.04);
  vec3 env = mx_env(reflect(-V, N), L, effRough) * mx_fres(nv, effRough, 0.04);
  // 鉱物微結晶のわずかなきらめき
  float sparkle = mx_ggx(N, V, L, 0.16, 0.05) * smoothstep(0.32, 0.48, microGrain) * (1.0 - lichMask) * 0.35;
  o.spec = max((vec3(ggx + sparkle) + env) * gloss * (1.0 - crack * 0.7), vec3(0.0));

  float aoCrack = 1.0 - crack * 0.62;
  o.ao = clamp(aoCrack * (1.0 - e.cave * 0.25), 0.32, 1.0);
  return o;
}

MatOut mat_weathered_rock(MatIn m) {
  MatAdd a; MatOut o = mat_weathered_rock_ex(m, mx_ex0(), a);
  o.spec += a.emit; return o;
}

// ----------------------------------------------------------------------------
// 3. 落葉・腐葉土 (mat_leaf_litter)
// 参考にした考え方:
//   - 物理腐敗過程（新鮮な紅葉 → 乾燥カール → 暗色湿潤分解 → 腐葉土）の多層スタック
//   - 3x3 セル探索による切れ目の無い楕円葉・主脈/側脈・葉縁カール
// ----------------------------------------------------------------------------

#ifndef LEAFLITTER_USE_UV
#define LEAFLITTER_USE_UV 0
#endif
#ifndef LEAFLITTER_KIND
#define LEAFLITTER_KIND 0
#endif

// 1枚の落ち葉レイヤーを 3x3 セルで評価
// 戻り値: vec4(leafMask 0..1, leafH 0..1, decay01 0..1, veinAndTone -0.5..0.5)
vec4 litter_eval_layer(vec2 p, float leafM, float px, int seed, float decayBias) {
  vec2 q = p / max(leafM, 1e-4);
  ivec2 b = ivec2(floor(q));
  float fLeaf = mx_fade(px, leafM * 0.14);
  float fVein = mx_fade(px, leafM * 0.045);

  float bestMask = 0.0;
  float bestH = 0.0;
  float bestDecay = decayBias;
  float bestVein = 0.0;
  float bestPri = -1.0;

  for (int j = -1; j <= 1; j++) {
    for (int i = -1; i <= 1; i++) {
      ivec2 c = b + ivec2(i, j);
      float occ = mx_hash(c, seed);
      if (occ < 0.22) continue;
      vec2 ctr = vec2(c) + 0.5 + (vec2(mx_hash(c, seed + 1), mx_hash(c, seed + 2)) - 0.5) * 0.78;
      float ang = mx_hash(c, seed + 3) * 6.2831853;
      float ca = cos(ang), sa = sin(ang);
      vec2 d = q - ctr;
      vec2 r = vec2(ca * d.x - sa * d.y, sa * d.x + ca * d.y);

      float lScale = mix(0.68, 1.18, mx_hash(c, seed + 4));
      r /= lScale;
      // 葉のわずかな曲がり（乾燥による反り）
      float bend = (mx_hash(c, seed + 5) - 0.5) * 0.35;
      r.x += bend * r.y * r.y;

      // 尖った広葉樹の葉シルエット（長さ 1.0, 幅 0.52）
      float yNorm = clamp(r.y * 1.45, -1.0, 1.0);
      float widthProf = max(cos(yNorm * 1.5707963), 0.0);
      widthProf = pow(widthProf, 0.72) * (1.0 - 0.22 * yNorm); // 先端がやや細く尖る
      float xDist = abs(r.x) / max(0.32 * widthProf, 0.008);
      float yDist = abs(r.y) * 1.45;
      float sdf = max(xDist - 1.0, yDist - 1.0);

      // 虫食い・腐敗欠け
      float decay = clamp(decayBias + (mx_hash(c, seed + 6) - 0.5) * 0.55, 0.0, 1.0);
      float notch = (mx_noise(r * 7.5 + float(seed) * 0.1, seed + 7) - 0.5) * (0.14 + 0.24 * decay);
      float aa = max(px / max(leafM * lScale, 1e-4) * 2.2, 0.03);
      float mask = 1.0 - smoothstep(-aa, aa, sdf + notch);

      if (mask > 0.01) {
        float pri = occ + mask * 0.05;
        if (pri > bestPri) {
          bestPri = pri;
          bestMask = mask;
          // 葉の立体: 中心脈がわずかに凹み、乾燥葉ほど縁がカールして浮く
          float curl = mix(0.25, 0.75, 1.0 - decay) * clamp(xDist * xDist, 0.0, 1.0);
          float arch = (1.0 - yDist * yDist) * 0.55 + curl * 0.45;
          // 主脈と斜め側脈
          float midrib = exp(-abs(r.x) * 26.0);
          float latVein = pow(0.5 + 0.5 * sin((r.y * 14.0 - abs(r.x) * 11.0) * 6.2831853), 4.0) * (1.0 - smoothstep(0.65, 1.0, xDist));
          float vein = (midrib * 0.55 + latVein * 0.35) * fVein;
          bestH = clamp(arch - midrib * 0.12 + latVein * 0.08 * fVein, 0.0, 1.1) * mask;
          bestDecay = decay;
          bestVein = (vein - 0.15) * 0.5 + (mx_hash(c, seed + 8) - 0.5) * 0.35;
        }
      }
    }
  }
  return vec4(bestMask * fLeaf, bestH * fLeaf, bestDecay, bestVein * fLeaf);
}

MatOut mat_leaf_litter_ex(MatIn m, MatEx e, out MatAdd a) {
  a = mx_add0();
  MatOut o;
  o.alpha = 1.0;

  vec3 N0 = mx_safe(m.N, vec3(0.0, 1.0, 0.0));
  vec3 V  = mx_safe(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L  = mx_safe(m.L, vec3(0.0, 1.0, 0.0));
  float px = max(m.px, 1e-6);
  float leafM = max(m.size, 8.0) * 0.001; // 既定 55mm -> 0.055m
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = clamp(m.vary, 0.0, 1.5);

  vec3 baseCol = max(m.base, vec3(0.0));
  // 2つ目の色: 湿った腐葉土（既定 #2f2419 リニア）
  vec3 humusDef = vec3(0.0284, 0.0176, 0.0097);
  vec3 humusCol = (e.sub.x < 0.0) ? humusDef : max(e.sub, vec3(0.0));

  vec2 uv = m.uv;
#if !LEAFLITTER_USE_UV
  vec3 w = mx_tri(m.Nr);
  uv = (w.y >= w.x && w.y >= w.z) ? mx_plane(m, 1) : ((w.x >= w.z) ? mx_plane(m, 0) : mx_plane(m, 2));
#endif

  // 2段の落葉スタック（下層=腐敗進行、上層=新鮮〜乾燥カール、合計 18ループ以内）
  float wetMode = (LEAFLITTER_KIND == 1) ? 1.0 : 0.0;
  vec4 bot = litter_eval_layer(uv + vec2(0.031, 0.019), leafM * 0.92, px, 7300, 0.68 + wetMode * 0.18);
  vec4 top = litter_eval_layer(uv, leafM, px, 7340, 0.25 + wetMode * 0.25);

  // 腐葉土の細粒と大域むら（10m床でも繰り返さない）
  float soilGrit = (mx_fbm(m.P / 0.012, px / 0.012, 7380) - 0.5);
  float macroPatch = mx_fbm(m.P / 0.65, px / 0.65, 7390);
  float farFade = mx_fade(px, leafM * 0.22);

  // 腐敗度に応じた色の物理変化（新鮮=base系紅葉 → 乾燥茶 → 暗色腐敗 → 腐葉土）
  vec3 dryBrown = mix(baseCol * 0.62, humusCol * 2.1, 0.48);
  vec3 rotDark  = mix(humusCol * 1.15, baseCol * 0.28, 0.30);

  vec3 colBot = mix(baseCol * 0.85, dryBrown, smoothstep(0.15, 0.65, bot.z));
  colBot = mix(colBot, rotDark, smoothstep(0.55, 0.95, bot.z));
  colBot *= (1.0 + bot.w * 0.45 * vary);

  vec3 colTop = mix(baseCol * 1.12, dryBrown, smoothstep(0.20, 0.72, top.z));
  colTop = mix(colTop, rotDark, smoothstep(0.68, 1.0, top.z));
  colTop *= (1.0 + top.w * 0.55 * vary);

  vec3 colSoil = humusCol * (1.0 + soilGrit * 0.45 + (macroPatch - 0.5) * 0.25 * vary);
  vec3 stacked = mix(colSoil, colBot, bot.x);
  stacked = mix(stacked, colTop, top.x);

  // 遠距離では平均色＋大域の落葉パッチむらへ滑らかに収束
  vec3 farAvg = mix(colSoil, mix(baseCol * 0.92, dryBrown, 0.42 + wetMode * 0.22), clamp(0.45 + (macroPatch - 0.5) * 0.45, 0.15, 0.85));
  o.albedo = max(mix(farAvg, stacked, farFade), vec3(0.0));

  // 高さ [m]: 重なった落葉の立体（既定 3.5mm）
  float hSoil = soilGrit * 0.0012;
  float hBot = mix(hSoil, 0.0014 + bot.y * 0.0020, bot.x);
  float hTop = mix(hBot, 0.0026 + top.y * 0.0032, top.x);
  o.h = (hTop - 0.0022) * depth * (leafM / 0.055) * farFade;

  // つや: 新鮮・湿潤葉はクチクラ層の柔らかな光沢、腐葉土と乾燥腐敗葉はマット
  vec3 N = mx_bump(N0, o.h);
  float nv = max(dot(N, V), 0.0);
  float leafPresence = clamp(top.x + bot.x * (1.0 - top.x), 0.0, 1.0);
  float effDecay = mix(bot.z, top.z, top.x);
  float leafRough = mix(mix(rough * 0.55, 0.88, effDecay), mix(0.22, 0.48, effDecay), wetMode);
  float effRough = clamp(mix(0.95 - wetMode * 0.35, leafRough, leafPresence * farFade) + (1.0 - farFade) * 0.10, 0.12, 1.0);
  float ggx = mx_ggx(N, V, L, effRough, 0.04);
  vec3 env = mx_env(reflect(-V, N), L, effRough) * mx_fres(nv, effRough, 0.04);
  o.spec = max((vec3(ggx) + env) * gloss * mix(0.25 + wetMode * 0.55, 1.0, leafPresence), vec3(0.0));

  // 重なり下の影（ao）
  float aoStack = mix(0.45, 0.72, bot.x);
  aoStack = mix(aoStack, 0.78 + 0.22 * top.y, top.x);
  o.ao = clamp(mix(0.82, aoStack, farFade) * (1.0 - e.cave * 0.25), 0.34, 1.0);
  return o;
}

MatOut mat_leaf_litter(MatIn m) {
  MatAdd a; MatOut o = mat_leaf_litter_ex(m, mx_ex0(), a);
  o.spec += a.emit; return o;
}

// ----------------------------------------------------------------------------
// 4. 3D実心木材・切断断面貫通 (mat_solid_timber)
// 参考にした考え方:
//   - Matsynth UV不要 3D実心空間関数（丸太の年輪・心材/辺材・放射組織・乾燥割れを m.P で定義）
//   - 側面(柾目/板目)・木口(年輪の同心円)・斜め切断面(楕円年輪)が物理的に一貫貫通
// ----------------------------------------------------------------------------

#ifndef SOLIDTIMBER_USE_UV
#define SOLIDTIMBER_USE_UV 0
#endif
#ifndef SOLIDTIMBER_KIND
#define SOLIDTIMBER_KIND 0
#endif

MatOut mat_solid_timber_ex(MatIn m, MatEx e, out MatAdd a) {
  a = mx_add0();
  MatOut o;
  o.alpha = 1.0;

  vec3 N0 = mx_safe(m.N, vec3(0.0, 1.0, 0.0));
  vec3 Nr = mx_safe(m.Nr, vec3(0.0, 1.0, 0.0));
  vec3 V  = mx_safe(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L  = mx_safe(m.L, vec3(0.0, 1.0, 0.0));
  float px = max(m.px, 1e-6);
  float ringM = max(m.size, 0.8) * 0.001; // 既定 5.5mm 年輪間隔
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = clamp(m.vary, 0.0, 1.5);

  vec3 baseCol = max(m.base, vec3(0.0));
  // 2つ目の色: 濃い晩材・心材色（既定 #5c3518 リニア）
  vec3 lateDef = vec3(0.107, 0.036, 0.009);
  vec3 lateCol = (e.sub.x < 0.0) ? lateDef : max(e.sub, vec3(0.0));

  // 3D実心座標（幹の軸は Y 方向。芯をわずかにオフセットして板目・柾目・木口が全部出るようにする）
#if SOLIDTIMBER_USE_UV
  vec3 P3 = vec3(m.uv.x - 0.11, m.uv.y, 0.055 + 0.025 * sin(m.uv.x * 4.0));
#else
  vec3 P3 = m.P + vec3(0.065, 0.0, 0.045);
#endif

  // 幹の軸に沿う自然な曲がり（y方向にゆっくり蛇行）
  vec2 pith = vec2(
    (mx_noise(vec2(P3.y * 1.4, 3.1), 7400) - 0.5) * 0.038,
    (mx_noise(vec2(P3.y * 1.4, 9.7), 7401) - 0.5) * 0.038
  );
  vec2 radVec = P3.xz - pith;
  float rDist = length(radVec);
  float theta = atan(radVec.y, radVec.x);

  // 年輪の有機的なうねり（3D FBM、幹方向 Y に10倍以上引き伸ばして自然な木目に）
  vec3 grainP = vec3(P3.x, P3.y * 0.14, P3.z);
  float warp = (mx_fbm(grainP / (ringM * 9.0), px / (ringM * 9.0), 7410) - 0.5) * ringM * 2.4;
  float fineWarp = (mx_noise(grainP / (ringM * 2.2), 7420) - 0.5) * ringM * 0.45;
  float rEff = max(rDist + warp + fineWarp, 0.0);

  // 年輪フェーズ（片側がなだらか、晩材側が急峻に濃くなる非対称プロフィール）
  float ringPhase = rEff / ringM;
  float ringId = floor(ringPhase);
  float rf = fract(ringPhase);
  // 切断面角度に応じた実効年輪幅（木口面ほど密、側面ほど広く見える）
  float endGrainFactor = abs(Nr.y); // 1 = 木口（輪切り断面）、0 = 側面
  float effRingPeriod = ringM / max(0.25 + 0.75 * endGrainFactor, 0.25);
  float fRing = mx_fade(px, effRingPeriod * 0.35);

  float ringDensity = smoothstep(0.58, 0.88, rf) * (1.0 - smoothstep(0.90, 0.99, rf));
  float ringRand = (mx_hash(ivec2(int(ringId), 7), 7430) - 0.5) * 0.45;
  float lateWood = mix(0.24, clamp(ringDensity * (0.85 + ringRand), 0.0, 1.0), fRing);

  // 放射組織（木口面で中心から放射状に走る細い光沢筋、側面では杢の淡い帯）
  float rayFreq = 42.0;
  float fRay = mx_fade(px, max(rDist * 6.2831853 / rayFreq, 0.0008));
  float rayWave = pow(0.5 + 0.5 * sin(theta * rayFreq + mx_noise(vec2(theta * 5.0, P3.y * 8.0), 7440) * 2.5), 6.0) * fRay;

  // 導管（微細な縦の管孔：木口では極小の点穴、側面では縦の短い細線）
  float poreW = max(ringM * 0.06, 0.00025);
  float fPore = mx_fade(px, poreW);
  float poreN = mx_noise(vec3(P3.x / poreW, P3.y / (poreW * 18.0), P3.z / poreW), 7450);
  float pore = smoothstep(0.76, 0.90, poreN) * fPore;

  // 心材（中心寄り＝濃い）から辺材（外寄り＝明るい）への自然なグラデーション
  float heartwood = 1.0 - smoothstep(0.08, 0.22, rEff);

  // 古材モード（SOLIDTIMBER_KIND == 1）: 木口・側面に放射方向の乾燥割れ＋節の歪み
  float checkCrack = 0.0;
  if (SOLIDTIMBER_KIND == 1) {
    float cAng = fract((theta + 3.14159265) / 6.2831853 * 5.0 + 0.13);
    float cDist = abs(cAng - 0.5) * max(rDist, 0.01) * 1.25;
    float cMask = (1.0 - smoothstep(0.0004, 0.0018, cDist)) * smoothstep(0.01, 0.06, rDist) * (1.0 - smoothstep(0.18, 0.28, rDist));
    float cLen = smoothstep(0.35, 0.65, mx_noise(vec2(P3.y * 3.2, floor(cAng * 5.0)), 7460));
    checkCrack = cMask * cLen * mx_fade(px, 0.0012);
  }

  // 色の合成
  float macroWood = (mx_noise(P3 / 0.75, 7470) - 0.5) * 0.12 * vary;
  vec3 earlyCol = baseCol * mix(1.06, 0.88, heartwood * 0.55 * vary);
  vec3 woodCol = mix(earlyCol, lateCol, lateWood * (0.55 + 0.35 * vary));
  // 放射組織は木口でわずかに明るく、側面で杢の淡い帯になる
  woodCol *= (1.0 + rayWave * mix(0.06, 0.14, endGrainFactor) + macroWood);
  // 導管と乾燥割れは暗く沈める
  woodCol *= (1.0 - pore * 0.24 - checkCrack * 0.72);
  o.albedo = max(woodCol, vec3(0.0));

  // 高さ [m]: 晩材がわずかに高く、導管・乾燥割れが凹む
  float hAmp = ringM * 0.016 * depth;
  o.h = ((lateWood - 0.24) * 0.75 - pore * 0.65 - checkCrack * 4.5 + rayWave * 0.15 * endGrainFactor) * hAmp;

  // つや: 木口面は導管断面が露出して粗くマット、側面は滑らかに光る
  vec3 N = mx_bump(N0, o.h);
  float nv = max(dot(N, V), 0.0);
  float effRough = clamp(mix(rough, min(rough + 0.30, 0.96), endGrainFactor) + pore * 0.18 + (1.0 - fRing) * 0.05, 0.08, 1.0);
  float ggx = mx_ggx(N, V, L, effRough, 0.04);
  vec3 env = mx_env(reflect(-V, N), L, effRough) * mx_fres(nv, effRough, 0.04);
  o.spec = max((vec3(ggx) + env) * gloss * (1.0 - checkCrack * 0.85), vec3(0.0));

  o.ao = clamp((1.0 - pore * 0.18 - checkCrack * 0.65) * (1.0 - e.cave * 0.18), 0.30, 1.0);
  return o;
}

MatOut mat_solid_timber(MatIn m) {
  MatAdd a; MatOut o = mat_solid_timber_ex(m, mx_ex0(), a);
  o.spec += a.emit; return o;
}

// ----------------------------------------------------------------------------
// 5. 動的地面インタラクション: 車轍・雨の積水・乾燥ひび・草再生 (mat_dynamic_ground)
// 参考にした考え方:
//   - Matsynth 物理地面インタラクション（車轍・くぼみへの積水、毛管濡れ縁、乾燥泥ひび、草の再生）
//   - Schlick Fresnel 水面反射 (F0 = 0.02) + 穏やかな雨粒・風波紋（点滅無し）
//   - e.time (0..600s) で 雨・積水 → 乾燥ひび → 草再生 の緩やかなサイクルを再現
// ----------------------------------------------------------------------------

#ifndef DYNGROUND_USE_UV
#define DYNGROUND_USE_UV 0
#endif
#ifndef DYNGROUND_MODE
#define DYNGROUND_MODE 0
#endif

MatOut mat_dynamic_ground_ex(MatIn m, MatEx e, out MatAdd a) {
  a = mx_add0();
  MatOut o;
  o.alpha = 1.0;

  vec3 N0 = mx_safe(m.N, vec3(0.0, 1.0, 0.0));
  vec3 Nr = mx_safe(m.Nr, vec3(0.0, 1.0, 0.0));
  vec3 V  = mx_safe(m.V, vec3(0.0, 0.0, 1.0));
  vec3 L  = mx_safe(m.L, vec3(0.0, 1.0, 0.0));
  float px = max(m.px, 1e-6);
  float sc = max(m.size, 10.0) * 0.001; // 既定 120mm -> 0.12m（車轍幅の目安）
  float depth = clamp(m.depth, 0.0, 2.0);
  float gloss = max(m.gloss, 0.0);
  float rough = clamp(m.rough, 0.05, 1.0);
  float vary  = clamp(m.vary, 0.0, 1.5);

  vec3 soilBase = max(m.base, vec3(0.0));
  // 2つ目の色: 再生する草・苔の緑（既定 #4c6b32 リニア）
  vec3 grassDef = vec3(0.072, 0.147, 0.032);
  vec3 grassCol = (e.sub.x < 0.0) ? grassDef : max(e.sub, vec3(0.0));

  vec2 gp = m.uv;
#if !DYNGROUND_USE_UV
  vec3 w = mx_tri(m.Nr);
  gp = (w.y >= w.x && w.y >= w.z) ? mx_plane(m, 1) : ((w.x >= w.z) ? mx_plane(m, 0) : mx_plane(m, 2));
#endif

  // 1) 時間連動の物理サイクル（点滅を避け 1周 24秒のゆったり変化）
  float waterLevel = 0.0;
  float dryStage = 0.0;
  float grassStage = 0.0;
  if (DYNGROUND_MODE == 1) {
    // 雨上がり積水固定
    waterLevel = 0.56; dryStage = 0.0; grassStage = 0.30;
  } else if (DYNGROUND_MODE == 2) {
    // 乾燥・ひび割れ・草再生固定
    waterLevel = 0.0; dryStage = 0.85; grassStage = 0.88;
  } else {
    // 0: e.time 連動（time=0 では見栄えの良い「積水＋縁の濡れ＋草」静止画）
    float phase = (e.time <= 0.001) ? 0.22 : fract(e.time / 24.0);
    waterLevel = 0.58 * (0.5 + 0.5 * cos(phase * 6.2831853));
    dryStage   = smoothstep(0.32, 0.68, 1.0 - waterLevel / 0.58);
    grassStage = clamp(0.28 + 0.68 * smoothstep(0.25, 0.85, 1.0 - waterLevel / 0.58), 0.0, 1.0);
  }

  // 2) 車轍（2本の平行な轍＋緩やかな蛇行＋両脇の盛り上がり土手）と自然なくぼみ
  float meander = (mx_noise(vec2(gp.y * 0.45, 2.3), 7500) - 0.5) * sc * 2.4;
  float trackPeriod = sc * 11.5; // 約 1.38m 間隔、さらに列ごとに強弱を付けて繰り返し感を消す
  float trackIdx = floor((gp.x + meander + trackPeriod * 0.5) / trackPeriod);
  float trackPresence = smoothstep(0.18, 0.72, mx_noise(vec2(trackIdx * 1.73, gp.y * 0.14), 7505));
  float tx = mod(gp.x + meander + trackPeriod * 0.5, trackPeriod) - trackPeriod * 0.5;
  float rut1 = abs(tx - sc * 1.85) / (sc * 0.90);
  float rut2 = abs(tx + sc * 1.85) / (sc * 0.90);
  float rutD = min(rut1, rut2);
  // 轍の中央が凹み、両脇(rutD ≈ 1.25)が少し盛り上がる
  float rutIndent = exp(-rutD * rutD * 2.0) * (0.25 + 0.75 * trackPresence);
  float rutBerms  = exp(-pow((rutD - 1.28) * 1.7, 2.0)) * 0.30 * (0.25 + 0.75 * trackPresence);
  // 轍の中のタイヤトレッド跡（緩やかな横凹凸）
  float treadF = mx_fade(px, sc * 0.16);
  float tread = (sin(gp.y / (sc * 0.26) * 6.2831853) * 0.5 + 0.5) * rutIndent * 0.14 * treadF;

  // 自然な土壌起伏（中・大スケール：自然な水たまり盆地も形成）
  float terrainMacro = mx_fbm(m.P / 0.85, px / 0.85, 7510);
  float soilClump = mx_fbm(m.P / (sc * 0.28), px / (sc * 0.28), 7520) - 0.5;
  float soilGrit  = (mx_noise(m.P / 0.0028, 7530) - 0.5) * mx_fade(px, 0.0028);

  // 乾燥時の泥ひび（3x3 ボロノイ、水たまりが引いた窪みほど強く割れる）
  float fCrack = mx_fade(px, sc * 0.08);
  vec3 crackCell = mx_cell(gp / (sc * 0.65), 7540);
  float mudCrack = (1.0 - smoothstep(0.02, 0.09, crackCell.y)) * dryStage * clamp(rutIndent + e.cave + (0.6 - terrainMacro), 0.0, 1.0) * fCrack;

  // 地面の高さフィールド 0..1（低いほど水が溜まる）
  float groundH01 = clamp(0.56 + (terrainMacro - 0.5) * 0.72 - rutIndent * 0.42 - e.cave * 0.35 + rutBerms + soilClump * 0.16 - mudCrack * 0.22 - tread * 0.12, 0.0, 1.1);

  // 3) 水たまり（上向き面で groundH01 < waterLevel の場所に平坦な水面が形成される）
  float upFlat = smoothstep(0.35, 0.78, Nr.y);
  float submerge = (waterLevel - groundH01) * upFlat;
  float puddleMask = smoothstep(-0.015, 0.035, submerge);
  // 毛管現象による水際の濡れた暗い縁（水面より少し上まで染み上がる）
  float wetRim = smoothstep(-0.14, 0.02, submerge) * upFlat;

  // 4) 草・苔の再生（乾燥した高台・轍の間の土手に生える、水没部には生えない）
  float fGrass = mx_fade(px, 0.004);
  float grassPatch = mx_fbm(m.P / 0.28, px / 0.28, 7550);
  float grassBlades = mx_noise(vec2(gp.x / 0.0038, gp.y / 0.0038), 7560);
  float ridgeSuit = smoothstep(0.46, 0.68, groundH01) * (1.0 - puddleMask) * (1.0 - rutIndent * 0.75) * upFlat;
  float grassCov = smoothstep(0.62 - grassStage * 0.30, 0.76 - grassStage * 0.22, grassPatch + (grassBlades - 0.5) * 0.28 * fGrass) * ridgeSuit * grassStage;

  // 5) 色合成
  float macroCol = (mx_noise(m.P / 1.8, 7570) - 0.5) * 0.16 * vary;
  vec3 drySoil = soilBase * (1.0 + soilClump * 0.32 * vary + soilGrit * 0.26 + macroCol);
  // 乾燥ひびの底は暗く、縁は白く乾く
  drySoil = mix(drySoil, drySoil * 0.30, mudCrack * 0.80);
  // 濡れた土は多孔質吸収で暗く彩度が深まる（rough 1 で ~0.48倍）
  vec3 wetSoil = pow(max(drySoil, vec3(1e-5)), vec3(1.16)) * 0.48;
  vec3 soilCol = mix(drySoil, wetSoil, wetRim);
  // 水深が深いほどわずかに濁った水底色へ
  vec3 waterTint = mix(soilCol, vec3(0.035, 0.048, 0.044), clamp(submerge * 2.2, 0.0, 0.65));
  soilCol = mix(soilCol, waterTint, puddleMask);

  // 草の葉先・根元色変化
  vec3 gCol = grassCol * (0.78 + 0.48 * mix(0.5, grassBlades, fGrass) + (grassPatch - 0.5) * 0.22 * vary);
  o.albedo = max(mix(soilCol, gCol, grassCov), vec3(0.0));

  // 6) 高さ [m]: 水たまり部分は水面で平らになり、穏やかな風波紋だけが乗る
  float hGround = (groundH01 - 0.52) * (sc * 0.085) * depth + (soilGrit * 0.0005 + grassCov * (0.0018 * mix(0.5, grassBlades, fGrass))) * depth;
  float rippleF = mx_fade(px, 0.012);
  float tSlow = e.time * 0.9;
  float ripple = (sin(gp.x * 75.0 + gp.y * 42.0 + tSlow * 2.4) * 0.5 + sin(gp.x * 48.0 - gp.y * 85.0 - tSlow * 1.9) * 0.5) * 0.000045 * rippleF * (e.time > 0.001 ? 1.0 : 0.35);
  float hWater = (waterLevel - 0.52) * (sc * 0.085) * depth + ripple;
  o.h = mix(hGround, hWater, puddleMask);

  // 7) つや: 乾いた土・草はマット、濡れ縁は半つや、水たまりは F0=0.02 の鏡面反射
  vec3 N = mx_bump(N0, o.h);
  float nv = max(dot(N, V), 0.0);
  float soilRough = mix(mix(rough, 0.92, grassCov), 0.26, wetRim);
  float effRough = clamp(mix(soilRough, 0.05, puddleMask), 0.05, 1.0);
  float f0 = mix(0.04, 0.02, puddleMask);
  float ggx = mx_ggx(N, V, L, effRough, f0);
  vec3 env = mx_env(reflect(-V, N), L, effRough) * mx_fres(nv, effRough, f0);
  float specBoost = mix(mix(0.35, 1.0, wetRim), 1.35, puddleMask);
  o.spec = max((vec3(ggx) + env) * gloss * specBoost * (1.0 - mudCrack * 0.65), vec3(0.0));

  float aoG = 1.0 - mudCrack * 0.58 - rutIndent * 0.16 * (1.0 - puddleMask) - grassCov * 0.18 * (1.0 - grassBlades);
  o.ao = clamp(aoG * (1.0 - e.cave * 0.20), 0.32, 1.0);
  return o;
}

MatOut mat_dynamic_ground(MatIn m) {
  MatAdd a; MatOut o = mat_dynamic_ground_ex(m, mx_ex0(), a);
  o.spec += a.emit; return o;
}
