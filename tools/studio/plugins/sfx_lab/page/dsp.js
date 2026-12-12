/*
 * dsp.js — 物理モデルによるプロシージャル効果音と、環境の反響（インパルス応答）合成
 *
 * ブラウザ（<script src="dsp.js">）と Node（require('./dsp.js')）の両方で動く単一ソース。
 * 外部ライブラリなし。すべてモノラル Float32Array を返す（反響は L/R の IR）。
 *
 * 公開 API:
 *   PS.SOUNDS[id] = { name, model, params:[{key,label,min,max,step,value,unit}], render(P, fs, seed) }
 *   PS.ENVS[id]   = { name, about, dist:{...}, build(fs, dist, seed) -> {L, R, rt:[7 bands], tEarly} }
 *   PS.defaults(id) -> 既定パラメータ
 *   PS.convolveStereo(x, L, R) -> {L, R}   （FFT 畳み込み。Node での WAV 書き出し用）
 *
 * 単位は SI（m, kg, s, Pa）。パラメータ UI 上だけ mm や GPa を使い、render の先頭で SI に直す。
 */
(function (root) {
  'use strict';
  const TAU = 2 * Math.PI;
  const C = 343;          // 音速 [m/s]（20 °C）
  const RHO_AIR = 1.2;    // 空気密度 [kg/m^3]

  // ---------- 乱数 ----------
  function rng(seed) {
    let a = (seed >>> 0) || 1;
    return function () {
      a = (a + 0x6D2B79F5) >>> 0;
      let t = a;
      t = Math.imul(t ^ (t >>> 15), t | 1);
      t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
      return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    };
  }
  function gauss(r) { let u = 0; while (u === 0) u = r(); return Math.sqrt(-2 * Math.log(u)) * Math.cos(TAU * r()); }

  // ---------- フィルタ ----------
  function biq(type, f, Q, fs) {
    f = Math.min(f, 0.45 * fs);
    const w = TAU * f / fs, cs = Math.cos(w), sn = Math.sin(w), al = sn / (2 * Q);
    let b0, b1, b2;
    if (type === 'lp') { b0 = (1 - cs) / 2; b1 = 1 - cs; b2 = b0; }
    else if (type === 'hp') { b0 = (1 + cs) / 2; b1 = -(1 + cs); b2 = b0; }
    else { b0 = al; b1 = 0; b2 = -al; } // 'bp'（ピークゲイン 1）
    const a0 = 1 + al;
    return [b0 / a0, b1 / a0, b2 / a0, -2 * cs / a0, (1 - al) / a0];
  }
  function filt(x, c, out) {
    out = out || new Float32Array(x.length);
    let x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    const b0 = c[0], b1 = c[1], b2 = c[2], a1 = c[3], a2 = c[4];
    for (let n = 0; n < x.length; n++) {
      const xn = x[n], y = b0 * xn + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
      x2 = x1; x1 = xn; y2 = y1; y1 = y; out[n] = y;
    }
    return out;
  }

  // ---------- オクターブ帯域（反響・空気吸収用） ----------
  const BANDS = [125, 250, 500, 1000, 2000, 4000, 8000];
  const XO = BANDS.slice(0, 6).map((f, i) => Math.sqrt(f * BANDS[i + 1]));
  // 20 °C / 50 %RH の空気吸収（ISO 9613-1 の dB/km をおおよそ）→ 強度減衰係数 m [1/m]
  const AIR = [0.4, 1.0, 1.9, 3.7, 9.7, 32.8, 117].map(db => db / 4343);

  // 2 次バターワース LP の差分で帯域分割すると、全帯域の和がもとの信号に戻る（完全再構成）。
  // Σ_b g_b·band_b(x) = g6·x + Σ_i (g_i − g_{i+1})·LP_i(x) を使って 1 パスで帯域ゲインをかける。
  function bandGains(x, g, fs) {
    const y = new Float32Array(x.length);
    for (let n = 0; n < x.length; n++) y[n] = g[6] * x[n];
    const tmp = new Float32Array(x.length);
    for (let i = 0; i < 6; i++) {
      const k = g[i] - g[i + 1];
      if (Math.abs(k) < 1e-9) continue;
      filt(x, biq('lp', XO[i], Math.SQRT1_2, fs), tmp);
      for (let n = 0; n < x.length; n++) y[n] += k * tmp[n];
    }
    return y;
  }
  // 時間で変わる帯域エンベロープ（残響テール用）: env(b, t) を 64 サンプルごとに評価
  function bandEnvelopes(x, envFn, fs) {
    const y = new Float32Array(x.length);
    const lps = XO.map(f => filt(x, biq('lp', f, Math.SQRT1_2, fs)));
    const e = new Float64Array(7);
    for (let n0 = 0; n0 < x.length; n0 += 64) {
      for (let b = 0; b < 7; b++) e[b] = envFn(b, n0 / fs);
      const n1 = Math.min(x.length, n0 + 64);
      for (let n = n0; n < n1; n++) {
        let v = e[6] * x[n];
        for (let i = 0; i < 6; i++) v += (e[i] - e[i + 1]) * lps[i][n];
        y[n] = v;
      }
    }
    return y;
  }
  // 1 個のインパルスに帯域ゲインをかけたカーネル（エコー 1 個ぶん）
  let kernCache = null;
  function bandKernels(fs) {
    if (kernCache && kernCache.fs === fs) return kernCache.k;
    const n = 4096, d = new Float32Array(n); d[0] = 1;
    const k = XO.map(f => filt(d, biq('lp', f, Math.SQRT1_2, fs)));
    kernCache = { fs, k };
    return k;
  }
  function addEcho(buf, t, g, fs) {
    const k = bandKernels(fs);
    const p = t * fs, i0 = Math.floor(p), fr = p - i0;
    for (const [off, w] of [[0, 1 - fr], [1, fr]]) {
      const s = i0 + off;
      if (s >= buf.length) continue;
      buf[s] += w * g[6];
      for (let i = 0; i < 6; i++) {
        const c = w * (g[i] - g[i + 1]);
        if (Math.abs(c) < 1e-9) continue;
        const ki = k[i], m = Math.min(ki.length, buf.length - s);
        for (let j = 0; j < m; j++) buf[s + j] += c * ki[j];
      }
    }
  }

  // ---------- モーダル合成 ----------
  // 各モード: 減衰振動 a·e^{−d t}·cos(2π f t)（力のインパルスに対する表面速度の応答）。
  // 2 極レゾネータ y[n] = 2R cosω y[n−1] − R² y[n−2] + a(x[n] − R cosω x[n−1])。
  function prepModes(modes, fs) {
    return modes.filter(m => m.f > 20 && m.f < 0.45 * fs && m.a !== 0).map(m => {
      const R = Math.exp(-m.d / fs), w = TAU * m.f / fs;
      return Object.assign({}, m, { c1: 2 * R * Math.cos(w), c2: -R * R, b1: -R * Math.cos(w) });
    });
  }
  // 励振 x（n0 以降）を全モードに通して out に加算。gains は各モードへの入力ゲイン（省略時は m.a）
  function modalAdd(out, modes, x, n0, gains) {
    const N = out.length;
    for (let k = 0; k < modes.length; k++) {
      const M = modes[k], g = gains ? gains[k] : M.a;
      if (!g) continue;
      const c1 = M.c1, c2 = M.c2, b1 = M.b1;
      let y1 = 0, y2 = 0, x1 = 0, quiet = 0;
      for (let n = n0; n < N; n++) {
        const xn = g * x[n], y = c1 * y1 + c2 * y2 + xn + b1 * x1;
        out[n] += y; y2 = y1; y1 = y; x1 = xn;
        // 十分減衰して入力も無いなら打ち切り（高速化）
        if (xn === 0 && Math.abs(y) < 1e-9) { if (++quiet > 64) break; } else quiet = 0;
      }
    }
  }
  // 時変入力ゲイン（転がり・接触点が動く場合）。gainFn(t) → 各モードのゲイン配列
  function modalAddMoving(out, modes, x, gainFn, fs) {
    const st = modes.map(() => [0, 0, 0]);
    const B = 128;
    for (let n0 = 0; n0 < out.length; n0 += B) {
      const g = gainFn(n0 / fs), n1 = Math.min(out.length, n0 + B);
      for (let k = 0; k < modes.length; k++) {
        const M = modes[k], gk = g[k], s = st[k];
        let y1 = s[0], y2 = s[1], x1 = s[2];
        for (let n = n0; n < n1; n++) {
          const xn = gk * x[n], y = M.c1 * y1 + M.c2 * y2 + xn + M.b1 * x1;
          out[n] += y; y2 = y1; y1 = y; x1 = xn;
        }
        s[0] = y1; s[1] = y2; s[2] = x1;
      }
    }
  }

  // ---------- ヘルツ接触（衝突力） ----------
  // 球（半径 R1, 質量 m1）が速度 v で弾性体に当たるときの接触時間
  //   τ ≈ 2.87·(m*² / (R E*² v))^{1/5},  1/E* = (1−ν1²)/E1 + (1−ν2²)/E2
  // 力積 J = m*(1+e)v を半正弦パルスに配る。接触が短い（硬い・速い）ほど高域まで励振される。
  function hertz(o) {
    const Es = 1 / ((1 - o.nu1 * o.nu1) / o.E1 + (1 - o.nu2 * o.nu2) / o.E2);
    const m = o.m2 ? o.m1 * o.m2 / (o.m1 + o.m2) : o.m1;
    const tau = 2.87 * Math.pow(m * m / (o.R1 * Es * Es * Math.max(o.v, 1e-4)), 0.2);
    return { tau, J: m * (1 + (o.e == null ? 0.5 : o.e)) * o.v };
  }
  // 半正弦の力 F0·sin(πt/τ) を各サンプル区間で積分して置く（短いパルスでも力積が保存される）
  function addPulse(x, t0, tau, J, fs) {
    const F0 = Math.PI * J / (2 * tau);
    const n0 = Math.max(0, Math.floor(t0 * fs)), n1 = Math.ceil((t0 + tau) * fs);
    for (let n = n0; n <= n1 && n < x.length; n++) {
      const a = Math.max(n / fs, t0) - t0, b = Math.min((n + 1) / fs, t0 + tau) - t0;
      if (b > a) x[n] += F0 * tau / Math.PI * (Math.cos(Math.PI * a / tau) - Math.cos(Math.PI * b / tau)) * fs;
    }
  }

  // ---------- 構造体のモード ----------
  // 自由端の梁（オイラー・ベルヌーイ）: f_n = (β_nL)²/(2πL²) · h·√(E/12ρ)
  const BETA_L = [4.7300408, 7.8532046, 10.9956078, 14.1371655, 17.2787596, 20.4203522, 23.5619449];
  function beamModes(o) {
    const k = o.h * Math.sqrt(o.E / (12 * o.rho));
    return BETA_L.map(bl => {
      const f = bl * bl / (TAU * o.L * o.L) * k;
      const sg = (Math.cosh(bl) - Math.cos(bl)) / (Math.sinh(bl) - Math.sin(bl));
      const phi = u => { const z = bl * u; return (Math.cosh(z) + Math.cos(z) - sg * (Math.sinh(z) + Math.sin(z))) / 2; };
      return { f, d: Math.PI * f * o.eta + (o.d0 || 3), phi };
    });
  }
  // 単純支持の長方形板: f_mn = (π/2)·√(D/ρh)·((m/a)² + (n/b)²),  D = Eh³/12(1−ν²)
  // 減衰 = 材料の損失係数 η + 放射減衰（コインシデンス周波数 fc 以上で ρ0c/(2ρh)、以下は f/fc 倍）
  function plateModes(o) {
    const D = o.E * o.h ** 3 / (12 * (1 - o.nu * o.nu)), ms = o.rho * o.h;
    const k = Math.PI / 2 * Math.sqrt(D / ms);
    const fc = C * C / TAU * Math.sqrt(ms / D);
    const out = [];
    for (let m = 1; m < 40; m++) for (let n = 1; n < 40; n++) {
      const f = k * ((m / o.a) ** 2 + (n / o.b) ** 2);
      if (f > (o.fmax || 16000)) continue;
      const rad = Math.min(1, Math.max(0.03, f / fc));
      const drad = RHO_AIR * C / (2 * ms) * rad;
      out.push({ f, m, n, rad, d: Math.PI * f * o.eta + drad + (o.d0 || 1), phi: (x, y) => 2 * Math.sin(m * Math.PI * x) * Math.sin(n * Math.PI * y) });
    }
    out.fc = fc;
    return out.sort((p, q) => p.f - q.f).slice(0, o.maxModes || 260);
  }

  // ---------- 便利関数 ----------
  const buf = (dur, fs) => new Float32Array(Math.ceil(dur * fs));
  function fade(x, fs, tin, tout) {
    const ni = Math.floor(tin * fs), no = Math.floor(tout * fs);
    for (let n = 0; n < ni && n < x.length; n++) x[n] *= n / ni;
    for (let n = 0; n < no && n < x.length; n++) x[x.length - 1 - n] *= n / no;
    return x;
  }
  function hp(x, f, fs) { return filt(x, biq('hp', f, Math.SQRT1_2, fs)); }

  // 木の机（合板の天板）— ボール・転がり・きしみで共有
  const WOOD_TABLE = { a: 1.2, b: 0.75, h: 0.025, E: 8e9, rho: 650, nu: 0.3, eta: 0.012, d0: 4, fmax: 12000, maxModes: 220 };

  // =====================================================================
  //   音のモデル
  // =====================================================================
  const SOUNDS = {};

  SOUNDS.wood = {
    name: '木の角材',
    model: '自由端の梁のモーダル合成＋ヘルツ接触',
    about: '両端が自由な木の角材を硬い木の撥で叩く。固有振動数は梁の曲げ振動 f_n ∝ (β_nL)²·h/L²（倍音比 1 : 2.76 : 5.40 : 8.93…）。各モードの減衰は損失係数 η に比例（d = πfη）で、高い音ほど早く消える。叩く位置のモード形 φ_n(x) が各倍音の強さを決め、接触時間 τ（ヘルツ）が高域の明るさを決める。',
    params: [
      { key: 'L', label: '長さ', min: 0.12, max: 0.6, step: 0.01, value: 0.3, unit: 'm' },
      { key: 'h', label: '厚み', min: 8, max: 50, step: 1, value: 20, unit: 'mm' },
      { key: 'eta', label: '損失係数 η', min: 3, max: 30, step: 0.5, value: 10, unit: '×10⁻³' },
      { key: 'pos', label: '叩く位置（端からの比）', min: 0.02, max: 0.5, step: 0.01, value: 0.12, unit: '' },
      { key: 'v', label: '打撃速度', min: 0.3, max: 6, step: 0.1, value: 2.5, unit: 'm/s' },
      { key: 'Es', label: '撥の硬さ E', min: 0.01, max: 12, step: 0.01, value: 6, unit: 'GPa' },
    ],
    render(P, fs) {
      const out = buf(2.6, fs);
      const modes = beamModes({ L: P.L, h: P.h / 1000, E: 11e9, rho: 650, eta: P.eta / 1000, d0: 4 });
      const pm = prepModes(modes.map(m => Object.assign(m, { a: 1 })), fs);
      const hits = [[0.04, 1, 0], [0.62, 0.55, 0.06], [1.12, 0.85, -0.05], [1.36, 0.4, 0.11]];
      for (const [t, vs, dp] of hits) {
        const u = Math.min(0.98, Math.max(0.01, P.pos + dp));
        // 木口でなく木目に直交する面を叩くので、受け側の接触ヤング率は ~1 GPa
        const hz = hertz({ m1: 0.04, R1: 0.008, E1: P.Es * 1e9, nu1: 0.35, E2: 1e9, nu2: 0.35, v: P.v * vs, e: 0.6 });
        const x = new Float32Array(out.length);
        addPulse(x, t, hz.tau, hz.J, fs);
        modalAdd(out, pm, x, Math.floor(t * fs), pm.map(m => m.phi(u)));
      }
      return out;
    },
  };

  SOUNDS.steel = {
    name: '鉄板',
    model: '単純支持の長方形板のモーダル合成＋放射減衰',
    about: '厚さ数 mm の鋼板を樹脂の槌で叩く。板の曲げモード f_mn ∝ h·((m/a)²+(n/b)²) が数百個重なり、非調和で長く鳴る。金属は損失係数がとても小さい（η≈5×10⁻⁴）ので、減衰は主に空気への放射で決まる（コインシデンス周波数より上で放射減衰が一定値 ρ₀c/2ρh になる）。',
    params: [
      { key: 'a', label: '板の長辺', min: 0.2, max: 1.5, step: 0.05, value: 0.5, unit: 'm' },
      { key: 'h', label: '板厚', min: 1, max: 8, step: 0.5, value: 3, unit: 'mm' },
      { key: 'eta', label: '損失係数 η', min: 1, max: 30, step: 0.5, value: 5, unit: '×10⁻⁴' },
      { key: 'x', label: '叩く位置 x', min: 0.05, max: 0.5, step: 0.01, value: 0.31, unit: '' },
      { key: 'v', label: '打撃速度', min: 0.3, max: 6, step: 0.1, value: 2.5, unit: 'm/s' },
      { key: 'Es', label: '槌の硬さ E', min: 0.005, max: 200, step: 0.005, value: 2.5, unit: 'GPa' },
    ],
    render(P, fs) {
      const out = buf(5.5, fs);
      const a = P.a, b = 0.7 * a;
      const modes = plateModes({ a, b, h: P.h / 1000, E: 200e9, rho: 7850, nu: 0.29, eta: P.eta / 1e4, d0: 0.6, fmax: 16000, maxModes: 300 });
      const pm = prepModes(modes.map(m => Object.assign(m, { a: 1 })), fs);
      const hits = [[0.04, 1, P.x, 0.37], [2.6, 0.45, P.x + 0.08, 0.52]];
      for (const [t, vs, px, py] of hits) {
        const hz = hertz({ m1: 0.15, R1: 0.015, E1: P.Es * 1e9, nu1: 0.35, E2: 200e9, nu2: 0.29, v: P.v * vs, e: 0.7 });
        const x = new Float32Array(out.length);
        addPulse(x, t, hz.tau, hz.J, fs);
        // 放射効率 σ ≈ min(1, f/fc) を振幅 √σ で反映
        modalAdd(out, pm, x, Math.floor(t * fs), pm.map(m => m.phi(px, py) * Math.sqrt(m.rad)));
      }
      return out;
    },
  };

  SOUNDS.glass = {
    name: 'ワイングラス',
    model: '薄肉リングの曲げモード（縮退対の分裂）＋液面による周波数低下',
    about: 'グラスの縁をスプーンで軽く叩く。縁は薄いリングとして振動し、f_n ∝ n(n²−1)/√(n²+1)（n=2,3,4…、比 1 : 2.83 : 5.42 : 8.77）。各 n は本来同じ周波数の 2 つのモード（cos/sin）だが、形のわずかなゆがみで 0.1〜0.5% ずれ、ゆっくりうなる。水を入れると壁に付く質量が増え、French の式 f = f₀/√(1+α(ρ_w R/5ρ_g h)(H_w/H)⁴) で下がり、減衰も増える。',
    params: [
      { key: 'R', label: 'ボウル半径', min: 2.5, max: 5, step: 0.1, value: 3.5, unit: 'cm' },
      { key: 'h', label: 'ガラス厚', min: 0.8, max: 4, step: 0.1, value: 1.6, unit: 'mm' },
      { key: 'fill', label: '水の量', min: 0, max: 0.9, step: 0.01, value: 0, unit: '' },
      { key: 'eta', label: '損失係数 η', min: 2, max: 30, step: 0.5, value: 6, unit: '×10⁻⁴' },
      { key: 'split', label: 'ゆがみ（縮退の分裂）', min: 0, max: 8, step: 0.1, value: 2.5, unit: '×10⁻³' },
      { key: 'v', label: 'スプーンの速さ', min: 0.1, max: 2, step: 0.05, value: 0.6, unit: 'm/s' },
    ],
    render(P, fs, seed) {
      const r = rng(seed || 7), out = buf(4.2, fs);
      const R = P.R / 100, h = P.h / 1000, E = 70e9, rho = 2500;
      const f0 = h / (TAU * R * R) * Math.sqrt(E / (12 * rho));
      const fillF = 1 / Math.sqrt(1 + 1.25 * (1000 * R / (5 * rho * h)) * P.fill ** 4);
      const modes = [];
      for (let n = 2; n <= 8; n++) {
        const fn = f0 * n * (n * n - 1) / Math.sqrt(n * n + 1) * fillF;
        const psi = r() * TAU / n;                   // ゆがみで決まる節の向き
        const sp = (P.split / 1000) * (0.6 + 0.8 * r());
        for (const s of [-0.5, 0.5]) {
          const f = fn * (1 + s * sp);
          modes.push({ f, n, psi, cs: s < 0, d: Math.PI * f * P.eta / 1e4 + 1.5 + 25 * P.fill, a: 1 });
        }
      }
      const pm = prepModes(modes, fs);
      const thq = 0.9; // 聴取方向（縁の角度）
      const taps = [[0.05, 1, 0], [1.05, 0.7, 0.4], [1.65, 1.1, 2.1]];
      for (const [t, vs, th] of taps) {
        const hz = hertz({ m1: 0.02, R1: 0.004, E1: 200e9, nu1: 0.29, E2: E, nu2: 0.22, v: P.v * vs, e: 0.8 });
        const x = new Float32Array(out.length);
        addPulse(x, t, hz.tau, hz.J, fs);
        const g = pm.map(m => {
          const ex = m.cs ? Math.cos(m.n * (th - m.psi)) : Math.sin(m.n * (th - m.psi));
          const lq = m.cs ? Math.cos(m.n * (thq - m.psi)) : Math.sin(m.n * (thq - m.psi));
          return ex * (0.4 + 0.6 * Math.abs(lq)) / (m.n - 1);
        });
        modalAdd(out, pm, x, Math.floor(t * fs), g);
      }
      return out;
    },
  };

  SOUNDS.bounce = {
    name: '弾むゴムボール',
    model: '反発係数による衝突列＋ヘルツ接触＋木の天板のモード',
    about: 'ゴムボールを木の机に落とす。k 回目の衝突速度 v_k = e^k·√(2gh₀)、次の衝突までの滞空時間 2e·v_k/g なので、間隔は等比で縮んでいく。各衝突は力積 m(1+e)v_k、接触時間 τ ∝ v^(−1/5) のヘルツ接触で、弱くなるほど少しだけ丸い音になる。天板（合板 1.2×0.75 m）の曲げモードが鳴る。',
    params: [
      { key: 'h0', label: '落とす高さ', min: 0.1, max: 2, step: 0.05, value: 0.6, unit: 'm' },
      { key: 'e', label: '反発係数 e', min: 0.4, max: 0.95, step: 0.01, value: 0.82, unit: '' },
      { key: 'm', label: 'ボールの質量', min: 5, max: 200, step: 1, value: 40, unit: 'g' },
      { key: 'Eb', label: 'ゴムのヤング率', min: 2, max: 200, step: 1, value: 30, unit: 'MPa' },
      { key: 'h', label: '天板の厚み', min: 10, max: 50, step: 1, value: 25, unit: 'mm' },
    ],
    render(P, fs) {
      const g = 9.81, e = P.e, m = P.m / 1000;
      const R = Math.cbrt(3 * m / (4 * Math.PI * 1100)); // 比重 1.1 のゴム球
      const ev = [];
      let t = 0.05, v = Math.sqrt(2 * g * P.h0), k = 0;
      while (v > 0.04 && t < 6) { ev.push([t, v, k]); t += 2 * e * v / g; v *= e; k++; }
      const out = buf(Math.min(6.5, t + 0.8), fs);
      const modes = plateModes(Object.assign({}, WOOD_TABLE, { h: P.h / 1000 }));
      const pm = prepModes(modes.map(q => Object.assign(q, { a: 1 })), fs);
      const x = new Float32Array(out.length);
      for (const [tt, vv, kk] of ev) {
        const hz = hertz({ m1: m, R1: R, E1: P.Eb * 1e6, nu1: 0.49, E2: 8e9, nu2: 0.3, v: vv, e });
        const xi = new Float32Array(out.length);
        addPulse(xi, tt, hz.tau, hz.J, fs);
        const px = 0.42 + 0.004 * kk, py = 0.46 + 0.003 * kk; // 少しずつ転がっていく
        modalAdd(out, pm, xi, Math.floor(tt * fs), pm.map(q => q.phi(px, py) * Math.sqrt(q.rad)));
        for (let n = 0; n < x.length; n++) x[n] += xi[n];
      }
      // ボール自体の圧縮で出る鈍い成分（接触力そのものの放射）を少し
      const lp = filt(x, biq('lp', 900, 0.7, fs));
      for (let n = 0; n < out.length; n++) out[n] += 0.004 * lp[n];
      return out;
    },
  };

  SOUNDS.roll = {
    name: '転がる鉄球',
    model: '表面粗さを接触面で平滑化した力＋回転ごとの小突起＋天板のモード',
    about: '鉄球（ベアリング球）が木の机の上を転がる。表面の凹凸（ブラウン粗さ）を速度 v でなぞった高さの 2 階微分が接触力になり、接触長 l_c（ヘルツの静的接触）より細かい凹凸は球がまたぐので fc ≈ v/l_c で高域が切れる。力の大きさと帯域がどちらも v とともに増えるので、減速すると暗く静かになる。球のわずかな平坦部が 1 回転（2πR/v）ごとに小さく当たる。接触点が動くので天板のモードの鳴り方も刻々と変わる。',
    params: [
      { key: 'v0', label: '初速', min: 0.05, max: 0.8, step: 0.01, value: 0.35, unit: 'm/s' },
      { key: 'dec', label: '減速（転がり抵抗）', min: 0, max: 0.15, step: 0.005, value: 0.05, unit: 'm/s²' },
      { key: 'R', label: '球の半径', min: 3, max: 25, step: 0.5, value: 10, unit: 'mm' },
      { key: 'rough', label: '表面の粗さ', min: 0.1, max: 3, step: 0.05, value: 1, unit: '×' },
      { key: 'flat', label: '球の平坦部', min: 0, max: 2, step: 0.05, value: 0.6, unit: '×' },
    ],
    render(P, fs, seed) {
      const r = rng(seed || 11), dur = 4.5, out = buf(dur, fs), N = out.length;
      const R = P.R / 1000, m = 7850 * 4 / 3 * Math.PI * R ** 3;
      const Es = 1 / ((1 - 0.29 ** 2) / 200e9 + (1 - 0.3 ** 2) / 1e9);
      const delta = Math.cbrt(9 * (m * 9.81) ** 2 / (16 * R * Es * Es));
      const lc = 2 * Math.sqrt(R * delta);
      const vAt = t => Math.max(0.01, P.v0 - P.dec * t);
      const F = new Float32Array(N);
      // 粗さのパワースペクトル ∝ k⁻⁴ を v でなぞると、高さの 2 階微分（接触力）はほぼ白色。
      // それを接触長より細かい凹凸を均す 4 次ローパス（fc = v/l_c）に通す。
      const s1 = [0, 0, 0, 0], s2 = [0, 0, 0, 0];
      const stage = (c, s, xn) => { const y = c[0] * xn + c[1] * s[0] + c[2] * s[1] - c[3] * s[2] - c[4] * s[3]; s[1] = s[0]; s[0] = xn; s[3] = s[2]; s[2] = y; return y; };
      let c = null, phase = 0;
      for (let n = 0; n < N; n++) {
        const t = n / fs, v = vAt(t);
        if ((n & 63) === 0) c = biq('lp', Math.min(0.4 * fs, v / lc), Math.SQRT1_2, fs);
        const y = stage(c, s2, stage(c, s1, gauss(r)));
        F[n] = y * P.rough * (v / 0.35) ** 1.5 * 0.05;
        phase += v / (TAU * R) / fs;
        if (phase >= 1) {                              // 平坦部がまた接地
          phase -= 1;
          if (P.flat > 0) addPulse(F, t, 4e-4 / (0.3 + v), P.flat * 2e-4 * m * v * v / 0.12, fs);
        }
      }
      // フェードイン（置いて手を離す）と最後のフェード
      fade(F, fs, 0.03, 0.2);
      const modes = plateModes(WOOD_TABLE);
      const pm = prepModes(modes.map(q => Object.assign(q, { a: 1 })), fs);
      const x0 = 0.12, y0 = 0.5, ang = 0.35;
      modalAddMoving(out, pm, F, t => {
        const s = P.v0 * t - 0.5 * P.dec * t * t;
        const px = Math.min(0.97, x0 + s * Math.cos(ang) / WOOD_TABLE.a);
        const py = Math.min(0.97, y0 + s * Math.sin(ang) / WOOD_TABLE.b);
        return pm.map(q => q.phi(px, py) * Math.sqrt(q.rad));
      }, fs);
      return out;
    },
  };

  SOUNDS.creak = {
    name: 'ドアのきしみ',
    model: 'スティックスリップ摩擦振動子（ストライベック曲線）＋扉板と蝶番のモード',
    about: '蝶番の軸と受けの間の摩擦。ばね k で支えられた質量が、速度 v_b で動く相手面に静止摩擦（μ_s N）で貼り付き、ばねの力が上回った瞬間に滑って戻る。動摩擦は速度とともに下がる（μ = μ_d + (μ_s−μ_d)e^(−|v|/v_s)）ので自励振動になり、のこぎり波状の摩擦力が扉板と軸を叩く。ゆっくり開けると「カッ…カッ」とした断続音、速いと「ギィー」と連続音になる（周期 ≈ 2(μ_s−μ_d)N/(k·v_b)）。',
    params: [
      { key: 'vmax', label: '開ける速さ（軸の滑り速度）', min: 0.005, max: 0.08, step: 0.001, value: 0.03, unit: 'm/s' },
      { key: 'N', label: '押しつけ力 N', min: 2, max: 40, step: 0.5, value: 10, unit: 'N' },
      { key: 'dmu', label: 'μs − μd', min: 0.05, max: 0.4, step: 0.01, value: 0.22, unit: '' },
      { key: 'k', label: '接触ばね k', min: 1, max: 15, step: 0.1, value: 4, unit: '×10⁴ N/m' },
      { key: 'T', label: '開けている時間', min: 1, max: 4, step: 0.1, value: 2.6, unit: 's' },
    ],
    render(P, fs) {
      const T = P.T, out = buf(T + 0.7, fs), N = out.length;
      const m = 0.002, k = P.k * 1e4, cdamp = 2 * 0.02 * Math.sqrt(k * m);
      const mus = 0.55, mud = mus - P.dmu, vs = 0.004, Nf = P.N;
      const sub = 4, dt = 1 / (fs * sub);
      let x = 0, v = 0, stick = true;
      const F = new Float32Array(N);
      for (let n = 0; n < N; n++) {
        const t = n / fs;
        const vb = t < T ? P.vmax * Math.pow(Math.sin(Math.PI * t / T), 1.5) * (1 + 0.15 * Math.sin(TAU * 1.3 * t)) : 0;
        let acc = 0;
        for (let s = 0; s < sub; s++) {
          let Ff;
          if (stick) {
            v = vb; x += v * dt;
            const Fs = -k * x - cdamp * v;
            Ff = -Fs;
            if (Math.abs(Fs) > mus * Nf) stick = false;
          } else {
            const vr = v - vb, Fs = -k * x - cdamp * v;
            const sg = vr !== 0 ? Math.sign(vr) : -Math.sign(Fs);
            Ff = -sg * (mud + (mus - mud) * Math.exp(-Math.abs(vr) / vs)) * Nf;
            v += (Fs + Ff) / m * dt; x += v * dt;
            const vr2 = v - vb;
            if (vr !== 0 && vr2 * vr <= 0 && Math.abs(-k * x - cdamp * vb) <= mus * Nf) { stick = true; v = vb; }
          }
          acc += Ff;
        }
        F[n] = acc / sub;
      }
      const Fh = hp(hp(F, 30, fs), 30, fs);
      const door = plateModes({ a: 2.0, b: 0.85, h: 0.04, E: 9e9, rho: 600, nu: 0.3, eta: 0.015, d0: 6, fmax: 9000, maxModes: 160 });
      const pd = prepModes(door.map(q => Object.assign(q, { a: q.phi(0.03, 0.12) * Math.sqrt(q.rad) })), fs);
      modalAdd(out, pd, Fh, 0);
      const pin = prepModes([[1840, 0.002], [4120, 0.003], [6900, 0.004], [2650, 0.003]].map(([f, eta]) => ({ f, d: Math.PI * f * eta + 8, a: 0.5 })), fs);
      modalAdd(out, pin, Fh, 0);
      fade(out, fs, 0.005, 0.3);
      return out;
    },
  };

  // Minnaert 共鳴: f0 = (1/2πr)·√(3γp0/ρ) ≈ 3.28/r [Hz]（r は m）
  // 減衰 d = 0.13f0 + 0.0072 f0^1.5、浮上中の音程上昇 f(t) = f0(1 + ξ d t)（van den Doel 2005）
  function addBubble(out, t0, r, amp, xi, fs) {
    const f0 = 3.283 / r, d = 0.13 * f0 + 0.0072 * f0 ** 1.5;
    const n0 = Math.floor(t0 * fs), len = Math.min(out.length - n0, Math.ceil(7 / d * fs));
    let ph = 0;
    for (let i = 0; i < len; i++) {
      const t = i / fs, f = f0 * (1 + xi * d * t);
      if (f > 0.45 * fs) break;
      ph += TAU * f / fs;
      const att = Math.min(1, i / (0.0004 * fs)); // 0.4 ms で立ち上がる
      out[n0 + i] += amp * att * Math.exp(-d * t) * Math.sin(ph);
    }
  }
  function addSplash(out, t0, amp, r, fs) {
    const n0 = Math.floor(t0 * fs), len = Math.floor(0.004 * fs);
    let p = 0;
    for (let i = 0; i < len && n0 + i < out.length; i++) { const w = (r() * 2 - 1); out[n0 + i] += amp * (w - p) * Math.exp(-i / (0.0008 * fs)); p = w; }
  }

  SOUNDS.drip = {
    name: '水滴',
    model: 'Minnaert の気泡共鳴（音程が上がる減衰正弦）',
    about: '蛇口から水面へ落ちる水滴。音の正体は衝突のときに巻き込まれた気泡の体積振動で、半径 r の気泡は f₀ ≈ 3.28/r Hz（r=2.5 mm で約 1.3 kHz）で鳴る。気泡が浮き上がりながら形を変えるので音程が速く上がり（「ポチャ」の「チャ」）、減衰 d = 0.13f₀ + 0.0072f₀^1.5 で数十 ms で消える。気泡ができない滴は小さな「ピチャ」だけになる。',
    params: [
      { key: 'rate', label: '落ちる間隔', min: 0.15, max: 1.5, step: 0.01, value: 0.55, unit: 's' },
      { key: 'rb', label: '気泡の半径', min: 0.8, max: 6, step: 0.1, value: 2.6, unit: 'mm' },
      { key: 'spread', label: '大きさのばらつき', min: 0, max: 0.6, step: 0.01, value: 0.25, unit: '' },
      { key: 'xi', label: '音程上昇 ξ', min: 0, max: 0.3, step: 0.005, value: 0.1, unit: '' },
      { key: 'pb', label: '気泡ができる確率', min: 0, max: 1, step: 0.05, value: 0.85, unit: '' },
    ],
    render(P, fs, seed) {
      const r = rng(seed || 23), out = buf(5, fs);
      let t = 0.08;
      while (t < 4.4) {
        const rb = P.rb / 1000 * Math.exp(P.spread * gauss(r) * 0.6);
        addSplash(out, t, 0.025, r, fs);
        if (r() < P.pb) addBubble(out, t + 0.002 + 0.006 * r(), rb, Math.pow(rb / 0.0026, 1.5), P.xi, fs);
        t += P.rate * (0.85 + 0.3 * r());
      }
      return out;
    },
  };

  SOUNDS.rain = {
    name: '水面に降る雨',
    model: '多数の雨粒（ポアソン到来）×衝突音＋Minnaert 気泡',
    about: '雨粒がポアソン過程でランダムに水面へ落ちる。粒の大きさは指数分布（マーシャル–パーマー型）で、どの粒も短い衝突音を出し、一部が小さな気泡（半径 0.2〜1.5 mm → 2〜16 kHz）を巻き込んで「チリチリ」した高い成分になる。粒が多いほど音が平均化されて「サー」というノイズに近づく。',
    params: [
      { key: 'rate', label: '雨粒の数', min: 50, max: 4000, step: 10, value: 1200, unit: '/s' },
      { key: 'r', label: '平均粒径（半径）', min: 0.3, max: 2.5, step: 0.05, value: 0.9, unit: 'mm' },
      { key: 'pb', label: '気泡ができる確率', min: 0, max: 0.8, step: 0.01, value: 0.25, unit: '' },
    ],
    render(P, fs, seed) {
      const r = rng(seed || 31), dur = 6, out = buf(dur, fs);
      let t = 0;
      while (true) {
        t += -Math.log(1 - r()) / P.rate;
        if (t > dur - 0.05) break;
        const rd = Math.min(3, Math.max(0.15, -Math.log(1 - r()) * P.r)) / 1000;
        addSplash(out, t, 0.25 * (rd / 0.001) ** 2, r, fs);
        if (r() < P.pb) {
          const rb = Math.min(1.5e-3, Math.max(2e-4, rd * (0.2 + 0.5 * r())));
          addBubble(out, t + 0.001 + 0.003 * r(), rb, 0.6 * (rb / 0.0005) ** 1.2, 0.1, fs);
        }
      }
      return fade(hp(out, 60, fs), fs, 0.4, 0.6);
    },
  };

  SOUNDS.wind = {
    name: '電線の風切り音',
    model: 'カルマン渦のエオルス音（ストローハル数）＋突風の確率過程',
    about: '風が電線に当たると、後ろに交互の渦（カルマン渦）ができて揚力が振動し、f = St·U/d（St≈0.2）の音が出る。直径 3 mm の線に 10 m/s の風なら約 670 Hz。風速 U はオルンシュタイン＝ウーレンベック過程で揺らぎ（突風）、音程がそれに合わせて上下する。音圧は双極子音源なので ∝ U³、周りの乱流のザーッという成分は ∝ U²。',
    params: [
      { key: 'U', label: '平均風速', min: 2, max: 25, step: 0.5, value: 9, unit: 'm/s' },
      { key: 'gust', label: '突風の強さ σ', min: 0, max: 6, step: 0.1, value: 2.5, unit: 'm/s' },
      { key: 'd', label: '電線の直径', min: 1, max: 12, step: 0.5, value: 3, unit: 'mm' },
      { key: 'turb', label: '乱流ノイズ', min: 0, max: 2, step: 0.05, value: 1, unit: '×' },
    ],
    render(P, fs, seed) {
      const r = rng(seed || 41), dur = 7, out = buf(dur, fs), N = out.length;
      const B = 64, nb = Math.ceil(N / B) + 1, U = new Float64Array(nb);
      let u = P.U; const tau = 1.2, dtb = B / fs;
      for (let i = 0; i < nb; i++) { u += (P.U - u) / tau * dtb + P.gust * Math.sqrt(2 * dtb / tau) * gauss(r); U[i] = Math.max(0.5, u); }
      const wires = [[P.d, 1], [P.d * 1.7, 0.6], [P.d * 2.9, 0.4]];
      for (const [dmm, wgt] of wires) {
        const d = dmm / 1000;
        let y1 = 0, y2 = 0, x1 = 0, x2 = 0, c = null;
        for (let n = 0; n < N; n++) {
          const ub = U[(n / B) | 0];
          if (n % B === 0) c = biq('bp', 0.2 * ub / d, 35, fs);
          const xn = gauss(r);
          const y = c[0] * xn + c[1] * x1 + c[2] * x2 - c[3] * y1 - c[4] * y2;
          x2 = x1; x1 = xn; y2 = y1; y1 = y;
          out[n] += wgt * y * (ub / 10) ** 3 * 6;
        }
      }
      // 乱流の広帯域成分: ブラウン雑音を風速に比例した帯域で
      let br = 0, y1 = 0, y2 = 0, x1 = 0, x2 = 0, c = null;
      for (let n = 0; n < N; n++) {
        const ub = U[(n / B) | 0];
        if (n % B === 0) c = biq('lp', 150 + 45 * ub, 0.6, fs);
        br = 0.995 * br + 0.1 * gauss(r);
        const y = c[0] * br + c[1] * x1 + c[2] * x2 - c[3] * y1 - c[4] * y2;
        x2 = x1; x1 = br; y2 = y1; y1 = y;
        out[n] += P.turb * y * (ub / 10) ** 2 * 0.12;
      }
      return fade(hp(out, 40, fs), fs, 0.8, 1.0);
    },
  };

  // =====================================================================
  //   環境の反響（インパルス応答）
  // =====================================================================
  // 材料の吸音率（125 Hz〜8 kHz の 7 オクターブ帯域、代表値）
  const MAT = {
    plaster: [0.013, 0.015, 0.02, 0.03, 0.04, 0.05, 0.05],
    gypsum: [0.29, 0.10, 0.05, 0.04, 0.07, 0.09, 0.09],   // 間柱に張った石こうボード（低音で板振動）
    carpet: [0.08, 0.24, 0.57, 0.69, 0.71, 0.73, 0.73],
    curtain: [0.07, 0.31, 0.49, 0.75, 0.70, 0.60, 0.60],
    woodpanel: [0.18, 0.12, 0.10, 0.09, 0.08, 0.07, 0.07],
    concrete: [0.01, 0.012, 0.016, 0.019, 0.023, 0.035, 0.04],
    concreteRough: [0.02, 0.03, 0.03, 0.04, 0.05, 0.07, 0.08],
    asphalt: [0.02, 0.03, 0.03, 0.03, 0.03, 0.02, 0.02],
    rock: [0.02, 0.02, 0.03, 0.04, 0.05, 0.05, 0.06],
    grass: [0.11, 0.26, 0.60, 0.69, 0.92, 0.99, 0.99],
    soil: [0.15, 0.25, 0.40, 0.55, 0.60, 0.60, 0.65],
  };

  // 直方体の部屋: 鏡像法（初期反射）＋ セイビンの式で帯域ごとの残響時間を出した拡散テール
  function shoebox(cfg, fs, dist, seed) {
    const [Lx, Ly, Lz] = cfg.dims, V = Lx * Ly * Lz;
    const S = { x: Ly * Lz, y: Lx * Lz, z: Lx * Ly }, Stot = 2 * (S.x + S.y + S.z);
    const W = cfg.walls, rt = [], beta = [];
    for (let b = 0; b < 7; b++) {
      const A = S.x * (W.x0[b] + W.x1[b]) + S.y * (W.y0[b] + W.y1[b]) + S.z * (W.z0[b] + W.z1[b]) + (cfg.extra ? cfg.extra[b] : 0);
      rt.push(0.161 * V / (A + 4 * AIR[b] * V));          // セイビン + 空気吸収 4mV
      beta.push(Math.sqrt(Math.max(0, 1 - Math.min(0.99, A / Stot)))); // 平均の反射率（振幅）
    }
    const rc = cfg.rcv, dir = cfg.dir;
    const src = [0, 1, 2].map(i => Math.min(cfg.dims[i] - 0.3, Math.max(0.3, rc[i] + dir[i] * dist)));
    const rd = Math.hypot(src[0] - rc[0], src[1] - rc[1], src[2] - rc[2]);
    const tE = cfg.tEarly, tX = 0.7 * tE;
    const len = Math.ceil(Math.min(9, tE + 1.15 * Math.max(...rt)) * fs);
    const wE = t => t < tX ? 1 : t >= tE ? 0 : 0.5 + 0.5 * Math.cos(Math.PI * (t - tX) / (tE - tX));
    const r = rng(seed || 5);
    const ears = [[-0.09, 0, 0], [0.09, 0, 0]].map(o => [rc[0] + o[0], rc[1] + o[1], rc[2] + o[2]]);
    const Nmax = cfg.dims.map(L => Math.ceil(C * tE / (2 * L)) + 1);
    const res = [];
    for (const ear of ears) {
      const groups = new Map();
      for (let nx = -Nmax[0]; nx <= Nmax[0]; nx++) for (let px = 0; px < 2; px++)
        for (let ny = -Nmax[1]; ny <= Nmax[1]; ny++) for (let py = 0; py < 2; py++)
          for (let nz = -Nmax[2]; nz <= Nmax[2]; nz++) for (let pz = 0; pz < 2; pz++) {
            const o = Math.abs(nx - px) + Math.abs(nx) + Math.abs(ny - py) + Math.abs(ny) + Math.abs(nz - pz) + Math.abs(nz);
            if (o === 0) continue; // 直接音はドライ側
            const ix = (1 - 2 * px) * src[0] + 2 * nx * Lx, iy = (1 - 2 * py) * src[1] + 2 * ny * Ly, iz = (1 - 2 * pz) * src[2] + 2 * nz * Lz;
            const d = Math.hypot(ix - ear[0], iy - ear[1], iz - ear[2]);
            let t = d / C;
            if (t >= tE) continue;
            if (o >= 2) t += gauss(r) * 2e-5 * o;          // 壁の凹凸による時間のゆらぎ
            if (!groups.has(o)) groups.set(o, { b: new Float32Array(Math.ceil(tE * fs) + 2), ds: 0, n: 0 });
            const G = groups.get(o), p = t * fs, i0 = Math.floor(p), fr = p - i0, a = rd / d * wE(t);
            G.b[i0] += a * (1 - fr); G.b[i0 + 1] += a * fr; G.ds += d; G.n++;
          }
      const out = new Float32Array(len);
      for (const [o, G] of groups) {
        const dm = G.ds / G.n;
        const g = beta.map((bb, b) => Math.pow(bb, o) * Math.exp(-AIR[b] * dm / 2));
        const y = bandGains(G.b, g, fs);
        for (let n = 0; n < y.length && n < len; n++) out[n] += y[n];
      }
      // 拡散テール: 鏡像の密度から導いたエネルギー包絡 σ²(t) = 4πc·rd²/(V·fs)·e^(−13.82t/RT)
      const s0 = Math.sqrt(4 * Math.PI * C * rd * rd / (V * fs));
      const noise = new Float32Array(len);
      for (let n = Math.floor(tX * fs); n < len; n++) noise[n] = gauss(r);
      const tail = bandEnvelopes(noise, (b, t) => t < tX ? 0 : s0 * (1 - wE(t)) * Math.exp(-6.91 * t / rt[b]), fs);
      for (let n = 0; n < len; n++) out[n] += tail[n];
      res.push(out);
    }
    return { L: res[0], R: res[1], rt, tEarly: tE, rd, V };
  }

  // 屋外の谷: 地面反射 ＋ 両側の崖の間を往復するエコー（空気吸収つき）＋ 地形での散乱
  function canyon(cfg, fs, dist, seed) {
    const Wd = cfg.width, xr = cfg.xr, hs = 1.2, hr = 1.6, K = cfg.orders;
    const r = rng(seed || 9);
    const gRock = cfg.rock.map(a => Math.sqrt(1 - a) * cfg.specular);
    const gGround = cfg.ground.map(a => Math.sqrt(1 - a));
    const rd = Math.hypot(dist, hs - hr);
    const len = Math.ceil(cfg.len * fs);
    const res = [];
    let firstCliff = Infinity, firstAmp = 0;
    for (const ox of [-0.09, 0.09]) {
      const out = new Float32Array(len), xe = xr + ox;
      for (let n = -K; n <= K; n++) for (let p = 0; p < 2; p++) for (let pz = 0; pz < 2; pz++) {
        const o = Math.abs(n - p) + Math.abs(n);
        if (o === 0 && pz === 0) continue;
        if (o > K) continue;
        const ix = (1 - 2 * p) * xr + 2 * n * Wd, iz = pz ? -hs : hs;
        const d = Math.hypot(ix - xe, dist, iz - hr), t = d / C + (o ? gauss(r) * 3e-4 : 0);
        if (t * fs >= len - 2) continue;
        const g = gRock.map((gr, b) => Math.pow(gr, o) * (pz ? gGround[b] : 1) * Math.exp(-AIR[b] * d / 2) * rd / d);
        addEcho(out, t, g, fs);
        if (o === 1 && t < firstCliff) { firstCliff = t; firstAmp = g[3]; }
      }
      res.push(out);
    }
    // 崖や木々で散乱した成分（経験的な近似: 最初の崖エコーから立ち上がり、帯域ごとに減衰）
    const s0 = cfg.diffuse * firstAmp / Math.sqrt(0.03 * fs);
    for (const out of res) {
      const noise = new Float32Array(len);
      for (let n = Math.floor(firstCliff * 0.8 * fs); n < len; n++) noise[n] = gauss(r);
      const tail = bandEnvelopes(noise, (b, t) => {
        if (t < firstCliff * 0.8) return 0;
        const rise = Math.min(1, (t - firstCliff * 0.8) / (0.25 * firstCliff));
        return s0 * rise * Math.exp(-6.91 * (t - firstCliff) / cfg.rt[b]);
      }, fs);
      for (let n = 0; n < len; n++) out[n] += tail[n];
    }
    return { L: res[0], R: res[1], rt: cfg.rt, tEarly: firstCliff, rd };
  }

  const ENVS = {
    room: {
      name: '書斎（小部屋）',
      about: '4.2 × 3.4 × 2.6 m（37 m³）。床はカーペット、窓にカーテン、本棚とソファ。鏡像法で 40 ms までの反射を計算し、その先はセイビンの式の残響時間で減衰する拡散ノイズに引き継ぐ。',
      dist: { min: 0.5, max: 3, step: 0.1, value: 1.5 },
      cfg: {
        dims: [4.2, 3.4, 2.6], rcv: [2.1, 1.0, 1.2], dir: [0.15, 1, 0.05], tEarly: 0.04,
        walls: { x0: MAT.gypsum, x1: MAT.curtain, y0: MAT.gypsum, y1: MAT.gypsum, z0: MAT.carpet, z1: MAT.gypsum },
        extra: [1.2, 2.0, 2.8, 3.2, 3.4, 3.6, 3.6], // 本棚・ソファの吸音力 [m²]
      },
      build(fs, dist, seed) { return shoebox(this.cfg, fs, dist, seed); },
    },
    hall: {
      name: 'コンサートホール',
      about: '32 × 22 × 14 m（9,900 m³）、客席 500 m²（満席）、壁は木の内装。初期反射を 160 ms まで鏡像法で計算。低音ほど長く残る（空気吸収で 8 kHz はすぐ消える）。',
      dist: { min: 2, max: 20, step: 0.5, value: 9 },
      cfg: {
        dims: [32, 22, 14], rcv: [16, 5, 1.6], dir: [0.1, 1, 0.08], tEarly: 0.16,
        walls: { x0: MAT.woodpanel, x1: MAT.woodpanel, y0: MAT.woodpanel, y1: MAT.plaster, z0: MAT.woodpanel, z1: MAT.plaster },
        extra: [0.6, 0.74, 0.88, 0.96, 0.93, 0.85, 0.80].map(a => a * 500 - 0.1 * 500), // 客席が床を置き換える分
      },
      build(fs, dist, seed) { return shoebox(this.cfg, fs, dist, seed); },
    },
    tunnel: {
      name: 'コンクリートのトンネル',
      about: '幅 6 m・高さ 5 m・長さ 150 m の素打ちコンクリート（両端は開口）。断面の中で往復する反射が 17 ms 間隔の「フラッターエコー」になり、硬い壁で残響が長い。',
      dist: { min: 1, max: 30, step: 0.5, value: 7 },
      cfg: {
        dims: [6, 150, 5], rcv: [3.2, 60, 1.6], dir: [0, 1, 0], tEarly: 0.3,
        walls: { x0: MAT.concreteRough, x1: MAT.concreteRough, y0: [1, 1, 1, 1, 1, 1, 1], y1: [1, 1, 1, 1, 1, 1, 1], z0: MAT.asphalt, z1: MAT.concreteRough },
      },
      build(fs, dist, seed) { return shoebox(this.cfg, fs, dist, seed); },
    },
    canyon: {
      name: '屋外の谷（崖のこだま）',
      about: '幅 180 m の谷底、草地の上。足元の地面反射（わずかな櫛形フィルタ）と、50 m 先と 130 m 先の岩壁からのこだまが往復する。遠いこだまほど空気吸収で高音が抜けてこもる。',
      dist: { min: 2, max: 40, step: 1, value: 10 },
      cfg: { width: 180, xr: 50, orders: 7, len: 6.5, rock: MAT.rock, specular: 0.85, ground: MAT.soil, diffuse: 0.35, rt: [3.2, 3.0, 2.6, 2.1, 1.5, 0.9, 0.5] },
      build(fs, dist, seed) { return canyon(this.cfg, fs, dist, seed); },
    },
  };
  // トンネルの両端は開口（吸音率 1）だが、壁の面積としては断面 30 m² だけ。
  // dims[1]=150 の y 面（端面）を吸音率 1 にしてあるので、セイビン計算は開口を正しく含む。

  // =====================================================================
  //   FFT 畳み込み（Node での書き出し用。ブラウザは ConvolverNode を使う）
  // =====================================================================
  function fft(re, im, inv) {
    const n = re.length;
    for (let i = 1, j = 0; i < n; i++) {
      let bit = n >> 1;
      for (; j & bit; bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) { let t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (let len = 2; len <= n; len <<= 1) {
      const ang = (inv ? 2 : -2) * Math.PI / len, wr = Math.cos(ang), wi = Math.sin(ang);
      for (let i = 0; i < n; i += len) {
        let cr = 1, ci = 0;
        for (let j = 0; j < len / 2; j++) {
          const a = i + j, b = a + len / 2;
          const tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
          re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
          const ncr = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = ncr;
        }
      }
    }
    if (inv) for (let i = 0; i < n; i++) { re[i] /= n; im[i] /= n; }
  }
  // x（実数）を L/R の IR で畳み込む: h = hL + i·hR として 1 回の複素畳み込みで両方得る
  function convolveStereo(x, L, R) {
    const m = x.length + L.length - 1;
    let n = 1; while (n < m) n <<= 1;
    const xr = new Float64Array(n), xi = new Float64Array(n), hr = new Float64Array(n), hi = new Float64Array(n);
    xr.set(x); hr.set(L); hi.set(R);
    fft(xr, xi, false); fft(hr, hi, false);
    for (let k = 0; k < n; k++) {
      const a = xr[k] * hr[k] - xi[k] * hi[k], b = xr[k] * hi[k] + xi[k] * hr[k];
      xr[k] = a; xi[k] = b;
    }
    fft(xr, xi, true);
    return { L: Float32Array.from(xr.subarray(0, m)), R: Float32Array.from(xi.subarray(0, m)) };
  }

  function defaults(id) { const o = {}; for (const p of SOUNDS[id].params) o[p.key] = p.value; return o; }

  const PS = { SOUNDS, ENVS, BANDS, MAT, defaults, convolveStereo, hertz, plateModes, beamModes };
  root.PS = PS;
  if (typeof module !== 'undefined' && module.exports) module.exports = PS;
})(typeof globalThis !== 'undefined' ? globalThis : this);
