#!/usr/bin/env python3
"""
Measure how a remote's board sits in its racket handle, for
firmware/console/racket_mount.h (PLAN.md, "Racket tracking").

Plug the remote into the laptop (close the IMU dashboard and any serial
monitor), then:

    python3 tools/mount_cal.py /dev/cu.usbmodemXXXX

It asks for two still poses and averages the accelerometer over each (it reads
+1 g straight up):
  1. the racket standing on its butt cap, head up   -> the racket's long axis
  2. the racket lying flat, FRONT face up           -> the string normal
and prints the RACKET_MOUNT_Pn line to paste into racket_mount.h. No extra
packages: it talks to the port directly (macOS and Linux).
"""

# AI-GENERATED CODE LABELLING: this whole file was written by Claude Code
# (Anthropic, Claude Opus 5.5) on 2026-11-19.
# ################## BEGIN AI-GENERATED CODE ##################
import math
import os
import select
import sys
import termios
import time

AVERAGE_S = 1.5
MAX_SPREAD_G = 0.08       # the pose must be still: each axis within this band
RIGHT_ANGLE_TOL_DEG = 10  # the two poses must be 90 +/- this apart


class Remote:
    def __init__(self, path):
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        attrs = termios.tcgetattr(self.fd)
        attrs[3] &= ~(termios.ICANON | termios.ECHO)
        termios.tcsetattr(self.fd, termios.TCSANOW, attrs)
        self.buf = b""
        self.player = None

    def send(self, text):
        os.write(self.fd, text.encode() + b"\n")

    def lines(self, seconds):
        end = time.time() + seconds
        while time.time() < end:
            r, _, _ = select.select([self.fd], [], [], 0.1)
            if not r:
                continue
            try:
                self.buf += os.read(self.fd, 4096)
            except BlockingIOError:
                continue
            *done, self.buf = self.buf.split(b"\n")
            for raw in done:
                line = raw.decode(errors="replace")
                at = line.find("$")
                if at >= 0:
                    yield line[at:].strip()

    def accel(self, seconds):
        """Average low-passed accel (g) over `seconds`, and the largest spread of any axis."""
        samples = []
        for rec in self.lines(seconds):
            f = rec.split(",")
            if f[0] == "$I" and len(f) == 8:
                samples.append([int(v) / 1000 for v in f[2:5]])
            elif f[0] == "$C" and len(f) >= 2:
                self.player = int(f[1])
        if not samples:
            raise SystemExit("No IMU samples: is this a remote's port, running the tennis_remote firmware?")
        mean = [sum(s[i] for s in samples) / len(samples) for i in range(3)]
        spread = max(max(s[i] for s in samples) - min(s[i] for s in samples) for i in range(3))
        return mean, spread


def unit(v):
    n = math.sqrt(sum(c * c for c in v))
    return [c / n for c in v]


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def matrix_to_quat(m):
    """m[row][col], a rotation; returns (w, x, y, z)"""
    tr = m[0][0] + m[1][1] + m[2][2]
    if tr > 0:
        s = math.sqrt(tr + 1) * 2
        return (s / 4, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s)
    if m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1 + m[0][0] - m[1][1] - m[2][2]) * 2
        return ((m[2][1] - m[1][2]) / s, s / 4, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s)
    if m[1][1] > m[2][2]:
        s = math.sqrt(1 + m[1][1] - m[0][0] - m[2][2]) * 2
        return ((m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, s / 4, (m[1][2] + m[2][1]) / s)
    s = math.sqrt(1 + m[2][2] - m[0][0] - m[1][1]) * 2
    return ((m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, s / 4)


def still_pose(remote, prompt):
    while True:
        input(f"\n{prompt}\nHold it still and press Enter... ")
        mean, spread = remote.accel(AVERAGE_S)
        if spread <= MAX_SPREAD_G and abs(math.sqrt(dot(mean, mean)) - 1) < 0.1:
            print(f"  up, in board axes: ({mean[0]:+.3f}, {mean[1]:+.3f}, {mean[2]:+.3f}) g")
            return unit(mean)
        print(f"  It moved (spread {spread:.3f} g): try again.")


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    remote = Remote(sys.argv[1])
    remote.send("lpf 3")
    remote.send("imu 1")
    remote.accel(0.5)   # let the stream start
    y_r = still_pose(remote, "1. Stand the racket on its butt cap, head straight up.")
    z_r = still_pose(remote, "2. Lay the racket flat, FRONT face up.")
    remote.send("imu 0")

    angle = math.degrees(math.acos(max(-1, min(1, dot(y_r, z_r)))))
    if abs(angle - 90) > RIGHT_ANGLE_TOL_DEG:
        raise SystemExit(f"The two poses are {angle:.0f} degrees apart, not 90: redo them.")
    # Square up the normal against the long axis, then across = long x normal
    d = dot(z_r, y_r)
    z_r = unit([z_r[i] - d * y_r[i] for i in range(3)])
    x_r = cross(y_r, z_r)
    # Columns: the racket's x, y, z in board axes (racket -> board)
    m = [[x_r[r], y_r[r], z_r[r]] for r in range(3)]
    w, x, y, z = matrix_to_quat(m)
    n = remote.player or "N"
    print(f"\nPaste into firmware/console/racket_mount.h:\n"
          f"#define RACKET_MOUNT_P{n} {{ {w:.4f}f, {x:.4f}f, {y:.4f}f, {z:.4f}f }}")


if __name__ == "__main__":
    main()
# ################### END AI-GENERATED CODE ###################
