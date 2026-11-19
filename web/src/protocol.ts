// Messages between the page and the tennis console over USB serial.
//
// Mirrors firmware/common/web_proto.h and firmware/common/tennis_net.h. Change
// both sides in the same commit, and bump PROTO_VERSION whenever any layout
// changes.
//
// Every message is an envelope
//   [version][type][payload ...][CRC-16 lo][CRC-16 hi]
// COBS-encoded (no 0x00 inside) and followed by a single 0x00 delimiter.
//
//   type  direction        payload
//   0x01  console -> page  REMOTE_PKT  24 B: u32 console_ms + the remote's 20-byte packet
//   0x02  console -> page  PONG         8 B: u32 browser_ms (echoed), u32 console_ms
//   0x03  console -> page  LOG          0..200 B of text
//   0x81  page -> console  PING         4 B: u32 browser_ms
//   0x82  page -> console  HAPTIC       4 B: u8 player (1/2), u8 reserved, u16 duration_ms
//
// No DOM or Three.js in here, so it runs under Vitest in Node.

export const PROTO_VERSION = 2;
export const MAX_ENVELOPE = 254;

export const MSG = {
  REMOTE_PKT: 0x01,
  PONG: 0x02,
  LOG: 0x03,
  PING: 0x81,
  HAPTIC: 0x82,
} as const;

// tennis_pkt_t.type
export const PKT = {
  HEARTBEAT: 1,
  SWING: 2,
  BUTTON: 3,
  HAPTIC: 10,
} as const;

export const TENNIS_MAGIC = 0x7e;
export const HEARTBEAT_MS = 100;
export const REMOTE_TIMEOUT_MS = 2000;

// ---------------------------------------------------------------- framing

/** COBS-encode raw (at most 254 bytes) and append the 0x00 delimiter. */
export function cobsEncode(raw: Uint8Array): Uint8Array {
  const out = new Uint8Array(raw.length + 2);
  let codeIdx = 0, o = 1, code = 1;
  for (const b of raw) {
    if (b === 0) { out[codeIdx] = code; codeIdx = o++; code = 1; }
    else { out[o++] = b; code++; }
  }
  out[codeIdx] = code;
  out[o++] = 0;
  return out.subarray(0, o);
}

/** Decode one message without its delimiter. Returns null if malformed. */
export function cobsDecode(enc: Uint8Array): Uint8Array | null {
  const out = new Uint8Array(enc.length);
  let i = 0, o = 0;
  while (i < enc.length) {
    const code = enc[i++];
    if (code === 0 || i + code - 1 > enc.length) return null;
    for (let k = 1; k < code; k++) out[o++] = enc[i++];
    if (code !== 0xff && i < enc.length) out[o++] = 0;
  }
  return out.subarray(0, o);
}

/** CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF. crc16("123456789") === 0x29B1 */
export function crc16(bytes: Uint8Array): number {
  let crc = 0xffff;
  for (const b of bytes) {
    crc ^= b << 8;
    for (let k = 0; k < 8; k++)
      crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) & 0xffff : (crc << 1) & 0xffff;
  }
  return crc;
}

/**
 * Splits the serial byte stream into encoded messages at each 0x00. An
 * overlong message is dropped up to the next delimiter. The first message
 * after opening the port may be the tail of one sent before we joined; it's
 * returned anyway, and parseEnvelope's CRC check rejects it if it's partial
 * (the console's hello LOG is usually a whole first message, worth keeping).
 */
export class FrameSplitter {
  private buf = new Uint8Array(512);
  private len = 0;
  private overflow = false;

  push(chunk: Uint8Array): Uint8Array[] {
    const frames: Uint8Array[] = [];
    for (const b of chunk) {
      if (b !== 0) {
        if (this.len < this.buf.length) this.buf[this.len++] = b;
        else this.overflow = true;
        continue;
      }
      if (!this.overflow && this.len > 0) frames.push(this.buf.slice(0, this.len));
      this.overflow = false;
      this.len = 0;
    }
    return frames;
  }

  reset(): void {
    this.len = 0;
    this.overflow = false;
  }
}

// ---------------------------------------------------------------- envelopes

export type ParseResult =
  | { ok: true; type: number; dv: DataView; payloadLength: number }
  | { ok: false; error: 'cobs' | 'crc' | 'version'; version?: number };

/**
 * Decode and check one encoded message (without its delimiter). On success,
 * dv covers the whole envelope, so the payload starts at offset 2.
 */
export function parseEnvelope(enc: Uint8Array): ParseResult {
  const env = cobsDecode(enc);
  if (!env || env.length < 4) return { ok: false, error: 'cobs' };
  const n = env.length;
  if ((env[n - 2] | (env[n - 1] << 8)) !== crc16(env.subarray(0, n - 2))) return { ok: false, error: 'crc' };
  if (env[0] !== PROTO_VERSION) return { ok: false, error: 'version', version: env[0] };
  return { ok: true, type: env[1], dv: new DataView(env.buffer, env.byteOffset, n), payloadLength: n - 4 };
}

/** Build a complete wire message: envelope, CRC, COBS, delimiter. */
export function encodeMessage(type: number, payload: Uint8Array = new Uint8Array(0)): Uint8Array {
  const env = new Uint8Array(payload.length + 4);
  env[0] = PROTO_VERSION;
  env[1] = type;
  env.set(payload, 2);
  const crc = crc16(env.subarray(0, payload.length + 2));
  env[payload.length + 2] = crc & 0xff;
  env[payload.length + 3] = crc >> 8;
  return cobsEncode(env);
}

// ---------------------------------------------------------------- payloads

export interface RemotePkt {
  consoleMs: number;   // console clock when the packet arrived
  type: number;        // PKT.*
  player: number;      // 1 or 2
  seq: number;
  remoteMs: number;    // remote clock when the event happened
  peakDps: number;     // swing: strength, the peak |accel| on the 300..1500 deg/s scale
  durationMs: number;  // swing: time above the start threshold
  pitchDeg: number;
  rollDeg: number;
  aimDps: number;      // swing: gyro X at the peak |accel|; + = left, - = right
  peakG: number;       // swing: peak |accel|, g
}

export const REMOTE_PKT_PAYLOAD = 24;

/** Payload offsets from web_remote_pkt_t; the payload starts at envelope offset 2. */
export function decodeRemotePkt(dv: DataView): RemotePkt {
  const p = 2;
  return {
    consoleMs: dv.getUint32(p + 0, true),
    // p + 4 is the magic byte, already checked by the console
    type: dv.getUint8(p + 5),
    player: dv.getUint8(p + 6),
    seq: dv.getUint8(p + 7),
    remoteMs: dv.getUint32(p + 8, true),
    peakDps: dv.getInt16(p + 12, true),
    durationMs: dv.getUint16(p + 14, true),
    pitchDeg: dv.getInt16(p + 16, true) / 100,
    rollDeg: dv.getInt16(p + 18, true) / 100,
    aimDps: dv.getInt16(p + 20, true),
    peakG: dv.getUint16(p + 22, true) / 1000,
  };
}

export function decodePong(dv: DataView): { browserMs: number; consoleMs: number } {
  return { browserMs: dv.getUint32(2, true), consoleMs: dv.getUint32(6, true) };
}

export function decodeLog(dv: DataView, payloadLength: number): string {
  return new TextDecoder().decode(new Uint8Array(dv.buffer, dv.byteOffset + 2, payloadLength));
}

export function encodePing(browserMs: number): Uint8Array {
  const payload = new Uint8Array(4);
  new DataView(payload.buffer).setUint32(0, browserMs >>> 0, true);
  return encodeMessage(MSG.PING, payload);
}

/** player is 1 or 2 */
export function encodeHaptic(player: number, durationMs: number): Uint8Array {
  const payload = new Uint8Array(4);
  const dv = new DataView(payload.buffer);
  dv.setUint8(0, player);
  dv.setUint16(2, durationMs, true);
  return encodeMessage(MSG.HAPTIC, payload);
}
