#!/usr/bin/env python3
"""
Measure a remote's accelerometer offset and scale, for
firmware/remote/accel_cal.h.

Plug the remote into the laptop (close the IMU dashboard and any serial
monitor), then:

    python3 tools/accel_cal.py /dev/cu.usbmodemXXXX

Hold the racket still, about 2 s at a time, in six orientations: each board
axis pointing up, then down. With the boards as mounted (board +x along the
handle toward the head, +z out of the front face, +y across the face):
  - head up (+x), and head down (-x)
  - lying flat, front face up (+z), and front face down (-z)
  - on its edge, each edge up in turn (+y, -y)
It records a pose by itself whenever the racket is still with a new axis
pointing up or down (it doesn't need to be exact), prints the fit once it has
all six, and the lines to paste into accel_cal.h. No extra packages.

  --save FILE   also write the six poses' mean readings (JSON) to FILE
  --fit FILE    fit poses saved earlier, without a remote
"""

# AI-GENERATED CODE LABELLING: this whole file was written by Claude Code
# (Anthropic, Claude Opus 5.5) on 2026-12-09.
# ################## BEGIN AI-GENERATED CODE ##################
import json
import math
import os
import select
import signal
import sys
import termios
import time

WINDOW = 500            # samples per stillness check: 1 s at the stream's 500 Hz
STILL_ACCEL_MG = 60     # each accel axis within this band over the window
STILL_GYRO_DPS = 4.0    # |gyro| mean under this (a hand-held racket is fine)
DOMINANT = 0.85         # an axis is "up or down" when it carries this much of |a|
TIMEOUT_S = 300
FACES = [(axis, sign) for axis in range(3) for sign in (1, -1)]
AXIS = "xyz"


def face_name(face):
    axis, sign = face
    return f"{'+' if sign > 0 else '-'}{AXIS[axis]} up"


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

    def samples(self):
        """Raw samples as (ax, ay, az in mg, gx, gy, gz in 0.1 deg/s), forever;
        None after each read with no sample in it (so the caller can time out)"""
        while True:
            r, _, _ = select.select([self.fd], [], [], 0.2)
            if not r:
                yield None
                continue
            try:
                self.buf += os.read(self.fd, 4096)
            except BlockingIOError:
                continue
            *done, self.buf = self.buf.split(b"\n")
            if not any(b"$I" in raw for raw in done):
                yield None
            for raw in done:
                line = raw.decode(errors="replace")
                at = line.find("$")
                if at < 0:
                    continue
                f = line[at:].strip().split(",")
                try:
                    if f[0] == "$I" and len(f) == 8:
                        yield [int(v) for v in f[2:8]]
                    elif f[0] == "$C" and len(f) >= 2:
                        self.player = int(f[1])
                except ValueError:
                    pass


def capture(remote):
    """The mean reading (g) of a still window for each of the six faces"""
    poses = {}
    window = []
    end = time.time() + TIMEOUT_S
    print("Hold the racket still in each orientation (about 2 s each):", flush=True)
    for face in FACES:
        print(f"  waiting: {face_name(face)}", flush=True)
    started = time.time()
    count = 0
    for s in remote.samples():
        if count == 0 and time.time() - started > 5:
            raise SystemExit("No IMU samples from the remote in 5 s: is this a remote's port, running "
                             "tennis_remote, with its IMU answering? (Its log says |a| and gyro X: if they don't "
                             "change, the IMU is stuck.)")
        if time.time() > end:
            missing = ", ".join(face_name(f) for f in FACES if f not in poses)
            raise SystemExit(f"Timed out; still missing: {missing}")
        if s is None:
            continue
        count += 1
        if count == 1:
            print("  (receiving the remote's samples)", flush=True)
        window.append(s)
        if len(window) < WINDOW:
            continue
        acc = [[w[i] for w in window] for i in range(3)]
        spread = max(max(a) - min(a) for a in acc)
        gyro = sum(math.sqrt(sum((w[3 + i] / 10) ** 2 for i in range(3))) for w in window) / len(window)
        mean = [sum(a) / len(a) / 1000 for a in acc]
        window = window[WINDOW // 5:]   # slide by 0.2 s
        if spread > STILL_ACCEL_MG or gyro > STILL_GYRO_DPS:
            continue
        norm = math.sqrt(sum(m * m for m in mean))
        axis = max(range(3), key=lambda i: abs(mean[i]))
        if abs(mean[axis]) < DOMINANT * norm:
            continue
        face = (axis, 1 if mean[axis] > 0 else -1)
        if face in poses:
            continue
        poses[face] = mean
        left = len(FACES) - len(poses)
        print(f"  got {face_name(face)}: ({mean[0]:+.3f}, {mean[1]:+.3f}, {mean[2]:+.3f}) g, |a| {norm:.3f}"
              f"{'' if left == 0 else f'; {left} to go'}", flush=True)
        if left == 0:
            return [poses[f] for f in FACES]


def solve(m, v):
    """Solve m x = v (small, dense) by Gaussian elimination with pivoting"""
    n = len(v)
    a = [row[:] + [v[i]] for i, row in enumerate(m)]
    for c in range(n):
        p = max(range(c, n), key=lambda r: abs(a[r][c]))
        a[c], a[p] = a[p], a[c]
        for r in range(n):
            if r != c:
                k = a[r][c] / a[c][c]
                for j in range(c, n + 1):
                    a[r][j] -= k * a[c][j]
    return [a[i][n] / a[i][i] for i in range(n)]


def fit(poses):
    """Offset and scale per axis so |(a - offset) * scale| = 1 for every pose (Gauss-Newton)"""
    off = [0.0, 0.0, 0.0]
    scale = [1.0, 1.0, 1.0]
    for _ in range(50):
        jtj = [[0.0] * 6 for _ in range(6)]
        jtr = [0.0] * 6
        for a in poses:
            u = [(a[i] - off[i]) * scale[i] for i in range(3)]
            r = sum(x * x for x in u) - 1
            j = [-2 * u[i] * scale[i] for i in range(3)] + [2 * u[i] * (a[i] - off[i]) for i in range(3)]
            for p in range(6):
                jtr[p] += j[p] * r
                for q in range(6):
                    jtj[p][q] += j[p] * j[q]
        step = solve(jtj, [-x for x in jtr])
        for i in range(3):
            off[i] += step[i]
            scale[i] += step[3 + i]
        if max(abs(x) for x in step) < 1e-7:
            break
    return off, scale


def report(poses, player):
    off, scale = fit(poses)
    print("\nPer pose, |a| before -> after:")
    for face, a in zip(FACES, poses):
        before = math.sqrt(sum(x * x for x in a))
        after = math.sqrt(sum(((a[i] - off[i]) * scale[i]) ** 2 for i in range(3)))
        print(f"  {face_name(face):6s} {before:.3f} -> {after:.4f} g")
    print("Offset (g): " + ", ".join(f"{AXIS[i]} {off[i]:+.4f}" for i in range(3)))
    print("Scale:      " + ", ".join(f"{AXIS[i]} {scale[i]:.4f}" for i in range(3)))
    n = player or "N"
    print(f"\nPaste into firmware/remote/accel_cal.h:\n"
          f"#define ACCEL_OFFSET_P{n} {{ {off[0]:.4f}f, {off[1]:.4f}f, {off[2]:.4f}f }}\n"
          f"#define ACCEL_SCALE_P{n}  {{ {scale[0]:.4f}f, {scale[1]:.4f}f, {scale[2]:.4f}f }}", flush=True)


def on_term(signum, frame):
    raise KeyboardInterrupt


def main():
    signal.signal(signal.SIGTERM, on_term)
    args = sys.argv[1:]
    if len(args) == 2 and args[0] == "--fit":
        saved = json.load(open(args[1]))
        report(saved["poses"], saved.get("player"))
        return
    save = None
    if "--save" in args:
        i = args.index("--save")
        save = args[i + 1]
        del args[i:i + 2]
    if len(args) != 1:
        raise SystemExit(__doc__)
    remote = Remote(args[0])
    remote.send("lpf 0")    # raw samples
    remote.send("imu 1")
    try:
        poses = capture(remote)
    finally:
        remote.send("imu 0")
        remote.send("lpf 3")
    if save:
        json.dump({"player": remote.player, "poses": poses}, open(save, "w"))
    report(poses, remote.player)


if __name__ == "__main__":
    main()
# ################### END AI-GENERATED CODE ###################
