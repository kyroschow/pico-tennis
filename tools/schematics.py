#!/usr/bin/env python3
"""
Schematics of the hardware outside the Picos, for the report's appendix
(site/report/img/schematic_remote.svg and schematic_console.svg):

    python3 tools/schematics.py

Drawn from the pin assignments in the firmware (remote/remote.c,
remote/mpu6050.h, console/console.c, console/sound.c, console/VGA/). Parts
the firmware can't tell us (the haptic driver transistor, its resistor, the
flyback diode, the battery) are drawn as generic symbols marked "confirm".
Each Pico is a block showing only the pins used: GPIO name, physical pin in
parentheses.
"""

# AI-GENERATED CODE LABELLING: this whole file was written by Claude Code
# (Anthropic, Claude Opus 5.5) on 2026-12-12.
# ################## BEGIN AI-GENERATED CODE ##################
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "site", "report", "img")

# Palette and text from tools/site_figures.py's STYLE (copied, not imported),
# plus wire, symbol and "confirm" colours for both modes
STYLE = """<style>
.bg{fill:#ffffff}.grid{stroke:#e6e6e6}.axis{stroke:#c9c9c9}.t1{fill:#191919}.t2{fill:#666666}
.s1{stroke:#257de0}.s2{stroke:#f47230}.s3{stroke:#00b894}.f1{fill:#257de0}.f2{fill:#f47230}.f3{fill:#00b894}
.band{fill:rgba(37,125,224,0.10)}.warn{fill:rgba(236,70,71,0.08)}.ring{stroke:#ffffff}
.box{fill:#f6f6f6;stroke:#c9c9c9}
.w{stroke:#191919;fill:none;stroke-width:1.6;stroke-linecap:round;stroke-linejoin:round}
.dot{fill:#191919}.cf{fill:#b3361b}.cw{stroke:#b3361b;fill:none;stroke-width:1.6;stroke-dasharray:5 3}
.pico{fill:#257de0;fill-opacity:0.07;stroke:#257de0}
@media (prefers-color-scheme: dark){.bg{fill:#191919}.grid{stroke:#2a2a2a}.axis{stroke:#444444}.t1{fill:#efefef}
.t2{fill:#9c9c9c}.s1{stroke:#338ced}.s2{stroke:#e76624}.s3{stroke:#00a888}.f1{fill:#338ced}.f2{fill:#e76624}
.f3{fill:#00a888}.band{fill:rgba(51,140,237,0.16)}.warn{fill:rgba(235,98,99,0.12)}.ring{stroke:#191919}
.box{fill:#111111;stroke:#444444}
.w{stroke:#efefef}.dot{fill:#efefef}.cf{fill:#ff8f6b}.cw{stroke:#ff8f6b}
.pico{fill:#338ced;fill-opacity:0.14;stroke:#338ced}}
text{font-family:-apple-system,system-ui,'Segoe UI',sans-serif;font-size:13px}
.small{font-size:12px}.big{font-size:15px;font-weight:600}.hd{font-size:13px;font-weight:600}
</style>"""


def esc(s):
    return str(s).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


class Sheet:
    """An SVG schematic: blocks with pins, wires and a few symbols"""

    def __init__(self, w, h):
        self.w, self.h = w, h
        self.parts = [f'<rect class="bg" width="{w}" height="{h}" rx="8"/>']

    def add(self, s):
        self.parts.append(s)

    def text(self, x, y, s, cls="t1 small", anchor="start"):
        self.add(f'<text class="{cls}" x="{x}" y="{y}" text-anchor="{anchor}">{esc(s)}</text>')

    def wire(self, *pts, cls="w"):
        d = " ".join(f"{'M' if i == 0 else 'L'}{x},{y}" for i, (x, y) in enumerate(pts))
        self.add(f'<path class="{cls}" d="{d}"/>')

    def dot(self, x, y):
        self.add(f'<circle class="dot" cx="{x}" cy="{y}" r="3"/>')

    def block(self, x, y, w, h, title, cls="box", title_cls="t1 hd"):
        self.add(f'<rect class="{cls}" x="{x}" y="{y}" width="{w}" height="{h}" rx="4" stroke-width="1.4"/>')
        self.text(x, y - 8, title, title_cls)

    def pin_l(self, x, y, name, num=None):
        """A pin on a block's left edge at (x, y): name inside, physical pin number after it"""
        self.text(x + 8, y + 4, name + (f" ({num})" if num else ""))

    def pin_r(self, x, y, name, num=None):
        self.text(x - 8, y + 4, name + (f" ({num})" if num else ""), anchor="end")

    def gnd(self, x, y):
        """Ground symbol hanging from (x, y)"""
        self.wire((x, y), (x, y + 10))
        for i, half in enumerate((9, 6, 3)):
            yy = y + 10 + i * 4
            self.wire((x - half, yy), (x + half, yy))

    def resistor_h(self, x1, x2, y, label, cls="w", label_cls="t2 small"):
        """Zigzag resistor from x1 to x2, 6 peaks in the middle 30 px, value above"""
        m = (x1 + x2) / 2
        a, b = m - 15, m + 15
        pts = [(x1, y), (a, y)]
        for i in range(6):
            pts.append((a + 2.5 + i * 5, y + (-5 if i % 2 == 0 else 5)))
        pts += [(b, y), (x2, y)]
        self.wire(*pts, cls=cls)
        self.text(m, y - 9, label, label_cls, "middle")

    def button_h(self, x1, x2, y):
        """Normally open pushbutton between x1 and x2"""
        a, b = x1 + 10, x2 - 10
        self.wire((x1, y), (a - 3, y))
        self.wire((b + 3, y), (x2, y))
        for cx in (a, b):
            self.add(f'<circle cx="{cx}" cy="{y}" r="3" class="w"/>')
        self.wire((a - 3, y - 9), (b + 3, y - 9))
        m = (a + b) / 2
        self.wire((m, y - 9), (m, y - 19))
        self.wire((m - 6, y - 19), (m + 6, y - 19))

    def npn(self, cx, cy, cls="w"):
        """Generic NPN in a circle; returns (base, collector, emitter) terminals"""
        self.add(f'<circle class="{cls}" cx="{cx}" cy="{cy}" r="20"/>')
        bx = cx - 6
        self.wire((bx, cy - 11), (bx, cy + 11), cls=cls)
        self.wire((cx - 26, cy), (bx, cy), cls=cls)
        self.wire((bx, cy - 5), (cx + 8, cy - 15), (cx + 8, cy - 26), cls=cls)
        self.wire((bx, cy + 5), (cx + 8, cy + 15), (cx + 8, cy + 26), cls=cls)
        # Emitter arrow, pointing out
        self.add(f'<path d="M{cx + 8},{cy + 15} l-8,-1 l4,-6 z" class="{"cf" if cls == "cw" else "dot"}"/>')
        return (cx - 26, cy), (cx + 8, cy - 26), (cx + 8, cy + 26)

    def motor(self, cx, cy, r=15):
        self.add(f'<circle class="w" cx="{cx}" cy="{cy}" r="{r}"/>')
        self.text(cx, cy + 5, "M", "t1 hd", "middle")

    def diode_up(self, x, y1, y2, cls="cw"):
        """Diode from y2 (anode, bottom) to y1 (cathode, top), 16 px body"""
        m = (y1 + y2) / 2
        self.wire((x, y2), (x, m + 7), cls=cls)
        self.wire((x, m - 7), (x, y1), cls=cls)
        self.add(f'<path class="{cls}" style="stroke-dasharray:none" '
                 f'd="M{x - 7},{m + 7} L{x + 7},{m + 7} L{x},{m - 6} Z M{x - 7},{m - 7} L{x + 7},{m - 7}"/>')

    def battery_v(self, x, y1, y2, cls="w"):
        """Two-cell battery from y1 (+, top) to y2 (-, bottom)"""
        m = (y1 + y2) / 2
        plates = [(m - 12, 14, 1.6), (m - 6, 7, 3), (m + 3, 14, 1.6), (m + 9, 7, 3)]
        self.wire((x, y1), (x, m - 12), cls=cls)
        self.wire((x, m + 9), (x, y2), cls=cls)
        for yy, half, sw in plates:
            self.add(f'<path class="{cls}" style="stroke-width:{sw};stroke-dasharray:none" '
                     f'd="M{x - half},{yy} L{x + half},{yy}"/>')
        self.text(x - 20, m - 14, "+", "t1 small", "middle")

    def supply(self, x, y):
        """Supply rail terminal (a bar) at the top of a wire from (x, y)"""
        self.wire((x - 9, y), (x + 9, y))

    def nc(self, x, y):
        self.wire((x - 4, y - 4), (x + 4, y + 4))
        self.wire((x - 4, y + 4), (x + 4, y - 4))

    def save(self, name, title, desc):
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {self.w} {self.h}" role="img" '
               f'aria-label="{esc(title)}"><title>{esc(title)}</title><desc>{esc(desc)}</desc>{STYLE}'
               + "".join(self.parts) + "</svg>")
        with open(os.path.join(OUT, name), "w") as f:
            f.write(svg)
        print("schematics:", name)


def remote():
    s = Sheet(760, 480)
    s.text(16, 26, "Remote (one per player): Raspberry Pi Pico W", "t1 big")

    # Pico W block: pins used (physical pin numbers from the Pico W pinout)
    px, py, pw, ph = 220, 78, 150, 350
    R = px + pw
    s.block(px, py, pw, ph, "U1 Raspberry Pi Pico W (RP2040)", "pico")
    y_vsys, y_gndl = 120, 220
    s.pin_l(px, y_vsys, "VSYS", 39)
    s.pin_l(px, y_gndl, "GND")
    y_sda, y_scl, y_vcc, y_gnd = 110, 135, 160, 185
    y_btn, y_hap = 270, 390
    s.pin_r(R, y_sda, "GP8", 11)
    s.pin_r(R, y_scl, "GP9", 12)
    s.pin_r(R, y_vcc, "GP10", 14)
    s.pin_r(R, y_gnd, "GND")
    s.pin_r(R, y_btn, "GP15", 20)
    s.pin_r(R, y_hap, "GP14", 19)

    # MPU6050 breakout on I2C0
    mx, mw = 540, 140
    s.block(mx, 90, mw, 112, "U2 MPU6050 breakout")
    for y, name in ((y_sda, "SDA"), (y_scl, "SCL"), (y_vcc, "VCC"), (y_gnd, "GND")):
        s.wire((R, y), (mx, y))
        s.pin_l(mx, y, name)
    s.text(mx, 222, "I2C0, 400 kHz, internal pull-ups", "t2 small")
    s.text(mx, 238, "GP10 high powers the IMU", "t2 small")

    # Serve button to ground, internal pull-up
    s.wire((R, y_btn), (425, y_btn))
    s.button_h(425, 485, y_btn)
    s.wire((485, y_btn), (505, y_btn))
    s.gnd(505, y_btn)
    s.text(455, y_btn - 44, "S1 serve button", "t1 small", "middle")
    s.text(455, y_btn - 28, "12 mm tactile, active low", "t2 small", "middle")

    # Haptic motor driver: GP14 high turns the transistor on
    qx, qy = 580, y_hap
    base, coll, emit = s.npn(qx, qy, cls="cw")
    s.wire((R, y_hap), (418, y_hap))
    s.resistor_h(418, 478, y_hap, "R1 (confirm value)", cls="cw", label_cls="cf small")
    s.wire((478, y_hap), base)
    s.text(qx + 30, qy - 8, "Q1 NPN or N-MOSFET", "cf small")
    s.text(qx + 30, qy + 8, "(confirm part)", "cf small")
    s.gnd(emit[0], emit[1])
    cx = coll[0]
    my = 318
    s.motor(cx, my)
    s.wire((cx, my + 15), coll)
    top = 282
    s.wire((cx, my - 15), (cx, top))
    s.supply(cx, top)
    s.text(cx + 16, top - 2, "+V supply", "cf small")
    s.text(cx + 16, top + 13, "(VSYS or 3V3? confirm)", "cf small")
    s.text(cx + 22, my - 2, "M1 vibration motor", "t1 small")
    s.text(cx + 22, my + 13, "Adafruit 1201", "t2 small")
    # Flyback diode across the motor, cathode to +V
    dx = cx - 46
    n_top, n_bot = my - 26, my + 26
    s.wire((cx, n_top), (dx, n_top), cls="cw")
    s.wire((cx, n_bot), (dx, n_bot), cls="cw")
    s.dot(cx, n_top)
    s.dot(cx, n_bot)
    s.diode_up(dx, n_top, n_bot)
    s.text(dx - 10, my - 2, "D1 flyback", "cf small", "end")
    s.text(dx - 10, my + 13, "(confirm fitted)", "cf small", "end")

    # Battery to VSYS
    bx = 92
    s.wire((px, y_vsys), (bx, y_vsys))
    s.battery_v(bx, y_vsys, 190)
    s.gnd(bx, 190)
    s.text(bx + 20, 152, "BT1 battery", "cf small")
    s.text(bx + 20, 167, "(confirm type,", "cf small")
    s.text(bx + 20, 182, "voltage, VSYS)", "cf small")
    s.wire((px, y_gndl), (180, y_gndl))
    s.gnd(180, y_gndl)

    s.text(16, 462, "Common ground. Not drawn: GP2 (IMU ISR timing, scope), GP0/1 (UART debug), "
           "USB (programming).", "t2 small")
    s.save("schematic_remote.svg", "Remote schematic: Pico W, MPU6050, serve button, haptic motor driver, battery",
           "Pico W GP8 and GP9 to MPU6050 SDA and SCL on I2C0; GP10 powers the MPU6050; GP15 to a pushbutton "
           "to ground with the internal pull-up; GP14 through a resistor to a transistor that switches the "
           "vibration motor; battery to VSYS. Parts marked confirm are not known from the firmware.")


def console():
    s = Sheet(760, 500)
    s.text(16, 26, "Console: Raspberry Pi Pico 2 W", "t1 big")

    px, py, pw, ph = 270, 78, 200, 302
    R = px + pw
    s.block(px, py, pw, ph, "U2 Raspberry Pi Pico 2 W (RP2350)", "pico")
    s.text(px + pw / 2, py + ph - 12, "powered over USB (confirm)", "cf small", "middle")

    # MCP4822 on SPI0 (channel B drives the jack; LDAC is not driven by firmware)
    y_vdd, y_cs, y_sck, y_sdi, y_vss = 130, 160, 190, 220, 250
    s.pin_l(px, y_vdd, "3V3(OUT)", 36)
    s.pin_l(px, y_cs, "GP5", 7)
    s.pin_l(px, y_sck, "GP6", 9)
    s.pin_l(px, y_sdi, "GP7", 10)
    s.pin_l(px, y_vss, "GND")
    dx, dw = 70, 130
    D = dx + dw
    s.block(dx, 100, dw, 180, "U1 MCP4822 DAC")
    for y, name, num in ((y_vdd, "VDD", 1), (y_cs, "CS", 2), (y_sck, "SCK", 3), (y_sdi, "SDI", 4),
                         (y_vss, "VSS", 7)):
        s.wire((D, y), (px, y))
        s.pin_r(D, y, name, num)
    y_vb, y_va = 175, 235
    s.pin_l(dx, y_vb, "VOUTB", 6)
    s.pin_l(dx, y_va, "VOUTA", 8)
    s.wire((dx, y_va), (dx - 18, y_va))
    s.nc(dx - 18, y_va)
    s.text(dx - 18, y_va - 9, "nc", "t2 small", "middle")
    # LDAC tied low on the bottom edge
    lx = dx + 60
    s.text(lx, 272, "LDAC (5)", "t1 small", "middle")
    s.wire((lx, 280), (lx, 296))
    s.gnd(lx, 296)

    # 3.5 mm jack: VOUTB to tip, sleeve to ground
    jx, jy, jw, jh = 70, 380, 130, 82
    s.block(jx, jy, jw, jh, "J1 3.5 mm audio jack")
    y_t, y_r, y_s = jy + 20, jy + 42, jy + 64
    s.pin_l(jx, y_t, "T  tip")
    s.pin_l(jx, y_r, "R  ring")
    s.pin_l(jx, y_s, "S  sleeve")
    s.wire((dx, y_vb), (34, y_vb), (34, y_t), (jx, y_t))
    s.wire((jx, y_s), (50, y_s))
    s.gnd(50, y_s)
    s.text(jx + jw + 10, y_t + 4, "to powered speaker", "t2 small")
    s.text(jx + jw + 10, y_r + 4, "ring: tied to tip? (confirm)", "cf small")

    # VGA: sync direct, colours through series resistors (green is two bits)
    y_hs, y_vs, y_g0, y_g1, y_b, y_r1, y_gnd = 110, 140, 180, 210, 250, 290, 340
    s.pin_r(R, y_hs, "GP16", 21)
    s.pin_r(R, y_vs, "GP17", 22)
    s.pin_r(R, y_g0, "GP18", 24)
    s.pin_r(R, y_g1, "GP19", 25)
    s.pin_r(R, y_b, "GP20", 26)
    s.pin_r(R, y_r1, "GP21", 27)
    s.pin_r(R, y_gnd, "GND")
    vx, vw = 616, 128
    s.block(vx, 90, vw, 270, "J2 VGA (DE-15)")
    s.text(vx + vw / 2, 378, "to monitor", "t2 small", "middle")
    rl, rr, jn = 500, 560, 588
    s.wire((R, y_hs), (vx, y_hs))
    s.wire((R, y_vs), (vx, y_vs))
    s.wire((R, y_g0), (rl, y_g0))
    s.resistor_h(rl, rr, y_g0, "470 Ω")
    s.wire((rr, y_g0), (jn, y_g0), (jn, y_g1))
    s.wire((R, y_g1), (rl, y_g1))
    s.resistor_h(rl, rr, y_g1, "330 Ω")
    s.wire((rr, y_g1), (vx, y_g1))
    s.dot(jn, y_g1)
    for y in (y_b, y_r1):
        s.wire((R, y), (rl, y))
        s.resistor_h(rl, rr, y, "330 Ω")
        s.wire((rr, y), (vx, y))
    s.wire((R, y_gnd), (vx, y_gnd))
    for y, name in ((y_hs, "13 HSYNC"), (y_vs, "14 VSYNC"), (y_g1, "2 GREEN"), (y_b, "3 BLUE"),
                    (y_r1, "1 RED"), (y_gnd, "5–8, 10 GND")):
        s.pin_l(vx, y, name)

    s.text(16, 486, "Common ground. Not drawn: GP2/GP3 (scope timing), GP0/1 (UART debug), "
           "GP4 (SPI0 RX, unused).", "t2 small")
    s.save("schematic_console.svg", "Console schematic: Pico 2 W, VGA resistor network, MCP4822 DAC, audio jack",
           "Pico 2 W GP16 and GP17 to VGA HSYNC and VSYNC; GP18 through 470 ohms and GP19 through 330 ohms to "
           "VGA green; GP20 and GP21 through 330 ohms to blue and red; GP5, GP6 and GP7 to the MCP4822's CS, "
           "SCK and SDI; the DAC's VOUTB to the audio jack's tip.")


def main():
    os.makedirs(OUT, exist_ok=True)
    remote()
    console()


if __name__ == "__main__":
    main()
# ################### END AI-GENERATED CODE ###################
