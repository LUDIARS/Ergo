// 物理モデル効果音ラボの画面。合成は dsp.js（window.PS）、反響の畳み込みは Web Audio の ConvolverNode。
// CSP（script-src 'self' / style-src 'self'）で動くよう、インラインのスクリプトと style 属性は使わない。
// 位置や幅は CSSOM（element.style.*）で設定する。
(function () {
  'use strict';
  const FS = 48000;
  const PS = window.PS;
  const $ = id => document.getElementById(id);
  const ENV_DRY = { name: 'ドライ（直接音だけ）', about: '反響のない無響室の状態です。物理モデルが出した音そのもので、ほかの環境はこれに直接音以外の反射と残響を足したものです。' };
  const state = { snd: 'wood', env: 'hall', P: {}, dist: {}, mix: 1, seed: 1 };
  for (const id in PS.SOUNDS) state.P[id] = PS.defaults(id);
  for (const id in PS.ENVS) state.dist[id] = PS.ENVS[id].dist.value;
  try { const s = JSON.parse(localStorage.getItem('physlab') || 'null'); if (s && s.snd in PS.SOUNDS) Object.assign(state, { snd: s.snd, env: s.env in PS.ENVS || s.env === 'dry' ? s.env : 'hall' }); } catch (e) {}
  const save = () => { try { localStorage.setItem('physlab', JSON.stringify({ snd: state.snd, env: state.env })); } catch (e) {} };

  const fmt = (v, step) => { const d = step >= 1 ? 0 : Math.min(3, Math.ceil(-Math.log10(step) - 1e-9)); return (+v).toFixed(d); };
  const esc = s => String(s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]);

  // ---- 選択 UI ----
  $('snd').innerHTML = Object.entries(PS.SOUNDS).map(([id, s]) => `<button type="button" class="chip" data-id="${id}">${esc(s.name)}</button>`).join('');
  $('env').innerHTML = [['dry', ENV_DRY]].concat(Object.entries(PS.ENVS)).map(([id, e]) => `<button type="button" class="chip" data-id="${id}">${esc(e.name.replace(/（.*）/, ''))}</button>`).join('');
  $('snd').addEventListener('click', e => { const b = e.target.closest('button'); if (!b) return; state.snd = b.dataset.id; save(); paint(); schedule(true); });
  $('env').addEventListener('click', e => { const b = e.target.closest('button'); if (!b) return; state.env = b.dataset.id; save(); paint(); schedule(true); });

  function slider(id, label, p, val, unit) {
    return `<div class="p"><label for="${id}">${esc(label)}</label><output id="${id}o">${fmt(val, p.step)}${unit ? ' ' + esc(unit) : ''}</output>
      <input type="range" id="${id}" min="${p.min}" max="${p.max}" step="${p.step}" value="${val}"></div>`;
  }
  function paint() {
    for (const b of $('snd').children) b.setAttribute('aria-pressed', b.dataset.id === state.snd);
    for (const b of $('env').children) b.setAttribute('aria-pressed', b.dataset.id === state.env);
    const S = PS.SOUNDS[state.snd], P = state.P[state.snd];
    $('pTitle').textContent = S.name + 'のパラメータ';
    $('pSub').textContent = '既定値は実在の材料定数（木 E≈11 GPa、鋼 200 GPa、ガラス 70 GPa など）に合わせています。';
    $('params').innerHTML = S.params.map(p => slider('p_' + p.key, p.label, p, P[p.key], p.unit)).join('') + '<button type="button" class="reset" id="reset">既定値に戻す</button>';
    $('mTitle').textContent = S.name;
    $('mModel').textContent = S.model;
    $('mAbout').textContent = S.about;
    const E = state.env === 'dry' ? ENV_DRY : PS.ENVS[state.env];
    $('eTitle').textContent = E.name;
    $('eAbout').textContent = E.about;
    if (state.env === 'dry') {
      $('envParams').innerHTML = '<p class="sub flush">ドライでは距離と反響量は使いません。上の環境を選ぶと反響がかかります。</p>';
      $('rt').innerHTML = '';
    } else {
      const d = E.dist;
      $('envParams').innerHTML = slider('dist', '音源までの距離', d, state.dist[state.env], 'm') + slider('mix', '反響量（1.0 = 物理どおり）', { min: 0, max: 2, step: 0.05 }, state.mix, '×');
    }
  }
  $('params').addEventListener('input', e => {
    const k = e.target.id.slice(2), p = PS.SOUNDS[state.snd].params.find(q => q.key === k);
    if (!p) return;
    state.P[state.snd][k] = +e.target.value;
    $(e.target.id + 'o').textContent = fmt(e.target.value, p.step) + (p.unit ? ' ' + p.unit : '');
    schedule(true);
  });
  $('params').addEventListener('click', e => { if (e.target.id === 'reset') { state.P[state.snd] = PS.defaults(state.snd); paint(); schedule(true); } });
  $('envParams').addEventListener('input', e => {
    if (e.target.id === 'dist') { state.dist[state.env] = +e.target.value; $('disto').textContent = fmt(e.target.value, PS.ENVS[state.env].dist.step) + ' m'; }
    if (e.target.id === 'mix') { state.mix = +e.target.value; $('mixo').textContent = fmt(e.target.value, 0.05) + ' ×'; }
    schedule(true);
  });
  $('take').addEventListener('click', () => { state.seed = (state.seed * 16807) % 2147483647; schedule(true, true); });

  // 帯域ごとの残響時間を棒で描く（幅は CSSOM で設定。style 属性は CSP で止まるため使わない）
  function paintRT(ir) {
    const box = $('rt');
    box.textContent = '';
    const grid = document.createElement('div');
    grid.className = 'rt';
    PS.BANDS.forEach((f, i) => {
      const name = document.createElement('span');
      name.textContent = f >= 1000 ? f / 1000 + ' kHz' : f + ' Hz';
      const track = document.createElement('span');
      track.className = 't';
      const fill = document.createElement('i');
      fill.style.width = Math.min(100, ir.rt[i] / 6 * 100).toFixed(1) + '%';
      track.appendChild(fill);
      const val = document.createElement('b');
      val.textContent = ir.rt[i].toFixed(2) + ' s';
      grid.append(name, track, val);
    });
    const note = document.createElement('p');
    note.className = 'sub after';
    note.textContent = '残響時間 RT60（帯域ごと）。' + (state.env === 'canyon' ? '谷は散乱成分の減衰時間で、こだま自体は崖までの距離で決まります。' : 'セイビンの式に空気吸収 4mV を加えて計算。');
    box.append(grid, note);
  }

  // ---- 合成 ----
  const irCache = new Map(), refGain = {};
  function getIR(env) {
    const key = env + '@' + state.dist[env];
    if (!irCache.has(key)) { if (irCache.size > 12) irCache.clear(); irCache.set(key, PS.ENVS[env].build(FS, state.dist[env], 1234)); }
    return irCache.get(key);
  }
  function peak(a) { let m = 0; for (let i = 0; i < a.length; i++) { const v = Math.abs(a[i]); if (v > m) m = v; } return m; }
  let ac = null, cur = null, rendered = null, timer = 0, busy = false, again = false, wantPlay = false;

  function schedule(play, force) { wantPlay = wantPlay || (play && $('auto').checked && ac); clearTimeout(timer); timer = setTimeout(render, force ? 0 : 140); }
  async function render() {
    if (busy) { again = true; return; }
    busy = true; $('stat').textContent = '合成中…';
    await new Promise(r => setTimeout(r, 20));
    const t0 = performance.now();
    try {
      const id = state.snd;
      if (!(id in refGain)) refGain[id] = 0.3 / Math.max(1e-9, peak(PS.SOUNDS[id].render(PS.defaults(id), FS, 1)));
      const dry = PS.SOUNDS[id].render(state.P[id], FS, state.seed);
      for (let i = 0; i < dry.length; i++) dry[i] *= refGain[id];
      let out;
      if (state.env === 'dry') {
        out = [dry, dry];
      } else {
        const ir = getIR(state.env);
        const len = dry.length + ir.L.length;
        const oc = new OfflineAudioContext(2, len, FS);
        const b = oc.createBuffer(1, dry.length, FS); b.copyToChannel(dry, 0);
        const irb = oc.createBuffer(2, ir.L.length, FS); irb.copyToChannel(ir.L, 0); irb.copyToChannel(ir.R, 1);
        const src = oc.createBufferSource(); src.buffer = b;
        const cv = oc.createConvolver(); cv.normalize = false; cv.buffer = irb;
        const wg = oc.createGain(); wg.gain.value = state.mix;
        src.connect(oc.destination); src.connect(cv); cv.connect(wg); wg.connect(oc.destination);
        src.start();
        const res = await oc.startRendering();
        out = [res.getChannelData(0), res.getChannelData(1)];
        paintRT(ir);
      }
      const pk = Math.max(peak(out[0]), peak(out[1]));
      let g = 1;
      if (pk > 0.98) { g = 0.98 / pk; }
      const buf = new AudioBuffer({ length: out[0].length, numberOfChannels: 2, sampleRate: FS });
      buf.copyToChannel(out[0].map(v => v * g), 0); buf.copyToChannel(out[1].map(v => v * g), 1);
      rendered = buf;
      drawSpec(buf);
      const ms = Math.round(performance.now() - t0);
      $('stat').textContent = `${(buf.duration).toFixed(1)} 秒・合成 ${ms} ms${g < 1 ? '・音量を下げて表示' : ''}`;
      if (wantPlay) { wantPlay = false; play(); }
    } catch (err) {
      $('stat').textContent = '合成できませんでした: ' + err.message;
    }
    busy = false;
    if (again) { again = false; render(); }
  }

  // ---- 再生 ----
  function newContext() { try { return new AudioContext({ sampleRate: FS }); } catch (e) { return new AudioContext(); } }
  function stop() { if (cur) { try { cur.stop(); } catch (e) {} cur = null; } $('ph').classList.remove('on'); $('play').textContent = '▶ 再生'; }
  function play() {
    if (!rendered) return;
    if (!ac) ac = newContext();
    ac.resume();
    stop();
    const s = ac.createBufferSource(); s.buffer = rendered; s.connect(ac.destination);
    const t0 = ac.currentTime + 0.02, dur = rendered.duration; s.start(t0); cur = s;
    s.onended = () => { if (cur === s) stop(); };
    $('play').textContent = '■ 停止';
    const ph = $('ph'), fig = $('fig');
    ph.classList.add('on');
    const tick = () => { if (cur !== s) return; const f = Math.max(0, (ac.currentTime - t0) / dur); ph.style.left = (f * fig.clientWidth) + 'px'; if (f < 1) requestAnimationFrame(tick); };
    requestAnimationFrame(tick);
  }
  $('play').addEventListener('click', () => { if (cur) stop(); else { if (!ac) ac = newContext(); play(); } });

  // ---- スペクトログラム ----
  const CMAP = [[6, 15, 42], [30, 40, 110], [120, 20, 120], [224, 17, 95], [255, 140, 150], [255, 230, 236], [255, 255, 255]];
  function col(v) { v = Math.max(0, Math.min(0.9999, v)) * (CMAP.length - 1); const i = Math.floor(v), f = v - i, a = CMAP[i], b = CMAP[i + 1]; return [a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f, a[2] + (b[2] - a[2]) * f]; }
  let lastSpec = null;
  function fftMag(re, im) {
    const n = re.length;
    for (let i = 1, j = 0; i < n; i++) { let bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) { let t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; } }
    for (let len = 2; len <= n; len <<= 1) { const ang = -2 * Math.PI / len, wr = Math.cos(ang), wi = Math.sin(ang); for (let i = 0; i < n; i += len) { let cr = 1, ci = 0; for (let j = 0; j < len / 2; j++) { const a = i + j, b = a + len / 2, tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr; re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti; const nc = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = nc; } } }
  }
  function drawSpec(buf) {
    const L = buf.getChannelData(0), R = buf.getChannelData(1), Nf = 1024, hop = 256;
    const frames = Math.max(1, Math.floor((L.length - Nf) / hop)), bins = 342; // 0〜16 kHz
    const win = new Float32Array(Nf).map((_, i) => 0.5 - 0.5 * Math.cos(2 * Math.PI * i / Nf));
    const S = new Float32Array(frames * bins), re = new Float64Array(Nf), im = new Float64Array(Nf);
    for (let f = 0; f < frames; f++) {
      for (let i = 0; i < Nf; i++) { const k = f * hop + i; re[i] = 0.5 * (L[k] + R[k]) * win[i]; im[i] = 0; }
      fftMag(re, im);
      for (let b = 0; b < bins; b++) S[f * bins + b] = 10 * Math.log10(re[b] * re[b] + im[b] * im[b] + 1e-14);
    }
    lastSpec = { S, frames, bins };
    paintSpec();
  }
  function paintSpec() {
    const cv = $('spec'), W = cv.clientWidth, H = cv.clientHeight; if (!lastSpec || !W) return;
    const dpr = Math.min(2, window.devicePixelRatio || 1);
    cv.width = Math.round(W * dpr); cv.height = Math.round(H * dpr);
    const ctx = cv.getContext('2d'), img = ctx.createImageData(cv.width, cv.height), { S, frames, bins } = lastSpec;
    const top = 30, bot = 0;
    for (let x = 0; x < cv.width; x++) {
      const f = Math.min(frames - 1, Math.floor(x / cv.width * frames));
      for (let y = 0; y < cv.height; y++) {
        const b = Math.min(bins - 1, Math.floor((1 - y / cv.height) * bins));
        const db = S[f * bins + b];
        const c = col((db + 110 - bot) / (110 + top));
        const o = (y * cv.width + x) * 4; img.data[o] = c[0]; img.data[o + 1] = c[1]; img.data[o + 2] = c[2]; img.data[o + 3] = 255;
      }
    }
    ctx.putImageData(img, 0, 0);
    ctx.fillStyle = 'rgba(199,208,232,.85)'; ctx.font = `${13 * dpr}px "Red Hat Display",sans-serif`;
    const dur = frames * 256 / FS, step = dur > 6 ? 2 : 1;
    for (let t = step; t < dur; t += step) { const x = t / dur * cv.width; ctx.fillRect(x, cv.height - 6 * dpr, dpr, 6 * dpr); if (W > 420 || t % 2 === 0) ctx.fillText(t + ' s', x + 4 * dpr, cv.height - 8 * dpr); }
    for (const k of [4, 8, 12]) { const y = (1 - k / 16) * cv.height; ctx.fillRect(0, y, 6 * dpr, dpr); ctx.fillText(k + ' kHz', 10 * dpr, y + 4 * dpr); }
  }
  const ro = new ResizeObserver(() => paintSpec()); ro.observe($('fig'));

  paint();
  render();
})();
