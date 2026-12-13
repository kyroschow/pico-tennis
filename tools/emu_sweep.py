#!/usr/bin/env python3
"""
Summarize emulator sweeps (firmware/test/emu.c runs with aim_alt=1 per_side=1)
on one page: the return's direction and where it lands, against the swing's
timing (a run sweeping timing=) or the face at its peak (a run sweeping face=),
forehands and backhands. Each run's own page (index.html) plays the swings back.

    python3 tools/emu_sweep.py <out.html> <run_dir> [<run_dir> ...]
"""

# AI-GENERATED CODE LABELLING: this whole file was written by Claude Code
# (Anthropic, Claude Opus 5.5) on 2026-12-09.
# ################## BEGIN AI-GENERATED CODE ##################
import json
import os
import sys

PAGE = r"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>pico-tennis: return sweeps</title>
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
h1 { font-size: 17px; margin: 0 0 4px; } h2 { font-size: 14px; margin: 18px 0 4px; }
p { margin: 2px 0 8px; color: var(--text-secondary); max-width: 980px; }
.grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(440px, 1fr)); gap: 12px; }
.card { background: var(--surface-1); border: 1px solid var(--grid); border-radius: 8px; padding: 10px 12px 6px; position: relative; }
.card .title { font-weight: 600; } .legend { color: var(--text-secondary); display: flex; gap: 14px; margin: 2px 0 4px; flex-wrap: wrap; }
.legend i { display: inline-block; width: 9px; height: 9px; border-radius: 50%; margin-right: 5px; vertical-align: -1px; }
.legend i.band { border-radius: 2px; width: 14px; background: var(--band); border: 1px solid var(--rule); }
svg { width: 100%; height: 260px; display: block; } svg text { fill: var(--text-secondary); font-size: 11px; }
.tip { position: absolute; pointer-events: none; background: var(--surface-1); border: 1px solid var(--rule); border-radius: 6px;
  padding: 4px 8px; display: none; white-space: nowrap; box-shadow: 0 2px 8px rgba(0,0,0,.25); font-variant-numeric: tabular-nums; }
a { color: var(--series-1); }
table { border-collapse: collapse; font-variant-numeric: tabular-nums; margin-top: 6px; }
th, td { padding: 2px 8px; text-align: right; border-bottom: 1px solid var(--grid); } th { color: var(--text-secondary); font-weight: 500; }
details { margin-top: 10px; }
</style></head>
<body><div class="viz-root">
<h1>Return direction sweeps (emulated, racket stream)</h1>
<p>P1's remote is emulated with the real firmware code; each dot is one swing, played in a rally (P2 alternates
forehands and backhands). <b>Return angle</b> is degrees to the hitter's right of straight ahead (the game's
<code>right_deg</code>); <b>lands at x</b> is across the court from P1's view (+ right), shaded where it's out
past the singles sideline. "Straight" goes straight on from where the ball was hit, so a forehand (hit on the
right) lands right of center.</p>
<div id="runs"></div>
</div>
<script id="data" type="application/json">__DATA__</script>
<script>
const RUNS = JSON.parse(document.getElementById('data').textContent);
const css = n => getComputedStyle(document.querySelector('.viz-root')).getPropertyValue(n).trim();
const NS = 'http://www.w3.org/2000/svg';
const el = (tag, attrs, parent) => { const e = document.createElementNS(NS, tag); for (const k in attrs) e.setAttribute(k, attrs[k]); parent.appendChild(e); return e; };
const SIDE = { F: { name: 'forehand', col: '--series-1' }, B: { name: 'backhand', col: '--series-2' } };

function chart(card, pts, xKey, xLabel, yKey, yLabel, yr, band) {
  const W = 520, H = 260, L = 46, R = 10, T = 10, B = 34;
  const svg = el('svg', { viewBox: `0 0 ${W} ${H}`, preserveAspectRatio: 'none' }, card);
  const xs = pts.map(p => p[xKey]); const x0 = Math.min(...xs), x1 = Math.max(...xs), pad = (x1 - x0) * 0.06 || 10;
  const X = v => L + (v - (x0 - pad)) / ((x1 + pad) - (x0 - pad)) * (W - L - R), Y = v => T + (1 - (v - yr[0]) / (yr[1] - yr[0])) * (H - T - B);
  if (band) for (const [a, b] of [[yr[0], -band], [band, yr[1]]]) el('rect', { x: L, y: Y(b), width: W - L - R, height: Y(a) - Y(b), fill: css('--band') }, svg);
  for (let k = 0; k <= 4; k++) { const v = yr[0] + (yr[1] - yr[0]) * k / 4;
    el('line', { x1: L, x2: W - R, y1: Y(v), y2: Y(v), stroke: v === 0 ? css('--rule') : css('--grid'), 'stroke-width': 1 }, svg);
    el('text', { x: L - 6, y: Y(v) + 4, 'text-anchor': 'end' }, svg).textContent = (+v.toFixed(1)).toString(); }
  [...new Set(xs)].sort((a, b) => a - b).forEach(v => el('text', { x: X(v), y: H - B + 15, 'text-anchor': 'middle' }, svg).textContent = String(Math.round(v)));
  el('text', { x: (L + W - R) / 2, y: H - 4, 'text-anchor': 'middle' }, svg).textContent = xLabel;
  const yt = el('text', { x: 12, y: (T + H - B) / 2, 'text-anchor': 'middle', transform: `rotate(-90 12 ${(T + H - B) / 2})` }, svg); yt.textContent = yLabel;
  const tip = card.querySelector('.tip');
  for (const s of ['F', 'B']) {
    const mine = pts.filter(p => p.side === s && p.hit).sort((a, b) => a[xKey] - b[xKey]);
    // a line through the mean at each x
    const byX = {}; mine.forEach(p => (byX[p[xKey]] = byX[p[xKey]] || []).push(p[yKey]));
    const line = Object.keys(byX).map(Number).sort((a, b) => a - b).map(v => [X(v), Y(byX[v].reduce((a, b) => a + b) / byX[v].length)]);
    if (line.length > 1) el('polyline', { points: line.map(p => p.join(',')).join(' '), fill: 'none', stroke: css(SIDE[s].col), 'stroke-width': 2, 'stroke-linejoin': 'round', opacity: 0.6 }, svg);
    pts.filter(p => p.side === s).forEach(p => {
      const cx = X(p[xKey]), cy = p.hit ? Y(Math.max(yr[0], Math.min(yr[1], p[yKey]))) : Y(yr[0]) - 6;
      const c = el('circle', { cx, cy, r: 5, fill: p.hit ? css(SIDE[s].col) : 'none', stroke: p.hit ? css('--surface-1') : css(SIDE[s].col), 'stroke-width': 2 }, svg);
      const hot = el('circle', { cx, cy, r: 11, fill: 'transparent' }, svg);
      hot.addEventListener('mouseenter', e => { tip.style.display = 'block';
        tip.innerHTML = `${SIDE[s].name}, ${xLabel.toLowerCase()} ${p[xKey]}<br>${p.hit ? `face at the hit ${p.face_hit}°<br>return ${p.angle}° → lands x ${p.land} m${Math.abs(p.land) > 4.115 ? ' (out)' : ''}<br>racket to ball ${p.dist} m` : p.result + ' (no return)'}`;
        const r = card.getBoundingClientRect(), b = svg.getBoundingClientRect();
        tip.style.left = (cx / W * b.width + (b.left - r.left) + 12) + 'px'; tip.style.top = (cy / H * b.height + (b.top - r.top) - 10) + 'px'; });
      hot.addEventListener('mouseleave', () => tip.style.display = 'none');
    });
  }
}

const root = document.getElementById('runs');
RUNS.forEach(run => {
  const h = document.createElement('h2'); h.innerHTML = `${run.title} — <a href="${run.page}">play the swings back</a>`; root.appendChild(h);
  const note = document.createElement('p'); note.textContent = run.note; root.appendChild(note);
  const grid = document.createElement('div'); grid.className = 'grid'; root.appendChild(grid);
  const legend = `<div class="legend"><span><i style="background:var(--series-1)"></i>forehand</span><span><i style="background:var(--series-2)"></i>backhand</span><span><i style="border:2px solid var(--text-secondary)"></i>no return (late / early), drawn at the bottom</span>`;
  for (const [yKey, yLabel, yr, band, title] of [['angle', 'return angle (deg right)', [-25, 25], 0, 'Return angle'],
                                                  ['land', 'lands at x (m)', [-7.5, 7.5], 4.115, 'Where it lands']]) {
    const card = document.createElement('div'); card.className = 'card';
    card.innerHTML = `<div class="title">${title} vs ${run.xLabel.toLowerCase()}</div>${legend}${band ? '<span><i class="band"></i>out (past the singles sideline)</span>' : ''}</div><div class="tip"></div>`;
    grid.appendChild(card);
    chart(card, run.points, 'x', run.xLabel, yKey, yLabel, yr, band);
  }
  const d = document.createElement('details');
  d.innerHTML = `<summary>Table</summary><table><thead><tr><th>stroke</th><th>${run.xLabel}</th><th>result</th><th>face at hit °</th><th>angle °</th><th>lands x m</th><th>racket–ball m</th></tr></thead><tbody>${
    run.points.map(p => `<tr><td>${SIDE[p.side].name}</td><td>${p.x}</td><td>${p.result}</td><td>${p.face_hit ?? '–'}</td><td>${p.angle ?? '–'}</td><td>${p.land ?? '–'}</td><td>${p.dist ?? '–'}</td></tr>`).join('')}</tbody></table>`;
  root.appendChild(d);
});
</script></body></html>
"""

RES = ["no ball", "serve", "hit", "early", "late"]


def rows(t, k):
    w, v = t[k]["w"], t[k]["v"]
    return [v[i:i + w] for i in range(0, len(v), w)]


def run_points(d):
    t = json.load(open(os.path.join(d, "trace.json")))
    p = t["params"]
    by_timing = len(p["timing"]) > 1
    pts = []
    for j in rows(t, "judges"):
        s = [x for x in rows(t, "swings") if abs(x[5] - j[2]) < 1]
        if not s:
            continue
        s = s[0]
        hit = int(j[3]) == 2
        r = lambda v, n=1: None if v is None else round(v, n)
        pts.append({
            "x": round(s[1] - s[5]) if by_timing else round(s[3]),
            "side": "F" if s[4] > 0 else "B",
            "hit": hit, "result": RES[int(j[3])],
            "face_hit": r(j[8], 0), "angle": r(j[10]) if hit else None, "land": r(j[14], 2) if hit else None,
            "dist": r(j[16], 2) if hit else None,
        })
    if by_timing:
        title, xl = "Timing sweep (strings square at the swing's peak)", "Swing peak vs contact (ms)"
        note = (f"Swings peaking {min(p['timing'])} to {max(p['timing'])} ms from the planned contact, {p['peak'][0]} deg/s, "
                "face square at the peak. Early: the face has turned past square by the contact (a forehand pulls left, "
                "a backhand right); late: it hasn't turned square yet (pushed the other way).")
    else:
        title, xl = "Face sweep (swing peaking at the contact)", "Face at the swing's peak (deg right)"
        note = (f"Swings peaking at the planned contact, {p['peak'][0]} deg/s, with the strings turned {min(p['face'])} to "
                f"{max(p['face'])}° right of the net at the peak.")
    return {"title": title, "xLabel": xl, "note": note, "points": pts}


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    out = sys.argv[1]
    runs = []
    for d in sys.argv[2:]:
        r = run_points(d)
        r["page"] = os.path.relpath(os.path.join(d, "index.html"), os.path.dirname(os.path.abspath(out)))
        runs.append(r)
    with open(out, "w") as f:
        f.write(PAGE.replace("__DATA__", json.dumps(runs).replace("</", "<\\/")))
    print(f"emu_sweep: {out}")


if __name__ == "__main__":
    main()
# ################### END AI-GENERATED CODE ###################
