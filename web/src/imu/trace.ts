// Recent samples and swing marks, oldest first, in a fixed-size ring.

export const CHANNELS = 7;   // ax ay az (g), gx gy gz (deg/s), then |a| (g)
/** The total acceleration channel, computed from ax ay az: what the swing detector watches */
export const ACCEL_MAG = 6;

export interface Swing { tick: number; peakDps: number; durationMs: number; peakG: number; aimDps: number }

export class Trace {
  readonly ticks: Float64Array;
  readonly values: Float32Array[];
  private start = 0;
  private count = 0;
  swings: Swing[] = [];

  constructor(readonly capacity: number) {
    this.ticks = new Float64Array(capacity);
    this.values = Array.from({ length: CHANNELS }, () => new Float32Array(capacity));
  }

  get length(): number {
    return this.count;
  }

  get firstTick(): number | null {
    return this.count ? this.tickAt(0) : null;
  }

  get lastTick(): number | null {
    return this.count ? this.tickAt(this.count - 1) : null;
  }

  /** Ring position of the i-th oldest sample */
  slot(i: number): number {
    return (this.start + i) % this.capacity;
  }

  tickAt(i: number): number {
    return this.ticks[this.slot(i)];
  }

  /**
   * Append one sample: ax ay az gx gy gz (|a| is added here). Returns false, and clears the trace first, when the tick
   * went backwards: the remote rebooted and its clock restarted.
   */
  push(tick: number, v: ArrayLike<number>): boolean {
    const last = this.lastTick;
    const continuous = last === null || tick > last;
    if (!continuous) this.clear();
    let s: number;
    if (this.count < this.capacity) {
      s = this.slot(this.count);
      this.count++;
    } else {
      s = this.start;
      this.start = (this.start + 1) % this.capacity;
    }
    this.ticks[s] = tick;
    for (let c = 0; c < ACCEL_MAG; c++) this.values[c][s] = v[c];
    this.values[ACCEL_MAG][s] = Math.hypot(v[0], v[1], v[2]);
    // Forget swing marks that have scrolled out of the buffer
    const first = this.firstTick!;
    if (this.swings.length && this.swings[0].tick < first) this.swings = this.swings.filter((m) => m.tick >= first);
    return continuous;
  }

  addSwing(swing: Swing): void {
    this.swings.push(swing);
  }

  /** Index of the first sample with tick >= t (length if none) */
  lowerBound(t: number): number {
    let lo = 0, hi = this.count;
    while (lo < hi) {
      const mid = (lo + hi) >> 1;
      if (this.tickAt(mid) < t) lo = mid + 1; else hi = mid;
    }
    return lo;
  }

  clear(): void {
    this.start = 0;
    this.count = 0;
    this.swings = [];
  }

  /** CSV of samples with t0 <= tick <= t1 (all of them by default) */
  toCsv(t0 = -Infinity, t1 = Infinity): string {
    const rows = ['tick_ms,ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps,a_mag_g'];
    for (let i = this.lowerBound(t0); i < this.count && this.tickAt(i) <= t1; i++) {
      const s = this.slot(i);
      rows.push([this.ticks[s], ...this.values.map((ch) => +ch[s].toFixed(3))].join(','));
    }
    const marks = this.swings.filter((m) => m.tick >= t0 && m.tick <= t1);
    if (marks.length) {
      rows.push('', 'swing_peak_tick_ms,strength_dps,duration_ms,peak_g,gyro_x_dps');
      for (const m of marks) rows.push(`${m.tick},${m.peakDps},${m.durationMs},${m.peakG},${m.aimDps}`);
    }
    return rows.join('\n') + '\n';
  }
}
