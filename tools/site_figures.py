#!/usr/bin/env python3
"""
The figures for the report and slides (site/report/img/), from emulator runs
in build/emu (firmware/test/emu.c; regenerate those first, firmware/README.md):

    python3 tools/site_figures.py

Charts are SVG with their own light and dark colours; screens are PNG frames
drawn by the console's real render.c, from an emulator run's frames.z.
"""

# AI-GENERATED CODE LABELLING: this whole file was written by Claude Code
# (Anthropic, Claude Opus 5.5) on 2026-12-09.
# ################## BEGIN AI-GENERATED CODE ##################
import math
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from emu_common import load, rows, judged_swings, is_hit  # noqa: E402
from emu_compare import map_metrics, play_metrics  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EMU = os.path.join(ROOT, "build", "emu")
OUT = os.path.join(ROOT, "site", "report", "img")

# Validated palette (light / dark), text and surfaces
STYLE = """<style>
.bg{fill:#ffffff}.grid{stroke:#e6e6e6}.axis{stroke:#c9c9c9}.t1{fill:#191919}.t2{fill:#666666}
.s1{stroke:#257de0}.s2{stroke:#f47230}.s3{stroke:#00b894}.f1{fill:#257de0}.f2{fill:#f47230}.f3{fill:#00b894}
.band{fill:rgba(37,125,224,0.10)}.warn{fill:rgba(236,70,71,0.08)}.ring{stroke:#ffffff}
.box{fill:#f6f6f6;stroke:#c9c9c9}
@media (prefers-color-scheme: dark){.bg{fill:#191919}.grid{stroke:#2a2a2a}.axis{stroke:#444444}.t1{fill:#efefef}
.t2{fill:#9c9c9c}.s1{stroke:#338ced}.s2{stroke:#e76624}.s3{stroke:#00a888}.f1{fill:#338ced}.f2{fill:#e76624}
.f3{fill:#00a888}.band{fill:rgba(51,140,237,0.16)}.warn{fill:rgba(235,98,99,0.12)}.ring{stroke:#191919}
.box{fill:#111111;stroke:#444444}}
text{font-family:-apple-system,system-ui,'Segoe UI',sans-serif;font-size:13px}
.small{font-size:11px}.big{font-size:15px;font-weight:600}
</style>"""


def esc(s):
    return str(s).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


class Chart:
    """A plain SVG chart: one y axis, recessive grid, thin marks"""

    def __init__(self, w, h, xr, yr, left=56, right=110, top=18, bottom=44):
        self.w, self.h, self.xr, self.yr = w, h, xr, yr
        self.L, self.R, self.T, self.B = left, w - right, top, h - bottom
        self.parts = [f'<rect class="bg" width="{w}" height="{h}" rx="8"/>']

    def X(self, x):
        return self.L + (x - self.xr[0]) / (self.xr[1] - self.xr[0]) * (self.R - self.L)

    def Y(self, y):
        return self.B - (y - self.yr[0]) / (self.yr[1] - self.yr[0]) * (self.B - self.T)

    def add(self, s):
        self.parts.append(s)

    def axes(self, xticks, yticks, xlabel, ylabel, xfmt=str, yfmt=str):
        for v in yticks:
            y = self.Y(v)
            self.add(f'<line class="grid" x1="{self.L}" x2="{self.R}" y1="{y:.1f}" y2="{y:.1f}"/>')
            self.add(f'<text class="t2 small" x="{self.L - 6}" y="{y + 4:.1f}" text-anchor="end">{esc(yfmt(v))}</text>')
        for v in xticks:
            x = self.X(v)
            self.add(f'<text class="t2 small" x="{x:.1f}" y="{self.B + 16}" text-anchor="middle">{esc(xfmt(v))}</text>')
        self.add(f'<line class="axis" x1="{self.L}" x2="{self.R}" y1="{self.B}" y2="{self.B}"/>')
        self.add(f'<text class="t2" x="{(self.L + self.R) / 2:.1f}" y="{self.h - 8}" text-anchor="middle">{esc(xlabel)}</text>')
        self.add(f'<text class="t2" x="14" y="{(self.T + self.B) / 2:.1f}" text-anchor="middle" '
                 f'transform="rotate(-90 14 {(self.T + self.B) / 2:.1f})">{esc(ylabel)}</text>')

    def line(self, pts, cls, label=None, width=2):
        pts = [(x, y) for x, y in pts if y is not None]
        d = " ".join(f"{'M' if i == 0 else 'L'}{self.X(x):.1f},{self.Y(y):.1f}" for i, (x, y) in enumerate(pts))
        self.add(f'<path d="{d}" fill="none" class="{cls}" stroke-width="{width}" stroke-linejoin="round"/>')
        if label:
            x, y = pts[-1]
            self.add(f'<text class="t1" x="{self.X(x) + 8:.1f}" y="{self.Y(y) + 4:.1f}">{esc(label)}</text>')

    def dot(self, x, y, cls, r=4, title=None, hollow=False):
        fill = 'fill="none"' if hollow else ""
        stroke = cls.replace("f", "s") if hollow else "ring"
        t = f"<title>{esc(title)}</title>" if title else ""
        self.add(f'<circle cx="{self.X(x):.1f}" cy="{self.Y(y):.1f}" r="{r}" class="{cls} {stroke}" {fill} '
                 f'stroke-width="2">{t}</circle>')

    def legend(self, items, x=None, y=None):
        x = self.L + 8 if x is None else x
        y = self.T + 12 if y is None else y
        for i, (cls, name) in enumerate(items):
            self.add(f'<line class="{cls}" x1="{x}" x2="{x + 16}" y1="{y + i * 18}" y2="{y + i * 18}" stroke-width="3"/>')
            self.add(f'<text class="t1 small" x="{x + 22}" y="{y + i * 18 + 4}">{esc(name)}</text>')

    def save(self, name, title):
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {self.w} {self.h}" role="img" '
               f'aria-label="{esc(title)}"><title>{esc(title)}</title>{STYLE}' + "".join(self.parts) + "</svg>")
        with open(os.path.join(OUT, name), "w") as f:
            f.write(svg)
        print("site_figures:", name)


MAPPINGS = [  # label, map run, rally run, gain, cap, curve k, series
    ("Old: 0.5 × face, cap 40°", "angle_map_g05", "play_current", 0.5, 40, 1.0, "1"),
    ("Linear: 0.24 × face, cap 75°", "angle_map_g024", "play_linear", 0.24, 75, 1.0, "2"),
    ("S-curve (chosen)", "angle_map_default", "play_default", 0.24, 75, 0.35, "3"),
]


def face_term(face, gain, cap, k):
    u = max(-cap, min(cap, face)) / cap
    return gain * cap * (k * u + (1 - k) * u ** 3)


def fig_face_mapping():
    c = Chart(640, 340, (-90, 90), (-24, 24), right=24)
    c.axes(range(-90, 91, 30), range(-20, 21, 10), "Strings' face at the hit (deg right of the net)",
           "Return angle (deg)", yfmt=lambda v: f"{v:+d}" if v else "0")
    for label, _, _, g, cap, k, s in MAPPINGS:
        c.line([(f, face_term(f, g, cap, k)) for f in range(-90, 91)], f"s{s}")   # ends meet: the legend names them
    c.legend([(f"s{m[6]}", m[0]) for m in MAPPINGS])
    c.save("face_mapping.svg", "Return angle from the strings' face, three mappings")


def fig_timing_angle():
    c = Chart(640, 340, (-120, 120), (-24, 24))
    c.add(f'<rect class="band" x="{c.X(-35 - 10):.1f}" y="{c.T}" width="{c.X(35 - 10) - c.X(-35 - 10):.1f}" '
          f'height="{c.B - c.T}"/>')
    c.add(f'<text class="t2 small" x="{c.X(-10):.1f}" y="{c.T + 12}" text-anchor="middle">most human swings</text>')
    c.axes(range(-120, 121, 40), range(-20, 21, 10), "Swing peak vs the planned contact (ms; + late)",
           "Return angle, forehand (deg)", xfmt=lambda v: f"{v:+d}" if v else "0",
           yfmt=lambda v: f"{v:+d}" if v else "0")
    for label, mdir, _, _, _, _, s in MAPPINGS:
        curve, _ = map_metrics(os.path.join(EMU, mdir))
        c.line([(p["t"], p["angle"]) for p in curve["F"]], f"s{s}", label.split(":")[0].split(" (")[0])
    c.legend([(f"s{m[6]}", m[0]) for m in MAPPINGS], x=c.R - 200, y=c.B - 52)
    c.save("timing_angle.svg", "Return angle against swing timing, emulated forehands")


def fig_percent_in():
    vals = []
    for label, mdir, pdir, *_ , s in MAPPINGS:
        _, m = map_metrics(os.path.join(EMU, mdir))
        p = play_metrics(os.path.join(EMU, pdir))
        vals.append((label, s, m["p_in"] * 100, p))
    w, h, L, R = 640, 200, 190, 560
    parts = [f'<rect class="bg" width="{w}" height="{h}" rx="8"/>']
    for i, (label, s, pin, p) in enumerate(vals):
        y = 24 + i * 52
        bw = (R - L) * pin / 100
        parts.append(f'<text class="t1" x="{L - 10}" y="{y + 15}" text-anchor="end">{esc(label)}</text>')
        parts.append(f'<rect class="f{s}" x="{L}" y="{y}" width="{bw:.1f}" height="22" rx="4"/>')
        parts.append(f'<text class="t1 big" x="{L + bw + 8:.1f}" y="{y + 17}">{pin:.0f}%</text>')
        parts.append(f'<text class="t2 small" x="{L}" y="{y + 38}">rally: {p["in"]} of {p["hits"]} returns in</text>')
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" role="img" aria-label="Returns landing in">'
           f'<title>Returns landing in, for human-like timing</title>{STYLE}' + "".join(parts) + "</svg>")
    open(os.path.join(OUT, "percent_in.svg"), "w").write(svg)
    print("site_figures: percent_in.svg")


def fig_judge_timeline():
    t = load(os.path.join(EMU, "play_default"))
    j = [j for j in rows(t, "judges") if is_hit(j)][5]
    pts = [(p.game_t - j.contact, p.max_gyro) for p in rows(t, "poses")
           if p.game_t is not None and -260 <= p.game_t - j.contact <= 200]
    win = t["consts"]["hit_window_ms"]
    c = Chart(640, 330, (-260, 200), (0, 1300), right=24)
    c.add(f'<rect class="band" x="{c.X(-win):.1f}" y="{c.T}" width="{c.X(min(win, 200)) - c.X(-win):.1f}" '
          f'height="{c.B - c.T}"/>')
    c.add(f'<text class="t2 small" x="{c.X(-win) + 6:.1f}" y="{c.T + 14}">hit window ±{win:.0f} ms</text>')
    c.axes(range(-250, 201, 50), range(0, 1201, 400), "Time from the planned contact (ms)", "Racket turn rate (deg/s)",
           xfmt=lambda v: f"{v:+d}" if v else "contact")
    hm = t["consts"]["hit_min_dps"]
    c.add(f'<line class="s2" x1="{c.L}" x2="{c.R}" y1="{c.Y(hm):.1f}" y2="{c.Y(hm):.1f}" stroke-width="2" '
          f'stroke-dasharray="6 4"/>')
    c.add(f'<text class="t1 small" x="{c.R - 4}" y="{c.Y(hm) - 6:.1f}" text-anchor="end">swinging: {hm:.0f} deg/s</text>')
    c.add(f'<line class="axis" x1="{c.X(0):.1f}" x2="{c.X(0):.1f}" y1="{c.T}" y2="{c.B}" stroke-width="2"/>')
    c.line(pts, "s1")
    hit_t = j.moment - j.contact
    for x, y in pts:
        c.add(f'<circle cx="{c.X(x):.1f}" cy="{c.Y(y):.1f}" r="2.5" class="f1"><title>{x:+.0f} ms: {y:.0f} deg/s'
              f'</title></circle>')
    hy = min(pts, key=lambda p: abs(p[0] - hit_t))[1]
    c.dot(hit_t, hy, "f2", r=6, title="the sample that hits")
    c.add(f'<text class="t1" x="{c.X(hit_t) - 10:.1f}" y="{c.Y(hy) - 12:.1f}" text-anchor="end">hits here: the last '
          f'fast sample up to the contact</text>')
    c.save("judge_timeline.svg", "Racket samples around one emulated hit")


def fig_turnaround():
    t = load(os.path.join(EMU, "sweep_timing"))
    c = Chart(640, 300, (-150, 110), (-0.05, 0.6), right=24)
    reach = 0.4
    c.add(f'<rect class="warn" x="{c.L}" y="{c.T}" width="{c.R - c.L}" height="{c.Y(reach) - c.T:.1f}"/>')
    c.add(f'<text class="t2 small" x="{c.L + 6}" y="{c.T + 14}">past REACH_PAST_M (0.4 m): late, the racket '
          f'can\'t reach it</text>')
    c.axes(range(-140, 101, 40), [0, 0.2, 0.4], "Swing peak vs the planned contact (ms)",
           "Ball past the contact at turnaround (m)", xfmt=lambda v: f"{v:+d}" if v else "0",
           yfmt=lambda v: f"{v:.1f}")
    for j, s in judged_swings(t):
        off = s.peak_t - s.contact
        if is_hit(j):
            c.dot(off, j.past or 0, "f1", r=4, title=f"{off:+.0f} ms: turned {j.past or 0:.2f} m past")
    c.save("turnaround.svg", "Where the ball turns around, by swing timing")


# ---------------------------------------------------------------- frames
PAL = [((c & 8) and 255 or 0, (c & 3) * 85, (c & 4) and 255 or 0) for c in range(16)]


def frames(run):
    t = load(os.path.join(EMU, run))
    raw = open(os.path.join(EMU, run, "frames.z"), "rb").read()
    offs = [0]
    for n in t["frame_sizes"]["v"]:
        offs.append(offs[-1] + n)

    def get(i):
        b = zlib.decompress(raw[offs[i]:offs[i + 1]])
        px = bytearray(640 * 480 * 3)
        for p, v in enumerate(b):
            px[p * 6:p * 6 + 3] = bytes(PAL[v >> 4])
            px[p * 6 + 3:p * 6 + 6] = bytes(PAL[v & 15])
        return px
    return t, get


def png(name, w, h, rgb):
    raw = b"".join(b"\0" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))
    print("site_figures:", name)


def crop(px, x0, y0, w, h, scale=1):
    out = bytearray(w * scale * h * scale * 3)
    for y in range(h * scale):
        for x in range(w * scale):
            s = ((y0 + y // scale) * 640 + x0 + x // scale) * 3
            d = (y * w * scale + x) * 3
            out[d:d + 3] = px[s:s + 3]
    return out


def fig_frames():
    t, get = frames("play_default")
    fr = rows(t, "frame")
    hits = [j for j in rows(t, "judges") if is_hit(j)]
    j = max(hits, key=lambda j: abs(j.launch or 0))        # a clearly angled return

    def at(ms):
        return min(range(len(fr)), key=lambda i: abs(fr[i].sim_t - ms))
    i0 = at(j.shot_t)
    png("screen.png", 640, 480, get(max(0, i0 - 3)))
    # The strip: P1 around the hit, frames every ~33 ms
    idx = [i0 - 2, i0 - 1, i0, i0 + 1, i0 + 2, i0 + 4]
    cw, ch, sc = 150, 96, 2
    W, H = cw * sc * len(idx), ch * sc
    strip = bytearray(W * H * 3)
    # Centred on P1 (the near player, drawn red) at the hit
    f0 = get(i0)
    red = [(p % 640, p // 640) for p in range(640 * 240, 640 * 480) if f0[p * 3:p * 3 + 3] == b"\xff\x00\x00"]
    cx, cy = sum(x for x, _ in red) // len(red), sum(y for _, y in red) // len(red)
    x0 = max(0, min(640 - cw, cx - cw // 2 + (25 if j.ball_x > 0 else -25)))
    y0 = max(0, min(480 - ch, cy - ch // 2 - 10))
    for k, i in enumerate(idx):
        px = crop(get(i), x0, y0, cw, ch, sc)
        for y in range(H):
            strip[(y * W + k * cw * sc) * 3:(y * W + (k + 1) * cw * sc) * 3] = px[y * cw * sc * 3:(y + 1) * cw * sc * 3]
    png("contact_strip.png", W, H, strip)
    print(f"  strip: hit at {j.shot_t:.0f} ms, launch {j.launch:+.1f} deg, frames {[round(fr[i].sim_t) for i in idx]}")


def main():
    os.makedirs(OUT, exist_ok=True)
    fig_face_mapping()
    fig_timing_angle()
    fig_percent_in()
    fig_judge_timeline()
    fig_turnaround()
    fig_frames()


if __name__ == "__main__":
    main()
# ################### END AI-GENERATED CODE ###################
