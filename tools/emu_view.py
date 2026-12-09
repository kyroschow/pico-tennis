#!/usr/bin/env python3
"""
Turn an emulator run (firmware/test/emu.c: <dir>/frames.z and <dir>/trace.json)
into one self-contained page, <dir>/index.html: the console's VGA frames to
play back, with time-aligned charts of what the remote measured and what the
game decided, and a table of every judged swing. Usually run for you by

    firmware/test/run.sh emu <dir> [key=value ...]

Open the page in Chrome, Edge, Safari or Firefox (it decompresses the frames
with DecompressionStream). No extra packages.
"""

# AI-GENERATED CODE LABELLING: this whole file was written by Claude Code
# (Anthropic, Claude Opus 5.5) on 2026-12-09.
# ################## BEGIN AI-GENERATED CODE ##################
import base64
import os
import sys

PAGE = r"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>pico-tennis emulator</title>
<style>
.viz-root {
  color-scheme: light;
  --surface-0: #f6f6f6; --surface-1: #ffffff; --grid: #e6e6e6; --rule: #c9c9c9;
  --text-primary: #191919; --text-secondary: #666666;
  --series-1: #257de0; --series-2: #f47230; --series-3: #00b894;
  --shade: rgba(37,125,224,0.10); --row-hi: #eef4fc;
}
@media (prefers-color-scheme: dark) {
  :root:where(:not([data-theme="light"])) .viz-root {
    color-scheme: dark;
    --surface-0: #111111; --surface-1: #191919; --grid: #2a2a2a; --rule: #444444;
    --text-primary: #efefef; --text-secondary: #9c9c9c;
    --series-1: #338ced; --series-2: #e76624; --series-3: #00a888;
    --shade: rgba(51,140,237,0.16); --row-hi: #1f2a38;
  }
}
:root[data-theme="dark"] .viz-root {
  color-scheme: dark;
  --surface-0: #111111; --surface-1: #191919; --grid: #2a2a2a; --rule: #444444;
  --text-primary: #efefef; --text-secondary: #9c9c9c;
  --series-1: #338ced; --series-2: #e76624; --series-3: #00a888;
  --shade: rgba(51,140,237,0.16); --row-hi: #1f2a38;
}
body { margin: 0; }
.viz-root { background: var(--surface-0); color: var(--text-primary); font: 13px/1.4 -apple-system, system-ui, sans-serif;
  min-height: 100vh; padding: 12px 16px; box-sizing: border-box; }
h1 { font-size: 16px; margin: 0 0 4px; }
.sub { color: var(--text-secondary); margin: 0 0 10px; }
.top { display: grid; grid-template-columns: minmax(480px, 640px) 1fr; gap: 16px; align-items: start; }
.screen { background: #000; width: 100%; aspect-ratio: 4/3; image-rendering: pixelated; display: block; }
.controls { display: flex; flex-wrap: wrap; gap: 6px; align-items: center; margin: 8px 0; }
button, select { font: inherit; color: var(--text-primary); background: var(--surface-1); border: 1px solid var(--rule);
  border-radius: 6px; padding: 3px 9px; cursor: pointer; }
input[type=range] { width: 100%; }
.readout { font-variant-numeric: tabular-nums; color: var(--text-secondary); }
.panel { background: var(--surface-1); border: 1px solid var(--grid); border-radius: 8px; padding: 10px 12px; }
.panel h2 { font-size: 13px; margin: 0 0 6px; }
.kv { display: grid; grid-template-columns: max-content 1fr; gap: 2px 12px; font-variant-numeric: tabular-nums; }
.kv .k { color: var(--text-secondary); }
.why { margin-top: 8px; color: var(--text-secondary); }
.charts { display: grid; gap: 10px; margin-top: 12px; }
.chart { background: var(--surface-1); border: 1px solid var(--grid); border-radius: 8px; padding: 8px 10px 4px; position: relative; }
.chart .head { display: flex; gap: 14px; align-items: baseline; flex-wrap: wrap; }
.chart .title { font-weight: 600; }
.legend { display: flex; gap: 12px; color: var(--text-secondary); flex-wrap: wrap; }
.legend i { display: inline-block; width: 14px; height: 3px; border-radius: 2px; vertical-align: middle; margin-right: 5px; }
.legend i.dot { width: 8px; height: 8px; border-radius: 50%; }
.chart canvas { width: 100%; height: 150px; display: block; cursor: crosshair; }
.tip { position: absolute; pointer-events: none; background: var(--surface-1); border: 1px solid var(--rule);
  border-radius: 6px; padding: 4px 8px; font-variant-numeric: tabular-nums; display: none; white-space: nowrap; z-index: 2;
  box-shadow: 0 2px 8px rgba(0,0,0,.25); }
table { border-collapse: collapse; width: 100%; font-variant-numeric: tabular-nums; }
th, td { text-align: right; padding: 3px 7px; border-bottom: 1px solid var(--grid); white-space: nowrap; }
th { color: var(--text-secondary); font-weight: 500; position: sticky; top: 0; background: var(--surface-1); }
td:first-child, th:first-child, td.l, th.l { text-align: left; }
tbody tr { cursor: pointer; }
tbody tr.hi { background: var(--row-hi); }
.tablewrap { max-height: 260px; overflow: auto; margin-top: 12px; }
</style>
</head>
<body>
<div class="viz-root">
<h1>pico-tennis emulator</h1>
<p class="sub" id="sub"></p>
<div class="top">
  <div>
    <canvas class="screen" id="screen" width="640" height="480"></canvas>
    <div class="controls">
      <button id="play" title="Space">Play</button>
      <button id="back" title="Left arrow">&#9664; frame</button>
      <button id="fwd" title="Right arrow">frame &#9654;</button>
      <button id="prevj" title="[">&#9198; swing</button>
      <button id="nextj" title="]">swing &#9197;</button>
      <select id="speed"><option value="0.1">0.1×</option><option value="0.25" selected>0.25×</option>
        <option value="0.5">0.5×</option><option value="1">1×</option></select>
      <select id="win"><option value="600">0.6 s</option><option value="1200" selected>1.2 s</option>
        <option value="2500">2.5 s</option><option value="0">all</option></select>
      <span class="readout" id="clock"></span>
    </div>
    <input type="range" id="scrub" min="0" value="0">
  </div>
  <div class="panel">
    <h2 id="jtitle">Swing judgment</h2>
    <div class="kv" id="jkv"></div>
    <div class="why" id="jwhy"></div>
  </div>
</div>
<div class="charts" id="charts"></div>
<div class="panel tablewrap">
  <table id="jtable"><thead><tr>
    <th>#</th><th>t (s)</th><th class="l">result</th><th class="l">how it was decided</th><th>timing ms</th>
    <th>true peak ms</th><th>turn deg/s</th><th>strength</th><th>face °</th><th>face term °</th><th>timing term °</th>
    <th>angle °</th><th>lands x m</th><th>turned, ms after contact</th><th>ball past contact m</th><th>racket–ball m</th></tr></thead><tbody></tbody></table>
</div>
<script id="trace" type="application/json">__TRACE__</script>
<script id="frames" type="text/plain">__FRAMES__</script>
<script>
(async function () {
const T = JSON.parse(document.getElementById('trace').textContent);
const rows = k => { const w = T[k].w, v = T[k].v, o = []; for (let i = 0; i < v.length; i += w) o.push(v.slice(i, i + w)); return o; };
const IMU = rows('imu'), POSES = rows('poses'), PKTS = rows('packets'), SW = rows('swings'), FR = rows('frame'),
      J = rows('judges'), EV = rows('events'), ACT = rows('actions');
const C = T.consts, NF = T.frames, FMS = T.frame_ms;
const RES = ['no ball', 'serve', 'HIT', 'early', 'late'];
const css = n => getComputedStyle(document.querySelector('.viz-root')).getPropertyValue(n).trim();

// ---- frames: each its own zlib stream, 4 bits a pixel (R, B, G-hi, G-lo),
// decoded when shown (a few are kept), so long runs stay light
const bin = Uint8Array.from(atob(document.getElementById('frames').textContent.trim()), c => c.charCodeAt(0));
const OFF = [0]; T.frame_sizes.v.forEach(n => OFF.push(OFF[OFF.length - 1] + n));
const FB = 640 * 480 / 2;
const PAL = []; for (let c = 0; c < 16; c++) PAL.push([(c & 8) ? 255 : 0, (c & 3) * 85, (c & 4) ? 255 : 0]);
const scr = document.getElementById('screen').getContext('2d'), img = scr.createImageData(640, 480);
const cache = new Map();
async function frameBytes(i) {
  if (cache.has(i)) return cache.get(i);
  const ds = new Blob([bin.subarray(OFF[i], OFF[i + 1])]).stream().pipeThrough(new DecompressionStream('deflate'));
  const a = new Uint8Array(await new Response(ds).arrayBuffer());
  cache.set(i, a);
  if (cache.size > 90) cache.delete(cache.keys().next().value);
  return a;
}
async function drawFrame(i) {
  const raw = await frameBytes(i);
  if (i !== cur) return;   // the cursor moved on meanwhile
  const d = img.data;
  for (let p = 0; p < FB; p++) {
    const b = raw[p], a = PAL[b >> 4], c = PAL[b & 15], q = p * 8;
    d[q] = a[0]; d[q + 1] = a[1]; d[q + 2] = a[2]; d[q + 3] = 255;
    d[q + 4] = c[0]; d[q + 5] = c[1]; d[q + 6] = c[2]; d[q + 7] = 255;
  }
  scr.putImageData(img, 0, 0);
  for (let k = 1; k <= 3; k++) if (i + k < NF) frameBytes(i + k);   // ahead, for playback
}

// ---- judgments, with the swing (truth) each one answered
const swingFor = j => SW.find(s => Math.abs(s[5] - j[2]) < 1);
function mode(j) {
  if (j[4] && j[3] !== 2) return 'racket stream: ' + (j[3] === 4 ? 'late, or the ball out of reach' : 'no fast sample in the window');
  const waited = j[20] !== null && j[20] > j[0] + 1 ? '; played when the ball reached the racket' : '';
  if (!j[4]) return 'swing packet (racket stream down)' + waited;
  if (j[5]) return 'at the contact, carried on from a sample short of it' + waited;
  return (j[1] <= j[2] ? 'once samples passed the contact' : 'late: waited for the swing to start') + waited;
}
const f = (x, d = 0) => x === null || x === undefined || Number.isNaN(x) ? '–' : Number(x).toFixed(d);
const tb = document.querySelector('#jtable tbody');
J.forEach((j, n) => {
  const s = swingFor(j), tr = document.createElement('tr');
  const out = j[3] === 2 && Math.abs(j[14]) > C.half_w_singles;
  tr.innerHTML = `<td>${n + 1}</td><td>${f(j[0] / 1000, 2)}</td><td class="l">${RES[j[3]] || '?'}${out ? ' (out wide)' : ''}</td>
    <td class="l">${mode(j)}</td><td>${f(j[6])}</td><td>${s ? f(s[1] - s[5]) : '–'}</td><td>${f(j[7])}</td><td>${f(j[9], 2)}</td>
    <td>${f(j[8], 1)}</td><td>${f(j[11], 1)}</td><td>${f(j[12], 1)}</td><td>${f(j[10], 1)}</td><td>${f(j[14], 2)}</td>
    <td>${j[20] === null ? '–' : f(j[20] - j[2])}</td><td>${f(j[13], 2)}</td><td>${f(j[16], 2)}</td>`;
  tr.onclick = () => seekT(j[0]);
  tb.appendChild(tr);
});

// ---- the subtitle: the scenario, and what happened to alignment
const P = T.params, al = ACT.filter(a => a[1] === 2);
const ALIGN = ['aligned', 'refused: no racket data', 'refused: moving', 'refused: not pointed at the screen'];
document.getElementById('sub').textContent =
  `${P.duration} s, seed ${P.seed}; swings peak at ${P.timing.join(', ')} ms from contact, ${P.peak.join(', ')} deg/s, face ${P.face.join(', ')}°, ` +
  `width ${P.sigma} ms; gyro noise ${P.gyro_noise} deg/s, drift ${P.drift} deg/s` +
  (P.stuck_at >= 0 ? `; IMU stuck at ${P.stuck_at} s for ${P.stuck_for} s` : '') +
  `; link retries ${P.link_retry}` + (P.stream === 0 ? '; racket stream OFF (no gyro bias): swing packets judge' : '') +
  `. Alignment: ${al.length ? ALIGN[al[0][2]] : 'not done'}.`;

// ---- charts: shared time axis around the cursor
const IMU_T = IMU.map(r => r[0]);
const charts = [
  { title: 'Racket turn rate (deg/s)', y: [0, 2000], series: [
      { name: 'true', kind: 'line', data: IMU.map(r => [r[0], r[1]]) },
      { name: 'poses, as the game got them', kind: 'dot', data: POSES.filter(r => r[4] !== null).map(r => [r[4], r[3]]) },
      { name: 'judged at', kind: 'ring', data: J.map(j => [j[1], j[7]]) } ],
    refs: [[C.hit_min_dps, 'hit min ' + C.hit_min_dps]] },
  { title: 'Where the strings face (deg right of the net)', y: [-90, 90], series: [
      { name: 'true', kind: 'line', data: IMU.map(r => [r[0], r[3]]) },
      { name: 'tracked by the console', kind: 'line', data: FR.map(r => [r[0], r[12]]) },
      { name: 'judged at', kind: 'ring', data: J.map(j => [j[1], j[8]]) } ],
    refs: [[0, 'straight']] },
  { title: '|a| at the remote (g)', y: [0, 16], series: [
      { name: 'measured', kind: 'line', data: IMU.map(r => [r[0], r[2]]) },
      { name: 'swing packet: peak', kind: 'ring', data: PKTS.map(p => [p[0], p[3] / 1000]) },
      { name: 'swing packet: arrived', kind: 'dot', data: PKTS.map(p => [p[1], p[3] / 1000]) } ],
    refs: [[C.accel_start_g, 'start ' + C.accel_start_g + ' g'], [C.accel_fast_g, 'full ' + C.accel_fast_g + ' g']] },
  { title: 'Drawn racket head to drawn ball, P1 (m)', y: [0, 4], series: [
      { name: 'distance', kind: 'line', data: FR.map(r => [r[0], Math.hypot(r[2] - r[5], r[3] - r[6], r[4] - r[7])]) },
      { name: "remote's share of the drawn racket ×4", kind: 'line', data: FR.map(r => [r[0], r[8] * 4]) },
      { name: 'at the turnaround', kind: 'ring', data: J.filter(j => j[16] !== null).map(j => [j[20], j[16]]) } ],
    refs: [] },
];
const wrap = document.getElementById('charts');
const SCOL = ['--series-1', '--series-2', '--series-3'];
charts.forEach(ch => {
  const el = document.createElement('div'); el.className = 'chart';
  el.innerHTML = `<div class="head"><span class="title">${ch.title}</span><span class="legend">${
    ch.series.map((s, i) => `<span><i class="${s.kind === 'line' ? '' : 'dot'}" style="background:var(${SCOL[i]})"></i>${s.name}</span>`).join('')
  }<span><i style="background:var(--text-secondary)"></i>planned contact, shaded: hit window</span></span></div><canvas></canvas><div class="tip"></div>`;
  wrap.appendChild(el);
  ch.canvas = el.querySelector('canvas'); ch.tip = el.querySelector('.tip');
  ch.canvas.addEventListener('mousemove', e => hover(ch, e));
  ch.canvas.addEventListener('mouseleave', () => { ch.tip.style.display = 'none'; ch.hoverT = null; drawChart(ch); });
  ch.canvas.addEventListener('click', e => { seekT(xToT(ch, e)); });
});

let cur = 0, playing = false, tPlay = 0, lastNow = 0;
const tOf = i => FR[Math.max(0, Math.min(NF - 1, i))][0];
function range() {
  const w = +document.getElementById('win').value, t = tOf(cur);
  return w ? [t - w / 2, t + w / 2] : [0, tOf(NF - 1)];
}
function xToT(ch, e) {
  const r = ch.canvas.getBoundingClientRect(), [a, b] = range(), L = 44, R = 8;
  return a + (b - a) * Math.max(0, Math.min(1, (e.clientX - r.left - L) / (r.width - L - R)));
}
function nearest(data, t, tol) {
  let lo = 0, hi = data.length - 1;
  if (hi < 0) return null;
  while (lo < hi) { const m = (lo + hi) >> 1; if (data[m][0] < t) lo = m + 1; else hi = m; }
  let best = null;
  for (const k of [lo - 1, lo]) if (k >= 0 && k < data.length && data[k][1] !== null && Math.abs(data[k][0] - t) <= tol &&
    (!best || Math.abs(data[k][0] - t) < Math.abs(best[0] - t))) best = data[k];
  return best;
}
function hover(ch, e) {
  ch.hoverT = xToT(ch, e); drawChart(ch);
  const lines = [`t ${(ch.hoverT / 1000).toFixed(3)} s`];
  ch.series.forEach(s => { const p = nearest(s.data, ch.hoverT, s.kind === 'line' ? 20 : 15); if (p) lines.push(`${s.name}: ${p[1].toFixed(1)}`); });
  ch.tip.innerHTML = lines.join('<br>');
  const r = ch.canvas.getBoundingClientRect(), x = e.clientX - r.left;
  ch.tip.style.display = 'block'; ch.tip.style.top = '28px';
  ch.tip.style.left = (x > r.width - 220 ? x - 210 : x + 14) + 'px';
}
function drawChart(ch) {
  const cv = ch.canvas, dpr = window.devicePixelRatio || 1, W = cv.clientWidth, H = cv.clientHeight;
  if (cv.width !== W * dpr) { cv.width = W * dpr; cv.height = H * dpr; }
  const g = cv.getContext('2d'); g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, W, H);
  const [a, b] = range(), L = 44, R = 8, Tp = 6, B = 18, [y0, y1] = ch.y;
  const X = t => L + (t - a) / (b - a) * (W - L - R), Y = v => Tp + (1 - (v - y0) / (y1 - y0)) * (H - Tp - B);
  g.font = '11px system-ui, sans-serif'; g.textBaseline = 'middle';
  // grid and axes
  g.strokeStyle = css('--grid'); g.lineWidth = 1; g.fillStyle = css('--text-secondary');
  for (let k = 0; k <= 4; k++) { const v = y0 + (y1 - y0) * k / 4, y = Y(v); g.beginPath(); g.moveTo(L, y); g.lineTo(W - R, y); g.stroke();
    g.textAlign = 'right'; g.fillText(String(Math.round(v)), L - 6, y); }
  const span = b - a, step = span > 6000 ? 1000 : span > 2000 ? 500 : span > 900 ? 200 : 100;
  g.textAlign = 'center'; g.textBaseline = 'top';
  for (let t = Math.ceil(a / step) * step; t <= b; t += step) g.fillText((t / 1000).toFixed(step < 1000 ? 1 : 0) + ' s', X(t), H - B + 4);
  g.save(); g.beginPath(); g.rect(L, 0, W - L - R, H - B); g.clip();
  // planned contacts and their windows
  SW.forEach(s => { const c = s[5] + C.window_center_ms, w = C.hit_window_ms;
    if (c + w < a || c - w > b) return;
    g.fillStyle = css('--shade'); g.fillRect(X(c - w), Tp, X(c + w) - X(c - w), H - Tp - B);
    g.strokeStyle = css('--text-secondary'); g.lineWidth = 1; g.setLineDash([]); g.beginPath(); g.moveTo(X(s[5]), Tp); g.lineTo(X(s[5]), H - B); g.stroke(); });
  // decisions
  J.forEach(j => { if (j[0] < a || j[0] > b) return; g.strokeStyle = css('--text-secondary'); g.setLineDash([3, 3]);
    g.beginPath(); g.moveTo(X(j[0]), Tp); g.lineTo(X(j[0]), H - B); g.stroke(); g.setLineDash([]);
    g.fillStyle = css('--text-secondary'); g.textAlign = 'left'; g.textBaseline = 'top'; g.fillText('decided', X(j[0]) + 3, Tp); });
  // reference lines
  ch.refs.forEach(([v, label]) => { g.strokeStyle = css('--text-secondary'); g.setLineDash([5, 4]); g.beginPath();
    g.moveTo(L, Y(v)); g.lineTo(W - R, Y(v)); g.stroke(); g.setLineDash([]); g.fillStyle = css('--text-secondary');
    g.textAlign = 'right'; g.textBaseline = 'bottom'; g.fillText(label, W - R - 4, Y(v) - 2); });
  // series
  ch.series.forEach((s, i) => {
    const col = css(SCOL[i]);
    if (s.kind === 'line') {
      g.strokeStyle = col; g.lineWidth = 2; g.lineJoin = 'round'; g.beginPath(); let pen = false;
      for (const [t, v] of s.data) { if (t < a - 50 || t > b + 50) continue; if (v === null) { pen = false; continue; }
        const x = X(t), y = Y(Math.max(y0, Math.min(y1, v))); if (pen) g.lineTo(x, y); else { g.moveTo(x, y); pen = true; } }
      g.stroke();
    } else {
      for (const [t, v] of s.data) { if (t < a || t > b || v === null) continue;
        const x = X(t), y = Y(Math.max(y0, Math.min(y1, v)));
        g.beginPath(); g.arc(x, y, s.kind === 'ring' ? 5 : 3, 0, 2 * Math.PI);
        g.strokeStyle = css('--surface-1'); g.lineWidth = 2; g.stroke();
        if (s.kind === 'ring') { g.strokeStyle = col; g.lineWidth = 2.5; g.stroke(); } else { g.fillStyle = col; g.fill(); } }
    }
  });
  // the cursor, and the hover line
  g.strokeStyle = css('--text-primary'); g.lineWidth = 1.5; g.beginPath(); g.moveTo(X(tOf(cur)), 0); g.lineTo(X(tOf(cur)), H - B); g.stroke();
  if (ch.hoverT != null) { g.strokeStyle = css('--text-secondary'); g.lineWidth = 1; g.beginPath(); g.moveTo(X(ch.hoverT), 0); g.lineTo(X(ch.hoverT), H - B); g.stroke(); }
  g.restore();
}

// ---- the judgment panel: the last one at or before the cursor
function showJudge() {
  const t = tOf(cur); let k = -1; J.forEach((j, n) => { if (j[0] <= t + 0.5) k = n; });
  [...tb.children].forEach((tr, n) => tr.classList.toggle('hi', n === k));
  const kv = document.getElementById('jkv'), why = document.getElementById('jwhy');
  if (k < 0) { kv.innerHTML = '<span class="k">none yet</span><span></span>'; why.textContent = ''; return; }
  const j = J[k], s = swingFor(j), hit = j[3] === 2;
  document.getElementById('jtitle').textContent = `Swing judgment ${k + 1} of ${J.length}, at ${(j[0] / 1000).toFixed(2)} s`;
  const item = (a, b) => `<span class="k">${a}</span><span>${b}</span>`;
  kv.innerHTML = [
    item('result', RES[j[3]] + (hit && Math.abs(j[14]) > C.half_w_singles ? ' (lands out wide)' : '')),
    item('decided', mode(j)),
    item('moment judged', `${f(j[6])} ms from the planned contact (window ${C.window_center_ms >= 0 ? '+' : ''}${C.window_center_ms} ±${C.hit_window_ms})`),
    item('true swing peak', s ? `${f(s[1] - s[5])} ms from the contact, ${f(s[2])} deg/s, face ${f(s[3])}°` : '–'),
    item('decided after the moment', `${f(j[0] - j[1])} ms`),
    item('turn rate → strength', hit ? `${f(j[7])} deg/s → ${f(j[9], 2)} (${C.hit_min_dps}…${C.racket_fast_dps})` : f(j[7])),
    item('face → face term', `${f(j[8], 1)}° → ${f(j[11], 1)}° (×${C.face_gain}, capped ±${C.face_max_deg})`),
    item('timing term', `${f(j[12], 1)}°`),
    item('shot angle → lands at x', `${f(j[10], 1)}° right → ${f(j[14], 2)} m (singles ±${C.half_w_singles})`),
    item('turned around', j[20] === null ? '–' : `${f(j[20] - j[2])} ms after the planned contact`),
    item('ball past the contact', `${f(j[13], 2)} m when it turned around`),
    item('drawn racket to ball', `${f(j[16], 2)} m when it turned around`),
  ].join('');
  const notes = [];
  if (hit && j[16] > 0.3) notes.push(`The racket missed the ball by ${f(j[16], 2)} m: ` + (j[13] > 0.3 ? 'the return turned around after the ball had passed the contact point.' : 'the drawn racket was not at the contact point.'));
  if (hit && Math.abs(j[8]) > 30) notes.push(`The face read ${f(j[8], 0)}°: far from square. Check the alignment and heading drift (the face chart).`);
  if (!j[4]) notes.push('Judged from a swing packet: the racket stream was down (no gyro bias, or the IMU stopped).');
  why.textContent = notes.join(' ');
}

// ---- playback
const scrub = document.getElementById('scrub'); scrub.max = NF - 1;
function show(i) {
  cur = Math.max(0, Math.min(NF - 1, i)); scrub.value = cur; drawFrame(cur);
  const r = FR[cur]; document.getElementById('clock').textContent = `${(r[0] / 1000).toFixed(3)} s · frame ${cur + 1}/${NF}`;
  charts.forEach(drawChart); showJudge();
}
function seekT(t) { playing = false; document.getElementById('play').textContent = 'Play'; show(Math.ceil(t / FMS - 1e-6)); }
function tick(now) {
  if (playing) { tPlay += (now - lastNow) * +document.getElementById('speed').value; const i = Math.floor(tPlay / FMS);
    if (i >= NF) { playing = false; document.getElementById('play').textContent = 'Play'; } else if (i !== cur) show(i); }
  lastNow = now; requestAnimationFrame(tick);
}
function toggle() { playing = !playing; tPlay = tOf(cur); document.getElementById('play').textContent = playing ? 'Pause' : 'Play'; }
document.getElementById('play').onclick = toggle;
document.getElementById('back').onclick = () => { playing = false; show(cur - 1); };
document.getElementById('fwd').onclick = () => { playing = false; show(cur + 1); };
const jump = d => { const t = tOf(cur); const c = d > 0 ? J.find(j => j[0] > t + 1) : [...J].reverse().find(j => j[0] < t - 1); if (c) seekT(c[0]); };
document.getElementById('prevj').onclick = () => jump(-1);
document.getElementById('nextj').onclick = () => jump(1);
scrub.oninput = () => { playing = false; show(+scrub.value); };
document.getElementById('win').onchange = () => charts.forEach(drawChart);
document.addEventListener('keydown', e => {
  if (e.key === ' ') { e.preventDefault(); toggle(); } else if (e.key === 'ArrowLeft') show(cur - 1);
  else if (e.key === 'ArrowRight') show(cur + 1); else if (e.key === '[') jump(-1); else if (e.key === ']') jump(1); });
window.addEventListener('resize', () => charts.forEach(drawChart));
show(J.length ? Math.ceil(J[0][0] / FMS - 1e-6) : 0);
requestAnimationFrame(t => { lastNow = t; tick(t); });
})();
</script>
</div>
</body>
</html>
"""


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    d = sys.argv[1]
    with open(os.path.join(d, "trace.json")) as f:
        trace = f.read().replace("</", "<\\/")
    with open(os.path.join(d, "frames.z"), "rb") as f:
        frames = base64.b64encode(f.read()).decode()
    out = os.path.join(d, "index.html")
    with open(out, "w") as f:
        f.write(PAGE.replace("__TRACE__", trace).replace("__FRAMES__", frames))
    print(f"emu_view: {out} ({os.path.getsize(out) / 1e6:.1f} MB)")


if __name__ == "__main__":
    main()
# ################### END AI-GENERATED CODE ###################
