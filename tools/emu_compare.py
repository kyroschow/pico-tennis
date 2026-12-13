#!/usr/bin/env python3
"""
Compare return-direction mappings on one page: for each, an emulator angle
map (a wide timing sweep, frames=0) and a playback rally with the same
"human" timings (firmware/test/emu.c; see firmware/README.md, "Emulator").

    python3 tools/emu_compare.py <out.html> "<label>|<map_dir>|<play_dir>" ...  (up to 3)
"""

# AI-GENERATED CODE LABELLING: this whole file was written by Claude Code
# (Anthropic, Claude Opus 5.5) on 2026-12-09.
# ################## BEGIN AI-GENERATED CODE ##################
import json
import math
import os
import sys

HALF_W = 4.115

PAGE = r"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>pico-tennis: return mappings compared</title>
<style>
.viz-root { color-scheme: light; --surface-0:#f6f6f6; --surface-1:#ffffff; --grid:#e6e6e6; --rule:#c9c9c9;
  --text-primary:#191919; --text-secondary:#666666; --series-1:#257de0; --series-2:#f47230; --series-3:#00b894; --band:rgba(236,70,71,0.08); }
@media (prefers-color-scheme: dark) { :root:where(:not([data-theme="light"])) .viz-root { color-scheme: dark;
  --surface-0:#111111; --surface-1:#191919; --grid:#2a2a2a; --rule:#444444; --text-primary:#efefef; --text-secondary:#9c9c9c;
  --series-1:#338ced; --series-2:#e76624; --series-3:#00a888; --band:rgba(235,98,99,0.12); } }
:root[data-theme="dark"] .viz-root { color-scheme: dark; --surface-0:#111111; --surface-1:#191919; --grid:#2a2a2a; --rule:#444444;
  --text-primary:#efefef; --text-secondary:#9c9c9c; --series-1:#338ced; --series-2:#e76624; --series-3:#00a888; --band:rgba(235,98,99,0.12); }
body { margin: 0; }
.viz-root { background: var(--surface-0); color: var(--text-primary); font: 13px/1.45 -apple-system, system-ui, sans-serif; padding: 14px 18px; min-height: 100vh; box-sizing: border-box; }
h1 { font-size: 17px; margin: 0 0 4px; } h2 { font-size: 14px; margin: 16px 0 6px; } p { margin: 2px 0 10px; color: var(--text-secondary); max-width: 1050px; }
.grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(430px, 1fr)); gap: 12px; }
.card { background: var(--surface-1); border: 1px solid var(--grid); border-radius: 8px; padding: 10px 12px 6px; position: relative; }
.card .title { font-weight: 600; } .legend { color: var(--text-secondary); display: flex; gap: 14px; margin: 2px 0 4px; flex-wrap: wrap; }
.legend i { display: inline-block; width: 14px; height: 3px; border-radius: 2px; margin-right: 5px; vertical-align: 3px; }
.legend i.band { height: 9px; vertical-align: -1px; background: var(--band); border: 1px solid var(--rule); }
svg { width: 100%; height: 260px; display: block; } svg text { fill: var(--text-secondary); font-size: 11px; }
.tip { position: absolute; pointer-events: none; background: var(--surface-1); border: 1px solid var(--rule); border-radius: 6px;
  padding: 4px 8px; display: none; white-space: nowrap; box-shadow: 0 2px 8px rgba(0,0,0,.25); font-variant-numeric: tabular-nums; }
table { border-collapse: collapse; font-variant-numeric: tabular-nums; background: var(--surface-1); }
th, td { padding: 4px 12px; text-align: right; border-bottom: 1px solid var(--grid); } th { color: var(--text-secondary); font-weight: 500; }
td:first-child, th:first-child { text-align: left; } a { color: var(--series-1); }
.sw { display: inline-block; width: 10px; height: 10px; border-radius: 2px; margin-right: 6px; vertical-align: -1px; }
</style></head>
<body><div class="viz-root">
<h1>Return-direction mappings compared (emulated, racket stream)</h1>
<p>Each mapping turns the strings' angle at contact into the return's direction. The curves come from swings every
5 ms from 120 ms early to 120 ms late (strings square at each swing's peak, 1100 deg/s). The rallies play the same 40
"human" swings (timing drawn from a bell curve 10 ms early ± 35 ms) with each mapping; P2 alternates forehands and
backhands. Angles are degrees to the hitter's right; "lands" is across the court from P1's view.</p>
<div class="grid" id="charts"></div>
<h2>Numbers</h2>
<table id="tbl"></table>
</div>
<script id="data" type="application/json">__DATA__</script>
<script>
const D = JSON.parse(document.getElementById('data').textContent);
const css = n => getComputedStyle(document.querySelector('.viz-root')).getPropertyValue(n).trim();
const NS = 'http://www.w3.org/2000/svg', COL = ['--series-1', '--series-2', '--series-3'];
const el = (t, a, p) => { const e = document.createElementNS(NS, t); for (const k in a) e.setAttribute(k, a[k]); p.appendChild(e); return e; };
function chart(title, side, key, yr, yl, band) {
  const card = document.createElement('div'); card.className = 'card';
  card.innerHTML = `<div class="title">${title}</div><div class="legend">${D.map((c, i) => `<span><i style="background:var(${COL[i]})"></i>${c.label}</span>`).join('')}${band ? '<span><i class="band"></i>out</span>' : ''}</div><div class="tip"></div>`;
  document.getElementById('charts').appendChild(card);
  const tip = card.querySelector('.tip');
  const W = 520, H = 260, L = 46, R = 10, T = 10, B = 34, xr = [-120, 120];
  const svg = el('svg', { viewBox: `0 0 ${W} ${H}`, preserveAspectRatio: 'none' }, card);
  const X = v => L + (v - xr[0]) / (xr[1] - xr[0]) * (W - L - R), Y = v => T + (1 - (v - yr[0]) / (yr[1] - yr[0])) * (H - T - B);
  if (band) for (const [a, b] of [[yr[0], -band], [band, yr[1]]]) el('rect', { x: L, y: Y(b), width: W - L - R, height: Y(a) - Y(b), fill: css('--band') }, svg);
  for (let k = 0; k <= 4; k++) { const v = yr[0] + (yr[1] - yr[0]) * k / 4;
    el('line', { x1: L, x2: W - R, y1: Y(v), y2: Y(v), stroke: Math.abs(v) < 1e-9 ? css('--rule') : css('--grid') }, svg);
    el('text', { x: L - 6, y: Y(v) + 4, 'text-anchor': 'end' }, svg).textContent = String(+v.toFixed(1)); }
  for (let v = -120; v <= 120; v += 40) el('text', { x: X(v), y: H - B + 15, 'text-anchor': 'middle' }, svg).textContent = String(v);
  el('text', { x: (L + W - R) / 2, y: H - 4, 'text-anchor': 'middle' }, svg).textContent = 'swing peak vs contact (ms, + late)';
  el('text', { x: 12, y: (T + H - B) / 2, 'text-anchor': 'middle', transform: `rotate(-90 12 ${(T + H - B) / 2})` }, svg).textContent = yl;
  D.forEach((c, i) => {
    const pts = c.curve[side].filter(p => p[key] !== null);
    el('polyline', { points: pts.map(p => `${X(p.t)},${Y(Math.max(yr[0], Math.min(yr[1], p[key])))}`).join(' '), fill: 'none', stroke: css(COL[i]), 'stroke-width': 2, 'stroke-linejoin': 'round' }, svg);
  });
  const hover = el('rect', { x: L, y: T, width: W - L - R, height: H - T - B, fill: 'transparent' }, svg);
  const cross = el('line', { y1: T, y2: H - B, stroke: css('--text-secondary'), 'stroke-width': 1, visibility: 'hidden' }, svg);
  hover.addEventListener('mousemove', e => {
    const b = svg.getBoundingClientRect(), x = (e.clientX - b.left) / b.width * W, t = Math.round(((x - L) / (W - L - R) * 240 - 120) / 5) * 5;
    cross.setAttribute('x1', X(t)); cross.setAttribute('x2', X(t)); cross.setAttribute('visibility', 'visible');
    tip.innerHTML = `${t > 0 ? '+' : ''}${t} ms<br>` + D.map(c => { const p = c.curve[side].find(q => q.t === t);
      return `${c.label}: ${p && p[key] !== null ? p[key].toFixed(key === 'land' ? 2 : 1) : '–'}`; }).join('<br>');
    const r = card.getBoundingClientRect(); tip.style.display = 'block';
    tip.style.left = (e.clientX - r.left + 14) + 'px'; tip.style.top = (e.clientY - r.top - 10) + 'px'; });
  hover.addEventListener('mouseleave', () => { tip.style.display = 'none'; cross.setAttribute('visibility', 'hidden'); });
}
chart('Forehand: return angle', 'F', 'angle', [-24, 24], 'return angle (deg right)');
chart('Backhand: return angle', 'B', 'angle', [-24, 24], 'return angle (deg right)');
chart('Forehand: where it lands', 'F', 'land', [-7.5, 7.5], 'lands at x (m)', 4.115);
chart('Backhand: where it lands', 'B', 'land', [-7.5, 7.5], 'lands at x (m)', 4.115);
const f = (v, d = 0) => v == null || Number.isNaN(v) ? '–' : v.toFixed(d);
const rowsT = [
  ['Timing per 2°, near straight (±6°)', c => `${f(c.m.center, 1)} ms`],
  ['Timing per 2°, toward the ends (10–16°)', c => `${f(c.m.ends, 1)} ms`],
  ['Angles reached', c => `${f(c.m.min)}° to +${f(c.m.max)}°`],
  ['Lands in, for the human timing spread', c => `${f(100 * c.m.p_in)}%`],
  ['Rally: returns that land in', c => `${c.p.in} of ${c.p.hits} (${f(100 * c.p.in / c.p.hits)}%)`],
  ['Rally: swings in 120 s', c => String(c.p.swings)],
  ['Ball direction vs drawn strings', c => `${f(c.p.vis_mean, 1)}° (max ${f(c.p.vis_max, 1)}°)`],
  ['Ball direction vs real strings', c => `${f(c.p.mismatch, 1)}°`],
  ['Drawn racket to ball at contact', c => `${f(100 * c.p.dist_mean)} cm (max ${f(100 * c.p.dist_max)} cm)`],
  ['Watch the rally', c => `<a href="${c.page}">playback</a>`],
];
const tbl = document.getElementById('tbl');
tbl.innerHTML = `<thead><tr><th></th>${D.map((c, i) => `<th><span class="sw" style="background:var(${COL[i]})"></span>${c.label}</th>`).join('')}</tr></thead><tbody>${
  rowsT.map(([name, fn]) => `<tr><td>${name}</td>${D.map(c => `<td>${fn(c)}</td>`).join('')}</tr>`).join('')}</tbody>`;
</script></body></html>
"""


def rows(t, k):
    w, v = t[k]["w"], t[k]["v"]
    return [v[i:i + w] for i in range(0, len(v), w)]


def by_side(d):
    t = json.load(open(os.path.join(d, "trace.json")))
    sw, out = rows(t, "swings"), {"F": {}, "B": {}}
    for j in rows(t, "judges"):
        s = [x for x in sw if abs(x[5] - j[2]) < 1]
        if s:
            out["F" if s[0][4] > 0 else "B"].setdefault(round(s[0][1] - s[0][5]), []).append(j)
    return out


def map_metrics(d):
    data, curve, m = by_side(d), {}, {}
    for side in "FB":
        pts, pin, cv = [], {}, []
        for off, js in sorted(data[side].items()):
            hs = [j for j in js if int(j[3]) == 2]
            pin[off] = sum(1 for j in hs if abs(j[14]) <= HALF_W) / len(js)
            a = sum(j[10] for j in hs) / len(hs) if hs else None
            l = sum(j[14] for j in hs) / len(hs) if hs else None
            cv.append({"t": off, "angle": a, "land": l})
            if a is not None:
                pts.append((off, a))
        curve[side] = cv
        sgn, mono, best = (1 if side == "F" else -1), [], None
        for k, a in pts:
            best = sgn * a if best is None else max(best, sgn * a)
            mono.append((k, best))

        def t_at(g):
            for (k0, a0), (k1, a1) in zip(mono, mono[1:]):
                if a0 <= g <= a1 and a1 > a0:
                    return k0 + (g - a0) / (a1 - a0) * (k1 - k0)

        def width(lo, hi):
            ws = []
            for a in range(lo, hi, 2):
                for b0, b1 in [(a, a + 2), (-a - 2, -a)]:
                    x, y = sorted([sgn * b0, sgn * b1])
                    ta, tb = t_at(x), t_at(y)
                    if ta is not None and tb is not None:
                        ws.append(abs(tb - ta))
            return sum(ws) / len(ws) if ws else None

        w = {o: math.exp(-((o + 10) / 35) ** 2 / 2) for o in pin}
        m[side] = {"center": width(0, 6), "ends": width(10, 16), "min": min(a for _, a in pts),
                   "max": max(a for _, a in pts), "p_in": sum(w[o] * pin[o] for o in pin) / sum(w.values())}
    avg = lambda k: sum(m[s][k] for s in "FB" if m[s][k] is not None) / 2
    return curve, {"center": avg("center"), "ends": avg("ends"), "min": min(m["F"]["min"], m["B"]["min"]),
                   "max": max(m["F"]["max"], m["B"]["max"]), "p_in": avg("p_in")}


def play_metrics(d):
    t = json.load(open(os.path.join(d, "trace.json")))
    js = rows(t, "judges")
    hits = [j for j in js if int(j[3]) == 2]
    vis = [abs(j[22] - j[21]) for j in hits if len(j) > 22 and j[21] is not None]
    mism = [abs(j[10] - j[8]) for j in hits if j[8] is not None]
    dist = [j[16] for j in hits if j[16] is not None]
    return {"swings": len(js), "hits": len(hits), "in": sum(1 for j in hits if abs(j[14]) <= HALF_W),
            "vis_mean": sum(vis) / len(vis) if vis else None, "vis_max": max(vis) if vis else None,
            "mismatch": sum(mism) / len(mism), "dist_mean": sum(dist) / len(dist), "dist_max": max(dist)}


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    out, base, data = sys.argv[1], os.path.dirname(os.path.abspath(sys.argv[1])), []
    for spec in sys.argv[2:]:
        label, mdir, pdir = spec.split("|")
        curve, m = map_metrics(mdir)
        data.append({"label": label, "curve": curve, "m": m, "p": play_metrics(pdir),
                     "page": os.path.relpath(os.path.join(pdir, "index.html"), base)})
    with open(out, "w") as f:
        f.write(PAGE.replace("__DATA__", json.dumps(data)))
    print(f"emu_compare: {out}")


if __name__ == "__main__":
    main()
# ################### END AI-GENERATED CODE ###################
