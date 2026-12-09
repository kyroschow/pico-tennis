#!/usr/bin/env python3
"""
One page for "can P1 hit every return angle, and what timing does each need":
from an emulator angle map (a fine timing sweep, frames=0) and two playback
runs aiming for target angles (forehands, backhands; firmware/test/emu.c).

    python3 tools/emu_angles.py <out.html> <map_dir> <forehand_dir> <backhand_dir>

The target runs' timing lists must be the map's inversion, in target order
from -18 to +18 degrees by 2 (as the page assumes).
"""

# AI-GENERATED CODE LABELLING: this whole file was written by Claude Code
# (Anthropic, Claude Opus 5.5) on 2026-12-09.
# ################## BEGIN AI-GENERATED CODE ##################
import json
import os
import sys

TARGETS = list(range(-18, 19, 2))

PAGE = r"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>pico-tennis: every return angle</title>
<style>
.viz-root { color-scheme: light; --surface-0:#f6f6f6; --surface-1:#ffffff; --grid:#e6e6e6; --rule:#c9c9c9;
  --text-primary:#191919; --text-secondary:#666666; --series-1:#257de0; --series-2:#f47230; --band:rgba(236,70,71,0.08); }
@media (prefers-color-scheme: dark) { :root:where(:not([data-theme="light"])) .viz-root { color-scheme: dark;
  --surface-0:#111111; --surface-1:#191919; --grid:#2a2a2a; --rule:#444444; --text-primary:#efefef; --text-secondary:#9c9c9c;
  --series-1:#338ced; --series-2:#e76624; --band:rgba(235,98,99,0.12); } }
:root[data-theme="dark"] .viz-root { color-scheme: dark; --surface-0:#111111; --surface-1:#191919; --grid:#2a2a2a;
  --rule:#444444; --text-primary:#efefef; --text-secondary:#9c9c9c; --series-1:#338ced; --series-2:#e76624; --band:rgba(235,98,99,0.12); }
body { margin: 0; }
.viz-root { background: var(--surface-0); color: var(--text-primary); font: 13px/1.45 -apple-system, system-ui, sans-serif; padding: 14px 18px; min-height: 100vh; box-sizing: border-box; }
h1 { font-size: 17px; margin: 0 0 4px; } p { margin: 2px 0 10px; color: var(--text-secondary); max-width: 1000px; }
.grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(420px, 1fr)); gap: 12px; }
.card { background: var(--surface-1); border: 1px solid var(--grid); border-radius: 8px; padding: 10px 12px 6px; position: relative; }
.card .title { font-weight: 600; } .legend { color: var(--text-secondary); display: flex; gap: 14px; margin: 2px 0 4px; flex-wrap: wrap; }
.legend i { display: inline-block; width: 9px; height: 9px; border-radius: 50%; margin-right: 5px; vertical-align: -1px; }
.legend i.line { border-radius: 2px; width: 14px; height: 2px; vertical-align: 3px; background: var(--text-secondary); }
.legend i.band { border-radius: 2px; width: 14px; background: var(--band); border: 1px solid var(--rule); }
svg { width: 100%; height: 270px; display: block; } svg text { fill: var(--text-secondary); font-size: 11px; }
.tip { position: absolute; pointer-events: none; background: var(--surface-1); border: 1px solid var(--rule); border-radius: 6px;
  padding: 4px 8px; display: none; white-space: nowrap; box-shadow: 0 2px 8px rgba(0,0,0,.25); font-variant-numeric: tabular-nums; }
a { color: var(--series-1); }
table { border-collapse: collapse; font-variant-numeric: tabular-nums; margin-top: 12px; background: var(--surface-1); border-radius: 8px; }
th, td { padding: 3px 10px; text-align: right; border-bottom: 1px solid var(--grid); } th { color: var(--text-secondary); font-weight: 500; }
td.out { color: var(--text-secondary); }
</style></head>
<body><div class="viz-root">
<h1>Every return angle from −18° to +18°, and the timing each needs (emulated, racket stream)</h1>
<p>A fine timing sweep (swings every 5 ms from 120 ms early to 120 ms late, strings square at the swing's peak)
maps timing to return angle for each stroke; inverting it gives the timing for each target angle. Two rallies then
play those swings, one with every ball to P1's forehand and one to the backhand: <a href="__FH__">watch the forehands</a>,
<a href="__BH__">watch the backhands</a>. Angles are degrees to the hitter's right of straight ahead.</p>
<div class="grid">
  <div class="card" id="c1"><div class="title">Timing each angle needs</div>
    <div class="legend"><span><i style="background:var(--series-1)"></i>forehand</span><span><i style="background:var(--series-2)"></i>backhand</span></div><div class="tip"></div></div>
  <div class="card" id="c2"><div class="title">Angle hit vs angle aimed for</div>
    <div class="legend"><span><i style="background:var(--series-1)"></i>forehand</span><span><i style="background:var(--series-2)"></i>backhand</span><span><i class="line"></i>exactly on target</span></div><div class="tip"></div></div>
  <div class="card" id="c3"><div class="title">Where each lands</div>
    <div class="legend"><span><i style="background:var(--series-1)"></i>forehand</span><span><i style="background:var(--series-2)"></i>backhand</span><span><i class="band"></i>out (past the singles sideline)</span></div><div class="tip"></div></div>
</div>
<table id="tbl"><thead><tr><th>aim</th><th>forehand timing</th><th>forehand hit</th><th>forehand lands</th><th>backhand timing</th><th>backhand hit</th><th>backhand lands</th></tr></thead><tbody></tbody></table>
</div>
<script id="data" type="application/json">__DATA__</script>
<script>
const D = JSON.parse(document.getElementById('data').textContent);
const css = n => getComputedStyle(document.querySelector('.viz-root')).getPropertyValue(n).trim();
const NS = 'http://www.w3.org/2000/svg';
const el = (t, a, p) => { const e = document.createElementNS(NS, t); for (const k in a) e.setAttribute(k, a[k]); p.appendChild(e); return e; };
const COL = { F: '--series-1', B: '--series-2' }, NAME = { F: 'forehand', B: 'backhand' };
function chart(id, xr, yr, xl, yl, series, opts = {}) {
  const card = document.getElementById(id), tip = card.querySelector('.tip');
  const W = 500, H = 270, L = 46, R = 10, T = 10, B = 34;
  const svg = el('svg', { viewBox: `0 0 ${W} ${H}`, preserveAspectRatio: 'none' }, card);
  const X = v => L + (v - xr[0]) / (xr[1] - xr[0]) * (W - L - R), Y = v => T + (1 - (v - yr[0]) / (yr[1] - yr[0])) * (H - T - B);
  if (opts.band) for (const [a, b] of [[yr[0], -opts.band], [opts.band, yr[1]]]) el('rect', { x: L, y: Y(b), width: W - L - R, height: Y(a) - Y(b), fill: css('--band') }, svg);
  for (let k = 0; k <= 4; k++) { const v = yr[0] + (yr[1] - yr[0]) * k / 4;
    el('line', { x1: L, x2: W - R, y1: Y(v), y2: Y(v), stroke: Math.abs(v) < 1e-9 ? css('--rule') : css('--grid') }, svg);
    el('text', { x: L - 6, y: Y(v) + 4, 'text-anchor': 'end' }, svg).textContent = String(+v.toFixed(1)); }
  for (let v = xr[0]; v <= xr[1]; v += 4) el('text', { x: X(v), y: H - B + 15, 'text-anchor': 'middle' }, svg).textContent = String(v);
  el('text', { x: (L + W - R) / 2, y: H - 4, 'text-anchor': 'middle' }, svg).textContent = xl;
  el('text', { x: 12, y: (T + H - B) / 2, 'text-anchor': 'middle', transform: `rotate(-90 12 ${(T + H - B) / 2})` }, svg).textContent = yl;
  if (opts.diag) el('line', { x1: X(xr[0]), y1: Y(xr[0]), x2: X(xr[1]), y2: Y(xr[1]), stroke: css('--text-secondary'), 'stroke-dasharray': '5 4' }, svg);
  for (const s of series) {
    if (s.line) el('polyline', { points: s.pts.map(p => `${X(p.x)},${Y(p.y)}`).join(' '), fill: 'none', stroke: css(COL[s.side]), 'stroke-width': 2, opacity: 0.6 }, svg);
    s.pts.forEach(p => {
      const cx = X(p.x), cy = Y(Math.max(yr[0], Math.min(yr[1], p.y)));
      el('circle', { cx, cy, r: 5, fill: css(COL[s.side]), stroke: css('--surface-1'), 'stroke-width': 2 }, svg);
      const hot = el('circle', { cx, cy, r: 11, fill: 'transparent' }, svg);
      hot.addEventListener('mouseenter', () => { tip.style.display = 'block'; tip.innerHTML = `${NAME[s.side]}<br>${p.tip}`;
        const r = card.getBoundingClientRect(), b = svg.getBoundingClientRect();
        tip.style.left = (cx / W * b.width + (b.left - r.left) + 12) + 'px'; tip.style.top = (cy / H * b.height + (b.top - r.top) - 10) + 'px'; });
      hot.addEventListener('mouseleave', () => tip.style.display = 'none');
    });
  }
}
const f1 = v => v == null ? '–' : (v > 0 ? '+' : '') + v.toFixed(1);
chart('c1', [-20, 20], [-120, 120], 'angle aimed for (deg right)', 'swing peak vs contact (ms)', ['F', 'B'].map(side => ({ side, line: true,
  pts: D.targets.map((t, i) => ({ x: t, y: D.timing[side][i], tip: `aim ${f1(t)}°: peak ${f1(D.timing[side][i])} ms ${D.timing[side][i] < 0 ? '(early)' : '(late)'}` })) })));
chart('c2', [-20, 20], [-24, 24], 'angle aimed for (deg right)', 'angle hit (deg right)', ['F', 'B'].map(side => ({ side,
  pts: D.hits[side].map(h => ({ x: h.target, y: h.angle, tip: `aim ${f1(h.target)}° → hit ${f1(h.angle)}°<br>peak ${f1(h.timing)} ms, face at hit ${f1(h.face)}°` })) })), { diag: true });
chart('c3', [-20, 20], [-7.5, 7.5], 'angle aimed for (deg right)', 'lands at x (m)', ['F', 'B'].map(side => ({ side,
  pts: D.hits[side].map(h => ({ x: h.target, y: h.land, tip: `aim ${f1(h.target)}° → lands x ${h.land.toFixed(2)} m${Math.abs(h.land) > 4.115 ? ' (out)' : ''}` })) })), { band: 4.115 });
const tb = document.querySelector('#tbl tbody');
D.targets.forEach((t, i) => {
  const cell = side => { const h = D.hits[side].filter(x => x.target === t); if (!h.length) return '<td>–</td><td>–</td>';
    const a = h.map(x => x.angle), l = h.map(x => x.land), m = v => v.reduce((p, q) => p + q) / v.length;
    const out = l.some(v => Math.abs(v) > 4.115);
    return `<td>${a.map(f1).join(', ')}°</td><td class="${out ? 'out' : ''}">${l.map(v => v.toFixed(1)).join(', ')} m${out ? ' (out)' : ''}</td>`; };
  tb.insertAdjacentHTML('beforeend', `<tr><td>${f1(t)}°</td><td>${f1(D.timing.F[i])} ms</td>${cell('F')}<td>${f1(D.timing.B[i])} ms</td>${cell('B')}</tr>`);
});
</script></body></html>
"""


def rows(t, k):
    w, v = t[k]["w"], t[k]["v"]
    return [v[i:i + w] for i in range(0, len(v), w)]


def hits(d, side):
    t = json.load(open(os.path.join(d, "trace.json")))
    tl = t["params"]["timing"]
    out = []
    for j in rows(t, "judges"):
        s = [x for x in rows(t, "swings") if abs(x[5] - j[2]) < 1]
        if not s or int(j[3]) != 2 or ("F" if s[0][4] > 0 else "B") != side:
            continue
        off = s[0][1] - s[0][5]
        k = min(range(len(tl)), key=lambda i: abs(tl[i] - off))
        out.append({"target": TARGETS[k], "timing": round(off, 1), "angle": round(j[10], 1), "land": round(j[14], 2),
                    "face": round(j[8], 1)})
    return out, tl


def main():
    if len(sys.argv) != 5:
        raise SystemExit(__doc__)
    out, _, fdir, bdir = sys.argv[1:]
    fh, ft = hits(fdir, "F")
    bh, bt = hits(bdir, "B")
    data = {"targets": TARGETS, "timing": {"F": ft, "B": bt}, "hits": {"F": fh, "B": bh}}
    base = os.path.dirname(os.path.abspath(out))
    page = PAGE.replace("__DATA__", json.dumps(data))
    page = page.replace("__FH__", os.path.relpath(os.path.join(fdir, "index.html"), base))
    page = page.replace("__BH__", os.path.relpath(os.path.join(bdir, "index.html"), base))
    with open(out, "w") as f:
        f.write(page)
    print(f"emu_angles: {out}")


if __name__ == "__main__":
    main()
# ################### END AI-GENERATED CODE ###################
