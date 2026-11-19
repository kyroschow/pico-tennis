// The same test vectors as the firmware's PLAN.md, checked there against
// common/cobs.c and tools/serial_dump.py.

import { describe, expect, it } from 'vitest';
import {
  FrameSplitter, MSG, PKT, cobsDecode, cobsEncode, crc16, decodeRemotePkt,
  encodeHaptic, encodePing, parseEnvelope,
} from '../src/protocol';

const hex = (s: string): Uint8Array => new Uint8Array(s.trim().split(/\s+/).map((b) => parseInt(b, 16)));
const toHex = (b: Uint8Array): string => Array.from(b, (x) => x.toString(16).padStart(2, '0')).join(' ');
const withoutDelimiter = (wire: Uint8Array): Uint8Array => wire.subarray(0, wire.length - 1);

const SWING_WIRE = hex('06 02 01 40 e2 01 08 7e 02 02 07 9f 86 01 03 d2 04 01 0b 6a ff 94 11 5c fe 1c 0c 70 b1 00');

describe('CRC-16/CCITT-FALSE', () => {
  it('matches the standard check value', () => {
    expect(crc16(new TextEncoder().encode('123456789'))).toBe(0x29b1);
  });
});

describe('COBS', () => {
  it('encodes the classic example', () => {
    expect(toHex(cobsEncode(hex('11 00 22')))).toBe('02 11 02 22 00');
  });

  it('round-trips every length from 0 to 254, with and without zeros', () => {
    for (let len = 0; len <= 254; len++) {
      for (const fill of [(i: number) => (i % 7 === 3 ? 0 : i + 1), () => 0, (i: number) => (i % 255) + 1]) {
        const raw = Uint8Array.from({ length: len }, (_, i) => fill(i) & 0xff);
        const wire = cobsEncode(raw);
        expect(wire[wire.length - 1]).toBe(0);
        expect(withoutDelimiter(wire).includes(0)).toBe(false);
        expect(toHex(cobsDecode(withoutDelimiter(wire))!)).toBe(toHex(raw));
      }
    }
  });

  it('rejects malformed input', () => {
    expect(cobsDecode(hex('05 11 22'))).toBeNull();   // code runs past the end
    expect(cobsDecode(hex('00 11'))).toBeNull();      // a zero code byte
  });
});

describe('messages', () => {
  it('encodes PING exactly as the worked example', () => {
    expect(toHex(encodePing(256))).toBe('03 02 81 02 01 01 03 e1 3a 00');
  });

  it('encodes HAPTIC exactly as the firmware test vector', () => {
    expect(toHex(encodeHaptic(1, 80))).toBe('04 02 82 01 02 50 03 08 9b 00');
  });

  it('decodes the REMOTE_PKT test vector', () => {
    const msg = parseEnvelope(withoutDelimiter(SWING_WIRE));
    expect(msg.ok).toBe(true);
    if (!msg.ok) return;
    expect(msg.type).toBe(MSG.REMOTE_PKT);
    expect(msg.payloadLength).toBe(24);
    expect(decodeRemotePkt(msg.dv)).toEqual({
      consoleMs: 123456, type: PKT.SWING, player: 2, seq: 7, remoteMs: 99999,
      peakDps: 1234, durationMs: 0, pitchDeg: -1.5, rollDeg: 45, aimDps: -420, peakG: 3.1,
    });
  });

  it('rejects a flipped bit (CRC) and another protocol version', () => {
    const env = cobsDecode(withoutDelimiter(SWING_WIRE))!;
    const flipped = env.slice();
    flipped[10] ^= 0x01;
    expect(parseEnvelope(withoutDelimiter(cobsEncode(flipped)))).toEqual({ ok: false, error: 'crc' });

    const v3 = env.slice();
    v3[0] = 3;
    const crc = crc16(v3.subarray(0, v3.length - 2));
    v3[v3.length - 2] = crc & 0xff;
    v3[v3.length - 1] = crc >> 8;
    expect(parseEnvelope(withoutDelimiter(cobsEncode(v3)))).toEqual({ ok: false, error: 'version', version: 3 });
  });
});

describe('FrameSplitter', () => {
  it('splits at any chunking', () => {
    const stream = new Uint8Array([...SWING_WIRE, ...encodePing(256), ...SWING_WIRE]);
    for (const chunkSize of [1, 2, 3, 7, 64, stream.length]) {
      const splitter = new FrameSplitter();
      const frames: Uint8Array[] = [];
      for (let i = 0; i < stream.length; i += chunkSize) frames.push(...splitter.push(stream.subarray(i, i + chunkSize)));
      expect(frames.map((f) => parseEnvelope(f).ok)).toEqual([true, true, true]);
    }
  });

  it('keeps a whole first message (the console says hello right after the port opens)', () => {
    const frames = new FrameSplitter().push(SWING_WIRE);
    expect(frames).toHaveLength(1);
    expect(parseEnvelope(frames[0]).ok).toBe(true);
  });

  it('returns a partial first message, which the CRC then rejects', () => {
    // Joined mid-message: the tail of a swing message, then a whole one
    const frames = new FrameSplitter().push(new Uint8Array([...SWING_WIRE.subarray(5), ...SWING_WIRE]));
    expect(frames.map((f) => parseEnvelope(f).ok)).toEqual([false, true]);
  });
});
