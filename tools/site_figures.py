#!/usr/bin/env python3
"""
The figures for the report (site/report/img/), from emulator runs
in build/emu (firmware/test/emu.c) and the firmware's own constants:

    python3 tools/site_figures.py

Charts and diagrams are SVG with their own light and dark colours; screens are
PNG frames drawn by the console's real render.c, from an emulator run's
frames.z. Make the runs first (from the repository root; a few minutes):

    T=-120,-115,-110,-105,-100,-95,-90,-85,-80,-75,-70,-65,-60,-55,-50,-45,-40,-35,-30,-25,-20,-15,-10,-5,0,5,10,15,20,25,30,35,40,45,50,55,60,65,70,75,80,85,90,95,100,105,110,115,120
    H=-51,-50,13,-90,-15,-89,29,-3,37,-28,4,-20,-36,-5,-54,-22,14,-8,-24,67,-8,-31,-4,-28,-23,-22,61,-9,-4,14,61,-18,-32,77,-61,-23,13,70,-43,-95
    LIN="-DFACE_AIM_GAIN=0.24f -DFACE_MAX_DEG=75.0f -DFACE_CURVE_K=1.0f"
    firmware/test/run.sh emu build/emu/angle_map_default duration=700 aim_alt=1 per_side=1 frames=0 face=0 timing=$T
    EMU_CFLAGS="$LIN" firmware/test/run.sh emu build/emu/angle_map_g024 duration=700 aim_alt=1 per_side=1 frames=0 face=0 timing=$T
    firmware/test/run.sh emu build/emu/play_default duration=120 aim_alt=1 per_side=1 timing=$H
    EMU_CFLAGS="$LIN" firmware/test/run.sh emu build/emu/play_linear duration=120 aim_alt=1 per_side=1 timing=$H
    EMU_CFLAGS="-DSPLIT_VIEW=0" firmware/test/run.sh emu build/emu/play_single duration=120 aim_alt=1 per_side=1 timing=$H
    firmware/test/run.sh emu build/emu/sweep_timing duration=100 aim_alt=1 per_side=1 timing=-140,-100,-70,-40,-20,0,20,40,70,100 face=0
    firmware/test/run.sh emu build/emu/power duration=40 peak=550,800,1100,1500 timing=0 frames=0

H is 40 "human" swing timings (a bell curve, 10 ms early +- 35 ms), the same
for every rally. run.sh builds into one binary under $TMPDIR, so give runs
made at the same time their own TMPDIR.
"""

# AI-GENERATED CODE LABELLING: this whole file was written by Claude Code
# (Anthropic, Claude Opus 5.5) on 2026-12-09; on 2026-12-12 Claude Code added the
# system, packet, swing detection, trajectory, camera and calibration figures,
# and the split-screen frames.
# ################## BEGIN AI-GENERATED CODE ##################
import math
import re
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
.box{fill:#f6f6f6;stroke:#c9c9c9}.hdr{fill:#e3eefb;stroke:#c9c9c9}.ink{stroke:#191919}.mute{stroke:#9c9c9c}
.fink{fill:#191919}.court{fill:rgba(37,125,224,0.14)}.shade2{fill:rgba(244,114,48,0.12)}
@media (prefers-color-scheme: dark){.bg{fill:#191919}.grid{stroke:#2a2a2a}.axis{stroke:#444444}.t1{fill:#efefef}
.t2{fill:#9c9c9c}.s1{stroke:#338ced}.s2{stroke:#e76624}.s3{stroke:#00a888}.f1{fill:#338ced}.f2{fill:#e76624}
.f3{fill:#00a888}.band{fill:rgba(51,140,237,0.16)}.warn{fill:rgba(235,98,99,0.12)}.ring{stroke:#191919}
.box{fill:#111111;stroke:#444444}.hdr{fill:#1f2a38;stroke:#444444}.ink{stroke:#efefef}.mute{stroke:#666666}
.fink{fill:#efefef}.court{fill:rgba(51,140,237,0.20)}.shade2{fill:rgba(231,102,36,0.16)}}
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
        if xlabel:
            self.add(f'<text class="t2" x="{(self.L + self.R) / 2:.1f}" y="{self.h - 8}" text-anchor="middle">'
                     f'{esc(xlabel)}</text>')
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
    ("Linear: 0.24 × face, cap 75°", "angle_map_g024", "play_linear", 0.24, 75, 1.0, "1"),
    ("S-curve (chosen)", "angle_map_default", "play_default", 0.24, 75, 0.35, "2"),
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
    c.save("face_mapping.svg", "Return angle from the strings' face: linear and S-curve")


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
    c.legend([(f"s{m[6]}", m[0]) for m in MAPPINGS], x=c.R - 200, y=c.B - 34)
    c.save("timing_angle.svg", "Return angle against swing timing, emulated forehands: linear and S-curve")


def fig_percent_in():
    vals = []
    for label, mdir, pdir, *_ , s in MAPPINGS:
        _, m = map_metrics(os.path.join(EMU, mdir))
        p = play_metrics(os.path.join(EMU, pdir))
        vals.append((label, s, m["p_in"] * 100, p))
    w, h, L, R = 640, 24 + 52 * len(vals) + 8, 230, 560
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


# ---------------------------------------------------------------- firmware constants
FW = os.path.join(ROOT, "firmware")


def defines(path):
    """A header's numeric #defines (value with an f or a cast stripped; an expression of
    earlier ones is evaluated), keyed by name"""
    out = {}
    for m in re.finditer(r"^[ \t]*#[ \t]*define[ \t]+(\w+)[ \t]+(.+?)[ \t]*(?://.*)?$", open(os.path.join(FW, path)).read(), re.M):
        v = re.sub(r"(\d)f\b", r"\1", m.group(2))
        try:
            out[m.group(1)] = float(eval(v, {"__builtins__": {}}, dict(out)))
        except Exception:
            pass
    return out


def render_cameras():
    """render.c's two cameras: {split: {...}, single: {...}}, each CAM_Y, CAM_Z, CAM_TILT_DEG, FOCAL"""
    src = open(os.path.join(FW, "console", "render.c")).read()
    m = re.search(r"#if SPLIT_VIEW\n(.*?)#else\n(.*?)#endif", src, re.S)
    cams = {}
    for name, block in (("split", m.group(1)), ("single", m.group(2))):
        cams[name] = {k: float(v) for k, v in re.findall(r"#define (\w+)\s+\(?(-?[\d.]+)f\)?", block)}
    return cams


def svg_out(name, w, h, title, parts):
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" role="img" aria-label="{esc(title)}">'
           f'<title>{esc(title)}</title>{STYLE}<rect class="bg" width="{w}" height="{h}" rx="8"/>' + "".join(parts) +
           "</svg>")
    with open(os.path.join(OUT, name), "w") as f:
        f.write(svg)
    print("site_figures:", name)


def txt(x, y, s, cls="t1", anchor="start", extra=""):
    return f'<text class="{cls}" x="{x:.1f}" y="{y:.1f}" text-anchor="{anchor}" {extra}>{esc(s)}</text>'


def hline(c, y, cls, label=None, dash="6 4", anchor="end", dy=-6):
    c.add(f'<line class="{cls}" x1="{c.L}" x2="{c.R}" y1="{c.Y(y):.1f}" y2="{c.Y(y):.1f}" stroke-width="1.5" '
          f'stroke-dasharray="{dash}"/>')
    if label:
        x = c.R - 4 if anchor == "end" else c.L + 6
        c.add(txt(x, c.Y(y) + dy, label, "t1 small", anchor))


ARROW = ('<defs><marker id="ah" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" '
         'orient="auto-start-reverse"><path d="M0,0 L10,5 L0,10 z" class="f1"/></marker></defs>')


def arrow(x1, y1, x2, y2, cls="s1"):
    return (f'<line class="{cls}" x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke-width="2" '
            f'marker-end="url(#ah)"/>')


def box(x, y, w, h, title, lines, cls="box"):
    out = [f'<rect class="{cls}" x="{x}" y="{y}" width="{w}" height="{h}" rx="8" stroke-width="1.5"/>',
           txt(x + 12, y + 22, title, "t1 big")]
    out += [txt(x + 12, y + 44 + 18 * i, s, "t2") for i, s in enumerate(lines)]
    return out


# ---------------------------------------------------------------- system
def fig_system():
    net = defines("common/tennis_net.h")
    pose_ms = 1000 / net["POSE_HZ"]
    interval = net["TENNIS_CONN_INTERVAL"] * 1.25
    mpu = defines("remote/mpu6050.h")
    snd = defines("console/sound.c") if os.path.exists(os.path.join(FW, "console", "sound.c")) else {}
    w, h = 920, 400
    C, M = 480, 365                     # the console's left edge, the link's middle
    P = [ARROW, txt(20, 26, "TWO REMOTES (Pico W, RP2040), one per player", "t2 small")]
    P += box(20, 40, 230, 96, "MPU6050", [f"accel ±{mpu['ACCEL_FS_G']:.0f} g, gyro ±{mpu['GYRO_FS_DPS']:.0f} °/s",
                                          "I2C 400 kHz, read at 1 kHz (ISR)"])
    P += box(20, 160, 230, 168, "Remote firmware", ["Mahony filter → orientation", "swing detector (|a| peak)",
                                                     "serve button: press / 5 s hold", "haptic motor",
                                                     "BLE peripheral (GATT server)", "20-byte packets"])
    P.append(arrow(135, 136, 135, 158))
    P.append(txt(M, 170, "TX: notifications, 20 bytes each", "t1 small", "middle"))
    P.append(arrow(252, 180, C - 2, 180))
    P.append(txt(M, 198, f"pose every {pose_ms:.0f} ms · swing · button", "t2 small", "middle"))
    P.append(txt(M, 212, "align · status once a second", "t2 small", "middle"))
    P.append(txt(M, 244, "RX: write without response", "t1 small", "middle"))
    P.append(arrow(C - 2, 252, 252, 252))
    P.append(txt(M, 270, "haptic buzz when the player hits", "t2 small", "middle"))
    P.append(txt(M, 312, "Bluetooth LE", "t2 small", "middle"))
    P.append(txt(M, 328, f"{interval:g} ms connection interval", "t2 small", "middle"))
    P.append(txt(C, 26, "CONSOLE (Pico 2 W, RP2350)", "t2 small"))
    P += box(C, 40, 215, 132, "Core 0", ["BTstack central (2 links)", "packets → queues to core 1",
                                         "poses timed on game clock",
                                         f"DAC sound ISR ({snd.get('Fs', 50000) / 1000:.0f} kHz DDS)"])
    P += box(C, 192, 215, 168, "Core 1 (each frame)", ["racket tracking (pose →", "   on-screen racket)",
                                                        "game sim, 60 Hz steps", "racket-stream hit judge",
                                                        "VGA drawing: two views", "   (split screen)"])
    P.append(arrow(C + 105, 172, C + 105, 190))
    P += box(740, 192, 165, 100, "VGA monitor", ["640×480, 16 colours", "P1 left half,", "P2 right half"])
    P += box(740, 80, 165, 64, "Speaker", ["MCP4822 DAC, DDS"])
    P.append(arrow(C + 217, 236, 738, 236))
    P.append(arrow(C + 217, 110, 738, 110))
    svg_out("system.svg", w, h, "System overview", P)


# ---------------------------------------------------------------- BLE packet
PKT_ROWS = [  # type, how often, per field (from tennis_net.h); None = unused, "" = same as the header
    ("POSE (4)", "every 10 ms", {"peak_dps": "qw", "duration_ms": "qx", "pitch_cdeg": "qy", "roll_cdeg": "qz",
                                    "aim_dps": "max |gyro| °/s", "peak_mg": "flags"}),
    ("SWING (2)", "each swing", {"peak_dps": "strength °/s", "duration_ms": "duration ms",
                                  "pitch_cdeg": "age ms", "roll_cdeg": None, "aim_dps": "gyro X °/s",
                                  "peak_mg": "peak mg"}),
    ("STATUS (1)", "once a second", {"peak_dps": "ISR µs", "duration_ms": "reset cause", "pitch_cdeg": None,
                                      "roll_cdeg": None, "aim_dps": "WHO_AM_I", "peak_mg": "TX dropped"}),
    ("BUTTON (3), ALIGN (5)", "serve press / 5 s hold", {}),
    ("HAPTIC (10)", "console → remote", {"seq": None, "remote_ms": None, "duration_ms": "buzz ms"}),
]
HDR_LABEL = {"magic": "0x7E", "type": "type", "player": "player", "seq": "seq", "remote_ms": "remote_ms"}
CTYPES = {"uint8_t": 1, "int8_t": 1, "uint16_t": 2, "int16_t": 2, "uint32_t": 4, "int32_t": 4}


def packet_fields():
    """tennis_pkt_t's fields, from tennis_net.h: (name, C type, offset, size)"""
    src = open(os.path.join(FW, "common", "tennis_net.h")).read()
    body = re.search(r"typedef struct __attribute__\(\(packed\)\) \{(.*?)\} tennis_pkt_t;", src, re.S).group(1)
    out, off = [], 0
    for ctype, name in re.findall(r"^\s*(u?int\d+_t)\s+(\w+);", body, re.M):
        out.append((name, ctype, off, CTYPES[ctype]))
        off += CTYPES[ctype]
    return out


def fig_ble_packet():
    fields = packet_fields()
    total = sum(f[3] for f in fields)
    net = defines("common/tennis_net.h")
    L, cw, rh, top = 170, 34, 34, 54
    w = L + cw * total + 20
    P = [txt(20, 24, f"tennis_pkt_t: {total} bytes, little-endian, one BLE notification (ATT MTU 23 − 3)",
             "t1 big")]
    for b in range(total):
        P.append(txt(L + cw * b + cw / 2, top - 8, str(b), "t2 small", "middle"))
    rows_ = [("struct field", "", {f[0]: f"{f[0]}" for f in fields}, True)]
    rows_.append(("C type", "", {f[0]: f[1] for f in fields}, True))
    rows_ += [(a, b, c, False) for a, b, c in PKT_ROWS]
    for r, (name, rate, per, meta) in enumerate(rows_):
        y = top + r * rh + (10 if not meta and r >= 2 else 0)
        P.append(txt(L - 10, y + rh / 2 + (0 if not rate else -2), name, "t1 small" if not meta else "t2 small", "end"))
        if rate:
            P.append(txt(L - 10, y + rh / 2 + 11, rate, "t2 small", "end"))
        for fname, ctype, off, size in fields:
            x = L + cw * off
            if meta:
                label, cls = per[fname], "box"
            elif fname in HDR_LABEL and fname not in per:
                label, cls = HDR_LABEL[fname], "hdr"
            else:
                label = per.get(fname)
                cls = "box"
            unused = "" if label else ' stroke-dasharray="3 3" fill-opacity="0.3"'
            P.append(f'<rect class="{cls}" x="{x + 1}" y="{y + 1}" width="{cw * size - 2}" height="{rh - 4}" rx="3" '
                     f'stroke-width="1"{unused}/>')
            if label:
                fit = cw * size - 6
                squeeze = (f'textLength="{fit}" lengthAdjust="spacingAndGlyphs"' if len(label) * 6.3 > fit else "")
                P.append(txt(x + cw * size / 2, y + rh / 2 + 2, label, "t1 small", "middle", squeeze))
    y0 = top + len(rows_) * rh + 22
    P.append(txt(L, y0, "Shaded: the 8-byte header (remote_ms: the remote's clock at the event). "
                        "Dashed: unused by that type.", "t2 small"))
    P.append(txt(L, y0 + 16, "POSE: unit quaternion board → world in Q14 (× 16384); max |gyro| is what the "
                             "console judges hits from.", "t2 small"))
    # GATT directions
    gy = y0 + 40
    P.append(ARROW)
    P += box(20, gy, 230, 74, "Remote", ["Pico W · GATT server", "peripheral, advertises"])
    P += box(w - 250, gy, 230, 74, "Console", ["Pico 2 W · GATT client", "central, connects to both"])
    mid = w / 2
    P.append(arrow(254, gy + 24, w - 254, gy + 24))
    P.append(txt(mid, gy + 16, "TX 7e550001 · notify: every packet type but HAPTIC", "t1 small", "middle"))
    P.append(arrow(w - 254, gy + 54, 254, gy + 54))
    P.append(txt(mid, gy + 70, "RX 7e550002 · write without response: HAPTIC", "t1 small", "middle"))
    P.append(txt(mid, gy + 40, f"connection event every {net['TENNIS_CONN_INTERVAL'] * 1.25:g} ms, "
                               f"supervision timeout {net['TENNIS_CONN_SUPERVISION'] * 10 / 1000:g} s",
                 "t2 small", "middle"))
    svg_out("ble_packet.svg", w, gy + 92, "The 20-byte packet, per type, and the two GATT characteristics", P)


# ---------------------------------------------------------------- swing detection
def fig_swing_detect():
    t = load(os.path.join(EMU, "play_default"))
    j, s = [(j, s) for j, s in judged_swings(t) if is_hit(j)][5]
    det = defines("remote/swing_detect.h")
    gc = defines("game/game_const.h")
    c0 = s.contact
    lo, hi = -260, 260
    imu = [r for r in rows(t, "imu") if lo <= r.t - c0 <= hi]
    poses = [p for p in rows(t, "poses") if p.game_t is not None and lo <= p.game_t - c0 <= hi]
    pkt = min(rows(t, "packets"), key=lambda p: abs(p.peak_t - s.peak_t))
    w, h = 680, 520
    xt = range(-250, 251, 50)
    xf = lambda v: f"{v:+d}" if v else "contact"
    # Top: the turn rate, as the console judges it
    a = Chart(w, h, (lo, hi), (0, 1700), right=24, top=30, bottom=h - 250)
    a.add(f'<rect class="band" x="{a.L}" y="{a.Y(gc["RACKET_FAST_DPS"]):.1f}" width="{a.R - a.L}" '
          f'height="{a.Y(gc["HIT_MIN_DPS"]) - a.Y(gc["RACKET_FAST_DPS"]):.1f}"/>')
    a.axes(xt, range(0, 1601, 400), None, "Turn rate (deg/s)", xfmt=lambda v: "")
    a.add(txt(a.L, 18, "Console: the racket stream (a pose every 10 ms)", "t1 big"))
    hline(a, gc["HIT_MIN_DPS"], "s2", f"hits from {gc['HIT_MIN_DPS']:.0f} deg/s (HIT_MIN_DPS), no power", anchor="end")
    hline(a, gc["RACKET_FAST_DPS"], "s2", f"full power: {gc['RACKET_FAST_DPS']:.0f} deg/s (RACKET_FAST_DPS)",
          anchor="start")
    a.line([(r.t - c0, r.true_dps) for r in imu], "s3", width=1.5)
    for p in poses:
        a.add(f'<circle cx="{a.X(p.game_t - c0):.1f}" cy="{a.Y(p.max_gyro):.1f}" r="3" class="f1">'
              f'<title>{p.game_t - c0:+.0f} ms: {p.max_gyro:.0f} deg/s</title></circle>')
    a.add(f'<line class="axis" x1="{a.X(0):.1f}" x2="{a.X(0):.1f}" y1="{a.T}" y2="{h - 44}" stroke-width="2"/>')
    hit = min(poses, key=lambda p: abs(p.game_t - j.moment))
    a.dot(hit.game_t - c0, hit.max_gyro, "f2", r=6, title="the sample that hits")
    a.add(txt(a.X(hit.game_t - c0) - 10, a.Y(hit.max_gyro) - 10,
              f"hit: {j.speed:.0f} deg/s → power {j.strength:.2f}", "t1 small", "end"))
    a.legend([("s3", "true turn rate (motion model)"), ("s1", "pose: largest |gyro| in 10 ms")],
             x=a.R - 220, y=a.T + 40)
    # Bottom: |a| and the remote's swing detector
    b = Chart(w, h, (lo, hi), (0, 13), right=24, top=300, bottom=44)
    b.parts = []
    spans, cur = [], None
    for r in imu:
        on = int(r.det_state) in (1, 2)
        if on and cur is None:
            cur = [r.t - c0, int(r.det_state)]
        if cur and (not on or int(r.det_state) != cur[1]):
            spans.append((cur[0], r.t - c0, cur[1]))
            cur = [r.t - c0, int(r.det_state)] if on else None
    for x0, x1, st in spans:
        b.add(f'<rect class="{"band" if st == 1 else "shade2"}" x="{b.X(x0):.1f}" y="{b.T}" '
              f'width="{b.X(x1) - b.X(x0):.1f}" height="{b.B - b.T}"/>')
        b.add(txt((b.X(x0) + b.X(x1)) / 2, b.T + 12, "ACTIVE" if st == 1 else "SENT", "t2 small", "middle"))
    b.axes(xt, range(0, 13, 4), "Time from the planned contact (ms)", "|a| (g)", xfmt=xf)
    b.add(txt(b.L, 288, "Remote: the swing detector (|a| at 1 kHz; the backup when the stream is down)", "t1 big"))
    hline(b, det["ACCEL_START_G"], "s2", f"start {det['ACCEL_START_G']:g} g", anchor="start", dy=-4)
    hline(b, det["ACCEL_END_G"], "s2", f"end {det['ACCEL_END_G']:g} g", anchor="start", dy=12)
    peak_g = pkt.mg / 1000
    b.add(f'<line class="mute" x1="{b.X(pkt.peak_t - c0):.1f}" x2="{b.R}" y1="{b.Y(peak_g * det["PEAK_OVER_FRAC"]):.1f}" '
          f'y2="{b.Y(peak_g * det["PEAK_OVER_FRAC"]):.1f}" stroke-width="1.5" stroke-dasharray="3 3"/>')
    b.add(txt(b.R - 4, b.Y(peak_g * det["PEAK_OVER_FRAC"]) - 5,
              f"peak over: {det['PEAK_OVER_FRAC']:g} × peak", "t2 small", "end"))
    b.line([(r.t - c0, r.accel_g) for r in imu], "s3", width=1.5)
    b.add(f'<line class="axis" x1="{b.X(0):.1f}" x2="{b.X(0):.1f}" y1="{b.T}" y2="{b.B}" stroke-width="2"/>')
    b.dot(pkt.peak_t - c0, peak_g, "f2", r=5, title="peak |a|")
    b.add(f'<line class="s1" x1="{b.X(pkt.arrive - c0):.1f}" x2="{b.X(pkt.arrive - c0):.1f}" y1="{b.T + 18}" '
          f'y2="{b.B}" stroke-width="2"/>')
    b.add(txt(b.X(pkt.arrive - c0) + 26, b.Y(peak_g) + 4, f"peak {peak_g:.1f} g → {pkt.dps:.0f} deg/s", "t1 small"))
    b.add(txt(b.X(pkt.arrive - c0) + 26, b.Y(peak_g) + 18,
              f"({det['ACCEL_START_G']:g}-{det['ACCEL_FAST_G']:g} g → {det['DET_SLOW_DPS']:.0f}-"
              f"{det['DET_FAST_DPS']:.0f} deg/s)", "t2 small"))
    b.add(txt(b.X(pkt.arrive - c0) + 6, b.Y(4.4), "swing packet arrives", "t1 small"))
    b.add(txt(b.X(pkt.arrive - c0) + 6, b.Y(4.4) + 14, f"{pkt.arrive - pkt.peak_t:.0f} ms after the peak", "t2 small"))
    P = a.parts + b.parts
    svg_out("swing_detect.svg", w, h, "One emulated swing: what the console and the remote each see", P)
    print(f"  swing: peak {s.peak_dps:.0f} deg/s, hit {j.speed:.0f} deg/s power {j.strength:.2f}, "
          f"|a| peak {peak_g:.2f} g, packet {pkt.dps:.0f} deg/s, arrives {pkt.arrive - pkt.peak_t:.0f} ms after peak")


# ---------------------------------------------------------------- trajectories
def fig_trajectory():
    t = load(os.path.join(EMU, "power"))
    gc = defines("game/game_const.h")
    fr = rows(t, "frame")

    def flight(j):
        """The ball from the hit to its bounce and a little after; None if the other player hits it first"""
        seg = [f for f in fr if f.sim_t >= j.shot_t - 1]
        pts, bounced = [], None
        for a_, b_ in zip(seg, seg[1:]):
            if int(b_.last_hitter) != int(seg[0].last_hitter):
                break
            pts.append((a_.ball_y, a_.ball_z))
            if bounced is None and len(pts) > 5 and a_.ball_z < 0.2 and b_.ball_z > a_.ball_z:
                bounced = (a_.ball_y, a_.ball_z)
            if bounced and a_.ball_y > bounced[0] + 2:
                break
        return j, pts, bounced
    picks = {}                  # per swing speed, the first return that bounces, else the first
    for j, s in judged_swings(t):
        if is_hit(j) and (s.peak_dps not in picks or not picks[s.peak_dps][2]):
            picks[s.peak_dps] = flight(j)
    keys = sorted(picks)
    shots = [picks[k] for k in (keys[0], keys[len(keys) // 2], keys[-1])]
    c = Chart(720, 360, (-1, 24.5), (0, 4), right=24)
    net_y, net_h = gc["NET_Y"], gc["NET_H_CENTER"]
    c.axes(range(0, 25, 4), range(0, 4, 1), "Distance down the court from P1's baseline (m)", "Height (m)",
           yfmt=lambda v: f"{v:g}")
    for y in (0, gc["COURT_L"]):
        c.add(f'<line class="axis" x1="{c.X(y):.1f}" x2="{c.X(y):.1f}" y1="{c.Y(0):.1f}" y2="{c.Y(0) + 6:.1f}" '
              f'stroke-width="2"/>')
    c.add(f'<line class="ink" x1="{c.X(net_y):.1f}" x2="{c.X(net_y):.1f}" y1="{c.Y(0):.1f}" y2="{c.Y(net_h):.1f}" '
          f'stroke-width="3"/>')
    clr = net_h + gc["NET_CLEAR_M"]
    c.add(f'<line class="s2" x1="{c.X(net_y) - 30:.1f}" x2="{c.X(net_y) + 30:.1f}" y1="{c.Y(clr):.1f}" '
          f'y2="{c.Y(clr):.1f}" stroke-width="2" stroke-dasharray="4 3"/>')
    c.add(txt(c.X(net_y) - 34, c.Y(clr) + 4, f"T_min's floor: net + {gc['NET_CLEAR_M']:g} m", "t1 small", "end"))
    c.add(txt(c.X(net_y) + 6, c.Y(net_h / 2), f"net {net_h:g} m", "t2 small"))
    c.add(txt(c.X(gc["COURT_L"]), c.Y(0) + 30, "far baseline", "t2 small", "middle"))
    legend = []
    for k, (j, pts, bounced) in enumerate(shots):
        cls = f"s{k + 1}"
        c.line(pts, cls, width=2)
        c.dot(pts[0][0], pts[0][1], f"f{k + 1}", r=4, hollow=True, title="hit")
        cross = next(((y0, z0, y1, z1) for (y0, z0), (y1, z1) in zip(pts, pts[1:]) if y0 <= net_y < y1), None)
        zc = cross[1] + (cross[3] - cross[1]) * (net_y - cross[0]) / (cross[2] - cross[0])
        c.dot(net_y, zc, f"f{k + 1}", r=3, title=f"over the net at {zc:.2f} m")
        if bounced:
            c.dot(bounced[0], bounced[1], f"f{k + 1}", r=5, title=f"bounces at {bounced[0]:.1f} m")
            end = f"lands {gc['COURT_L'] - bounced[0]:.1f} m inside"
        else:
            ex, ey = c.X(pts[-1][0]), c.Y(pts[-1][1])
            c.add(f'<path d="M{ex - 5:.1f},{ey - 5:.1f} L{ex + 5:.1f},{ey + 5:.1f} M{ex - 5:.1f},{ey + 5:.1f} '
                  f'L{ex + 5:.1f},{ey - 5:.1f}" class="{cls}" stroke-width="2.5"/>')
            c.add(txt(ex + 8, ey - 6, "P2 volleys", "t2 small"))
            end = f"P2 volleys it at {pts[-1][0]:.1f} m (aimed {gc['COURT_L'] - j.land_y:.1f} m inside)"
        legend.append((cls, f"{j.speed:.0f} deg/s, power {j.strength:.2f}: {zc - net_h:.1f} m over the net, {end}"))
        print(f"  trajectory: {j.speed:.0f} deg/s power {j.strength:.2f}, from y {j.ball_y:.1f} z {j.ball_z:.2f}, "
              f"net at {zc:.2f} m, bounce {bounced}, land_y {j.land_y:.2f}")
    c.legend(legend, x=c.L + 8, y=c.T + 6)
    c.save("trajectory.svg", "Emulated returns of three swing speeds, side view")


# ---------------------------------------------------------------- camera
def fig_camera():
    cams = render_cameras()
    gc = defines("game/game_const.h")
    CL, NY, NH = gc["COURT_L"], gc["NET_Y"], gc["NET_H_CENTER"]
    w, h = 920, 640
    sx, ox, oy = 24.0, 200, 570            # px per m, world y = 0 at ox, the ground at oy
    X = lambda y: ox + y * sx
    Z = lambda z: oy - z * sx
    look = {"split": ("s1", "f1", "Split screen (each half 320×480)"), "single": ("s2", "f2", "Single view (640×480)")}
    P = [txt(20, 26, "The cameras (render.c), side view to scale; P2's view is the same camera turned 180°", "t1 big")]
    for i, name in enumerate(("split", "single")):
        k, (cls, fcls, title) = cams[name], look[name]
        half = math.degrees(math.atan(240 / k["FOCAL"]))
        near = k["CAM_Y"] + k["CAM_Z"] / math.tan(math.radians(k["CAM_TILT_DEG"] + half))
        y = 56 + i * 58
        P.append(f'<circle cx="28" cy="{y - 4}" r="6" class="{fcls}"/>')
        P.append(txt(42, y, title, "t1"))
        P.append(txt(42, y + 17, f"{-k['CAM_Y']:g} m behind the baseline, {k['CAM_Z']:g} m up, tilted "
                                 f"{k['CAM_TILT_DEG']:g}° down, f = {k['FOCAL']:g} px", "t2 small"))
        P.append(txt(42, y + 32, f"sees ±{half:.1f}° vertically: the ground from {near:.1f} m to past the far "
                                 "baseline", "t2 small"))
    fy = 186
    P.append(txt(20, fy, "Projection (project()): depth d and height up in the camera's frame, tilt θ", "t1 small"))
    P.append(txt(20, fy + 18, "d = Δy cos θ − Δz sin θ        up = Δy sin θ + Δz cos θ", "t2 small"))
    P.append(txt(20, fy + 36, "x_s = x0 + w/2 + f · x / d        y_s = 240 − f · up / d", "t2 small"))
    P.append(txt(20, fy + 54, "x0, w: the view's columns (P1 0 and 320 split, 0 and 640 single)", "t2 small"))
    # Side view
    P.append(f'<line class="axis" x1="{X(-8):.1f}" x2="{X(CL + 4):.1f}" y1="{oy}" y2="{oy}" stroke-width="2"/>')
    P.append(f'<rect class="court" x="{X(0):.1f}" y="{oy - 3}" width="{CL * sx:.1f}" height="6"/>')
    P.append(f'<line class="ink" x1="{X(NY):.1f}" x2="{X(NY):.1f}" y1="{oy}" y2="{Z(NH):.1f}" stroke-width="3"/>')
    for y, lab in ((0, "P1 baseline"), (NY, "net"), (CL, "P2 baseline")):
        P.append(txt(X(y), oy + 18, lab, "t2 small", "middle"))
    for y in range(-6, 25, 6):
        P.append(txt(X(y), oy + 34, f"{y} m", "t2 small", "middle"))
    for y in (0, CL):
        P.append(f'<circle cx="{X(y):.1f}" cy="{Z(0.75):.1f}" r="{0.45 * sx:.1f}" class="f2" opacity="0.5"/>')
    for name in ("split", "single"):
        k, (cls, fcls, _) = cams[name], look[name]
        cy, cz, tilt, f = k["CAM_Y"], k["CAM_Z"], k["CAM_TILT_DEG"], k["FOCAL"]
        half = math.degrees(math.atan(240 / f))
        for ang, dash in ((tilt - half, "5 4"), (tilt, "1 4"), (tilt + half, "5 4")):
            r = math.radians(ang)
            ye = min(cy + cz / math.tan(r), CL + 4)
            ze = cz - (ye - cy) * math.tan(r)
            P.append(f'<line class="{cls}" x1="{X(cy):.1f}" y1="{Z(cz):.1f}" x2="{X(ye):.1f}" y2="{Z(ze):.1f}" '
                     f'stroke-width="1.5" stroke-dasharray="{dash}"/>')
        P.append(f'<circle cx="{X(cy):.1f}" cy="{Z(cz):.1f}" r="6" class="{fcls} ring" stroke-width="2"/>')
        P.append(txt(X(cy) + 10, Z(cz) - 8, f"{tilt:g}°", "t1 small"))
    P.append(txt(X(CL + 4), oy + 52, "dashed: each view's top and bottom edges; dotted: its centre", "t2 small",
                 "end"))

    # Insets: the court as each camera draws it (the same formula)
    def project(k, x, y, z):
        th = math.radians(k["CAM_TILT_DEG"])
        dy, dz = y - k["CAM_Y"], z - k["CAM_Z"]
        d = dy * math.cos(th) - dz * math.sin(th)
        up = dy * math.sin(th) + dz * math.cos(th)
        return k["FOCAL"] * x / d, 240 - k["FOCAL"] * up / d, d
    sc = 0.36
    ix = w - 20 - sc * 960 - 16
    for name, sw in (("split", 320), ("single", 640)):
        k, (cls, fcls, _) = cams[name], look[name]
        iw, ih, iy = sw * sc, 480 * sc, 44
        P.append(f'<rect class="box" x="{ix:.1f}" y="{iy}" width="{iw:.1f}" height="{ih:.1f}" stroke-width="1"/>')
        P.append(f'<svg x="{ix:.1f}" y="{iy}" width="{iw:.1f}" height="{ih:.1f}" viewBox="0 0 {sw} 480">')
        pr = lambda x, y, z: (lambda q: (sw / 2 + q[0], q[1], q[2]))(project(k, x, y, z))
        for hw in (gc["HALF_W_DOUBLES"], gc["HALF_W_SINGLES"]):
            pts = [pr(x, y, 0) for x, y in ((-hw, 0), (hw, 0), (hw, CL), (-hw, CL))]
            st = 'class="court ink"' if hw == gc["HALF_W_DOUBLES"] else 'fill="none" class="ink"'
            P.append('<polygon points="' + " ".join(f"{a:.1f},{b:.1f}" for a, b, _ in pts) +
                     f'" {st} stroke-width="2"/>')
        for yy in (NY - gc["SERVICE_D"], NY + gc["SERVICE_D"]):
            a1, a2 = pr(-gc["HALF_W_SINGLES"], yy, 0), pr(gc["HALF_W_SINGLES"], yy, 0)
            P.append(f'<line x1="{a1[0]:.1f}" y1="{a1[1]:.1f}" x2="{a2[0]:.1f}" y2="{a2[1]:.1f}" class="ink" '
                     f'stroke-width="2"/>')
        q = [pr(-gc["POST_X"], NY, 0), pr(gc["POST_X"], NY, 0), pr(gc["POST_X"], NY, NH), pr(-gc["POST_X"], NY, NH)]
        P.append('<polygon points="' + " ".join(f"{a:.1f},{b:.1f}" for a, b, _ in q) + '" class="fink" opacity="0.45"/>')
        for yy in (0, CL):
            px_, py_, d = pr(0, yy, 0.75)
            P.append(f'<circle cx="{px_:.1f}" cy="{py_:.1f}" r="{0.45 * k["FOCAL"] / d:.1f}" class="f2"/>')
        P.append("</svg>")
        P.append(txt(ix + iw / 2, iy + ih + 16, "split: P1's half" if name == "split" else "single view",
                     "t2 small", "middle"))
        ix += iw + 16
    svg_out("camera.svg", w, h, "The two camera set-ups: split screen and the single full-width view", P)


# ---------------------------------------------------------------- calibration
def fig_calibration():
    src = open(os.path.join(FW, "remote", "accel_cal.h")).read()
    vec = lambda n: [float(v) for v in re.search(n + r"\s*\{([^}]*)\}", src).group(1).replace("f", "").split(",")]
    off, scale = vec("ACCEL_OFFSET_P1"), vec("ACCEL_SCALE_P1")
    w, h = 900, 400
    # Left: P1's accelerometer, each axis straight up and down, as the fit models the raw reading
    a = Chart(w, h, (-0.5, 5.5), (0.8, 1.25), left=60, right=w - 450, top=40, bottom=96)
    a.axes([], [0.85, 0.9, 0.95, 1.0, 1.05, 1.1, 1.15, 1.2], "", "|a| lying still (g)", yfmt=lambda v: f"{v:.2f}")
    a.add(txt(a.L, 22, "P1's accelerometer (hardware, accel_cal.h)", "t1 big"))
    hline(a, 1.0, "s3", "1 g", dash="0", anchor="end", dy=-5)
    names = []
    for i, ax in enumerate("xyz"):
        for k, sgn in enumerate((1, -1)):
            n = 2 * i + k
            raw = abs(off[i] + sgn / scale[i])
            names.append(f"{'+' if sgn > 0 else '−'}{ax} up")
            a.add(f'<line class="mute" x1="{a.X(n):.1f}" x2="{a.X(n):.1f}" y1="{a.Y(raw):.1f}" y2="{a.Y(1):.1f}" '
                  f'stroke-width="1.5"/>')
            a.dot(n, raw, "f2", r=5, title=f"{names[-1]}: raw {raw:.3f} g")
            a.dot(n, 1.0, "f1", r=4, title=f"{names[-1]}: corrected 1.000 g")
            a.add(txt(a.X(n), a.Y(raw) + (-10 if raw > 1 else 18), f"{raw:.3f}", "t1 small", "middle"))
            a.add(txt(a.X(n), a.B + 16, names[-1], "t2 small", "middle"))
    a.add(txt(a.L, a.B + 54, "measured 2026-12-09 (tools/accel_cal.py, six still poses):", "t2 small"))
    a.add(txt(a.L, a.B + 70, "still readings of 0.878-1.175 g became 0.994-1.002 g", "t2 small"))
    a.add(txt(a.L, a.B + 38, "offset (g): " + ", ".join(f"{ax} {o:+.3f}" for ax, o in zip("xyz", off)) +
              "   scale: " + ", ".join(f"{s_:.3f}" for s_ in scale), "t2 small"))
    a.legend([("s2", "raw = offset ± 1/scale"), ("s1", "corrected (a − offset) × scale")], x=a.L + 8, y=a.T + 6)
    # Right: the gyro bias, measured while still (emulated)
    t = load(os.path.join(EMU, "play_default"))
    imf = defines("remote/imu_filter.c")
    ps = [p for p in rows(t, "poses") if p.sample_t <= 2000]
    bias = t["params"]["gyro_bias"]
    b = Chart(w, h, (0, 2000), (0, 3), left=520, right=24, top=40, bottom=96)
    b.parts = []
    t_still = next(p.sample_t for p in ps if int(p.flags) & 2)
    t_bias = next(p.sample_t for p in ps if int(p.flags) & 1)
    b.add(f'<rect class="band" x="{b.X(t_bias - imf["BIAS_WIN_N"]):.1f}" y="{b.T}" '
          f'width="{b.X(t_bias) - b.X(t_bias - imf["BIAS_WIN_N"]):.1f}" height="{b.B - b.T}"/>')
    b.axes(range(0, 2001, 500), [0, 1, 2, 3], "", "", yfmt=str)
    b.add(txt((b.L + b.R) / 2, b.B + 34, "Time from power-on, racket still (ms)", "t2", "middle"))
    b.add(txt(b.L - 36, (b.T + b.B) / 2, "|gyro| in the pose (deg/s)", "t2", "middle",
              f'transform="rotate(-90 {b.L - 36} {(b.T + b.B) / 2:.1f})"'))
    b.add(txt(b.L, 22, "Gyro bias from a still second (emulated)", "t1 big"))
    b.line([(p.sample_t, p.max_gyro) for p in ps], "s1", width=2)
    b.add(txt(b.X(t_bias - imf["BIAS_WIN_N"] / 2), b.T + 14, "a still second: each axis within", "t2 small",
              "middle"))
    b.add(txt(b.X(t_bias - imf["BIAS_WIN_N"] / 2), b.T + 28, f"a {imf['BIAS_BAND_DPS']:g} deg/s band → bias = mean",
              "t2 small", "middle"))
    b.add(f'<line class="s2" x1="{b.X(t_bias):.1f}" x2="{b.X(t_bias):.1f}" y1="{b.T}" y2="{b.B}" stroke-width="2"/>')
    b.add(txt(b.X(t_bias) + 6, b.Y(1.2), f"BIAS_VALID at {t_bias / 1000:.2f} s", "t1 small"))
    b.add(txt(b.X(t_bias) + 6, b.Y(1.2) + 14, "racket stream starts", "t2 small"))
    mag = math.sqrt(sum(x * x for x in bias))
    b.add(txt(b.X(60), b.Y(2) - 8, f"uncorrected bias {mag:.1f} deg/s", "t1 small"))
    b.add(txt(b.L, b.B + 54, "emulated bias (" + ", ".join(f"{x:g}" for x in bias) + ") deg/s on the board's "
              "x, y, z;", "t2 small"))
    b.add(txt(b.L, b.B + 70, "the pose carries |gyro| in whole deg/s", "t2 small"))
    svg_out("calibration.svg", w, h, "Calibration: P1's accelerometer fit, and the gyro bias from a still second",
            a.parts + b.parts)
    print(f"  calibration: raw still |a| {min(abs(off[i] + s_ / scale[i]) for i in range(3) for s_ in (1, -1)):.3f}"
          f"..{max(abs(off[i] + s_ / scale[i]) for i in range(3) for s_ in (1, -1)):.3f} g; "
          f"STILL at {t_still} ms, BIAS_VALID at {t_bias} ms")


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
    # The same moment in the single full-width view (the same game: SPLIT_VIEW only changes the drawing)
    ts, get_s = frames("play_single")
    fs = rows(ts, "frame")
    k = min(range(len(fs)), key=lambda i: abs(fs[i].sim_t - fr[max(0, i0 - 3)].sim_t))
    png("screen_single.png", 640, 480, get_s(k))
    # The strip: P1 around the hit, frames every ~33 ms, from P1's view (split screen: the left half)
    idx = [i0 - 2, i0 - 1, i0, i0 + 1, i0 + 2, i0 + 4]
    f0 = get(i0)
    # Split screen draws a black divider down columns 319-320
    split = all(f0[(y * 640 + x) * 3:(y * 640 + x) * 3 + 3] == b"\0\0\0" for y in range(60, 420, 7) for x in (319, 320))
    vw = 320 if split else 640
    cw, ch, sc = 150, 96, 2
    W, H = cw * sc * len(idx), ch * sc
    strip = bytearray(W * H * 3)
    # Centred on P1 (the near player in P1's view, drawn red) at the hit
    red = [(p % 640, p // 640) for p in range(640 * 240, 640 * 480)
           if p % 640 < vw and f0[p * 3:p * 3 + 3] == b"\xff\x00\x00"]
    cx, cy = sum(x for x, _ in red) // len(red), sum(y for _, y in red) // len(red)
    x0 = max(0, min(vw - cw, cx - cw // 2 + (25 if j.ball_x > 0 else -25)))
    y0 = max(0, min(480 - ch, cy - ch // 2 - 10))
    for k, i in enumerate(idx):
        px = crop(get(i), x0, y0, cw, ch, sc)
        for y in range(H):
            strip[(y * W + k * cw * sc) * 3:(y * W + (k + 1) * cw * sc) * 3] = px[y * cw * sc * 3:(y + 1) * cw * sc * 3]
    png("contact_strip.png", W, H, strip)
    print(f"  screen: frame at {fr[max(0, i0 - 3)].sim_t:.0f} ms; strip: hit at {j.shot_t:.0f} ms, launch "
          f"{j.launch:+.1f} deg, frames {[round(fr[i].sim_t) for i in idx]}, crop x {x0} y {y0}")


def main():
    os.makedirs(OUT, exist_ok=True)
    only = set(sys.argv[1:])
    for f in (fig_system, fig_ble_packet, fig_face_mapping, fig_timing_angle, fig_percent_in, fig_judge_timeline,
              fig_turnaround, fig_swing_detect, fig_trajectory, fig_camera, fig_calibration, fig_frames):
        if not only or f.__name__[4:] in only:
            f()


if __name__ == "__main__":
    main()
# ################### END AI-GENERATED CODE ###################
