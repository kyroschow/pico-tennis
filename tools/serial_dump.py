#!/usr/bin/env python3
"""
ECE 5730 Final Project: read the tennis console's USB serial stream and print
every message, to test the console before the web page exists.

Sends a PING every second and prints the round-trip time. With
--haptic-on-swing, it answers every swing with a HAPTIC command to that
player's remote, which exercises the whole loop: remote -> console -> here ->
console -> remote.

Usage:
    python3 -m pip install pyserial
    python3 tools/serial_dump.py /dev/cu.usbmodemXXXX [--haptic-on-swing]

Close any other serial monitor first; only one program can hold the port.
The message layouts mirror firmware/common/web_proto.h and firmware/common/tennis_net.h.

AI-GENERATED CODE LABELLING: this whole file was written by Claude Code
(Anthropic, Claude Opus 5.5) on 2026-11-12, following PLAN.md.
"""
# ################## BEGIN AI-GENERATED CODE ##################
import argparse
import struct
import time

PROTO_VERSION = 2
MSG_REMOTE_PKT, MSG_PONG, MSG_LOG = 0x01, 0x02, 0x03
MSG_PING, MSG_HAPTIC = 0x81, 0x82
PKT_NAMES = {1: "heartbeat", 2: "swing", 3: "button", 10: "haptic"}

# web_remote_pkt_t: console_ms, then tennis_pkt_t (magic, type, player, seq,
# remote_ms, peak_dps, duration_ms, pitch_cdeg, roll_cdeg, aim_dps, peak_mg),
# little-endian
REMOTE_PKT = struct.Struct("<IBBBBIhHhhhH")
assert REMOTE_PKT.size == 24


def crc16(data: bytes) -> int:
    """CRC-16/CCITT-FALSE, as crc16_ccitt() in cobs.c. crc16(b"123456789") == 0x29B1."""
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def cobs_encode(raw: bytes) -> bytes:
    """COBS-encode raw (at most 254 bytes) and append the 0x00 delimiter."""
    out = bytearray([0])
    code_idx, code = 0, 1
    for b in raw:
        if b == 0:
            out[code_idx] = code
            code_idx = len(out)
            out.append(0)
            code = 1
        else:
            out.append(b)
            code += 1
    out[code_idx] = code
    out.append(0)
    return bytes(out)


def cobs_decode(enc: bytes):
    """Decode one message (without its delimiter). Returns None if malformed."""
    out = bytearray()
    i = 0
    while i < len(enc):
        code = enc[i]
        i += 1
        if code == 0 or i + code - 1 > len(enc):
            return None
        out += enc[i:i + code - 1]
        i += code - 1
        if code != 0xFF and i < len(enc):
            out.append(0)
    return bytes(out)


def make_message(msg_type: int, payload: bytes = b"") -> bytes:
    env = bytes([PROTO_VERSION, msg_type]) + payload
    return cobs_encode(env + struct.pack("<H", crc16(env)))


def parse_message(enc: bytes):
    """Returns (type, payload). Raises ValueError on a bad message."""
    env = cobs_decode(enc)
    if env is None or len(env) < 4:
        raise ValueError("bad COBS")
    if struct.unpack("<H", env[-2:])[0] != crc16(env[:-2]):
        raise ValueError("bad CRC")
    if env[0] != PROTO_VERSION:
        raise ValueError(f"protocol v{env[0]}, expected v{PROTO_VERSION}")
    return env[1], env[2:-2]


def main():
    import serial  # pyserial; imported here so the functions above work without it

    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("port", help="e.g. /dev/tty.usbmodem1101 or COM5")
    ap.add_argument("--haptic-on-swing", action="store_true",
                    help="send a 80 ms HAPTIC to each remote that swings")
    args = ap.parse_args()

    # The baud rate is ignored for USB serial; pyserial asserts DTR on open,
    # which is what makes the console start sending
    port = serial.Serial(args.port, 115200, timeout=0.05)
    t0 = time.monotonic()
    now_ms = lambda: int((time.monotonic() - t0) * 1000) & 0xFFFFFFFF
    buf = bytearray()
    # The first message may be the tail of one sent before we opened the port;
    # a failure before the first good message is that partial, not an error
    seen_valid = False
    next_ping = 0.0
    bad = 0

    while True:
        if time.monotonic() >= next_ping:
            port.write(make_message(MSG_PING, struct.pack("<I", now_ms())))
            next_ping = time.monotonic() + 1.0

        for b in port.read(256):
            if b != 0:
                buf.append(b)
                continue
            if buf:
                try:
                    msg_type, payload = parse_message(bytes(buf))
                except ValueError as e:
                    if seen_valid:
                        bad += 1
                        print(f"!! {e} ({bad} bad so far)")
                else:
                    seen_valid = True
                    handle(port, msg_type, payload, now_ms, args.haptic_on_swing)
            buf.clear()


def handle(port, msg_type, payload, now_ms, haptic_on_swing):
    if msg_type == MSG_REMOTE_PKT and len(payload) == REMOTE_PKT.size:
        (console_ms, magic, ptype, player, seq, remote_ms,
         peak_dps, duration_ms, pitch_cdeg, roll_cdeg, aim_dps, peak_mg) = REMOTE_PKT.unpack(payload)
        name = PKT_NAMES.get(ptype, f"type {ptype}")
        line = f"[{console_ms:>9} ms] P{player} {name:<9} seq {seq:>3}"
        if ptype == 2:
            line += f"  {peak_dps:5d} dps ({peak_mg / 1000:.2f} g)  gyro X {aim_dps:+5d}  {duration_ms} ms"
        line += f"  pitch {pitch_cdeg / 100:+7.2f}  roll {roll_cdeg / 100:+7.2f}"
        print(line)
        if ptype == 2 and haptic_on_swing:
            port.write(make_message(MSG_HAPTIC, struct.pack("<BBH", player, 0, 80)))
    elif msg_type == MSG_PONG and len(payload) == 8:
        browser_ms, console_ms = struct.unpack("<II", payload)
        print(f"pong: round trip {(now_ms() - browser_ms) & 0xFFFFFFFF} ms (console clock {console_ms} ms)")
    elif msg_type == MSG_LOG:
        print(f"log: {payload.decode('utf-8', 'replace')}")
    else:
        print(f"type 0x{msg_type:02x}, {len(payload)} bytes: {payload.hex(' ')}")


if __name__ == "__main__":
    main()
# ################### END AI-GENERATED CODE ###################
