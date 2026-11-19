// Text protocol of the remote's IMU dashboard stream (firmware/remote/remote.c,
// "IMU dashboard"). Lines starting with '$' are data; anything else is the
// remote's ordinary printf output. A printf from the other core can land in
// the middle of a text line, so a '$' anywhere starts a data record that runs
// to the end of the line.
//
//   $I,<tick>,<ax>,<ay>,<az>,<gx>,<gy>,<gz>   accel in mg, gyro in 0.1 deg/s; tick = 1 ms
//   $S,<tick>,<strength dps>,<duration ms>,<peak mg>,<gyro X dps>
//                                             swing detector fired; tick of the peak |a|
//   $C,<player>,<rate Hz>,<lpf shift>,<gyro FS>,<accel FS>,<start mg>,<end mg>,<fast mg>,<dropped>

export interface Sample {
  kind: 'sample';
  tick: number;
  /** ax, ay, az in g, then gx, gy, gz in deg/s */
  v: [number, number, number, number, number, number];
}

export interface SwingMark {
  kind: 'swing';
  tick: number;
  peakDps: number;     // strength, on the game's 300..1500 deg/s scale
  durationMs: number;
  peakG: number;       // peak |a|
  aimDps: number;      // gyro X at the peak: + left, - right
}

export interface RemoteConfig {
  kind: 'config';
  player: number;
  rateHz: number;
  lpfShift: number;
  gyroFsDps: number;
  accelFsG: number;
  // Swing detector thresholds on |a|, in g
  startG: number;
  endG: number;
  fastG: number;
  dropped: number;
}

export type DashLine =
  | Sample
  | SwingMark
  | RemoteConfig
  | { kind: 'text'; text: string }
  | { kind: 'bad'; text: string };

const INT = /^-?\d+$/;

function ints(fields: string[], count: number): number[] | null {
  if (fields.length !== count || !fields.every((f) => INT.test(f))) return null;
  return fields.map(Number);
}

function parseRecord(rec: string): DashLine {
  const [tag, ...rest] = rec.split(',');
  switch (tag) {
    case '$I': {
      const n = ints(rest, 7);
      if (!n) break;
      return {
        kind: 'sample',
        tick: n[0],
        v: [n[1] / 1000, n[2] / 1000, n[3] / 1000, n[4] / 10, n[5] / 10, n[6] / 10],
      };
    }
    case '$S': {
      const n = ints(rest, 5);
      if (!n) break;
      return { kind: 'swing', tick: n[0], peakDps: n[1], durationMs: n[2], peakG: n[3] / 1000, aimDps: n[4] };
    }
    case '$C': {
      const n = ints(rest, 9);
      if (!n) break;
      return {
        kind: 'config', player: n[0], rateHz: n[1], lpfShift: n[2], gyroFsDps: n[3], accelFsG: n[4],
        startG: n[5] / 1000, endG: n[6] / 1000, fastG: n[7] / 1000, dropped: n[8],
      };
    }
  }
  return { kind: 'bad', text: rec };
}

/** One received line (without its line ending) -> what it holds. */
export function parseLine(line: string): DashLine[] {
  const at = line.indexOf('$');
  if (at < 0) return line.trim() ? [{ kind: 'text', text: line }] : [];
  const out: DashLine[] = [];
  const before = line.slice(0, at);
  if (before.trim()) out.push({ kind: 'text', text: before });
  out.push(parseRecord(line.slice(at).trim()));
  return out;
}

const MAX_LINE = 1000;

/** Bytes from the port -> complete lines, without their \r\n. */
export class LineSplitter {
  private decoder = new TextDecoder();
  private partial = '';

  push(chunk: Uint8Array): string[] {
    const text = this.partial + this.decoder.decode(chunk, { stream: true });
    const lines = text.split('\n');
    this.partial = lines.pop() ?? '';
    // A line this long is noise (or a port that isn't a remote): drop it
    if (this.partial.length > MAX_LINE) this.partial = '';
    return lines.map((l) => (l.endsWith('\r') ? l.slice(0, -1) : l));
  }

  reset(): void {
    this.decoder = new TextDecoder();
    this.partial = '';
  }
}

/** Lab 3's low-pass, x += (raw - x) >> shift, at 1 kHz: time constant in ms (0 = unfiltered). */
export function lpfTimeConstantMs(shift: number): number {
  if (shift <= 0) return 0;
  return -1 / Math.log(1 - 2 ** -shift);
}
