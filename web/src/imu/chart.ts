// Scrolling strip chart on a canvas, in the style of the Lab 3 / MPU6050 demo
// VGA plots: x, y, z in white, red, green on black, cyan axes.

import { aimSide } from '../game/movement';
import type { Trace } from './trace';

export const AXIS_COLORS = ['#ffffff', '#ff5c5c', '#4dff6a'];   // x, y, z
export const MAG_COLOR = '#ff8cf0';                               // |a|
const AXIS_LINE = '#00c8c8';
const GRID = 'rgba(0, 200, 200, 0.22)';
const LABEL = '#9fdede';
const MARK = '#ffd84d';

export interface ChartChannel {
  index: number;   // column in the trace
  label: string;
  color: string;
}

export interface HLine {
  value: number;
  color: string;
  label?: string;
  /** Put the label under the line (by default: above a positive value, under a negative one) */
  labelBelow?: boolean;
}

export interface ChartFrame {
  trace: Trace;
  t0: number;       // view start, ms ticks
  t1: number;       // view end
  range: number;    // y axis is -range..+range
  hlines: HLine[];
  /** Expected tick step; a bigger gap breaks the line */
  stepMs: number;
}

const M = { left: 52, right: 10, top: 24, bottom: 20 };

export class StripChart {
  private readonly ctx: CanvasRenderingContext2D;
  private width = 0;
  private height = 0;

  constructor(
    private readonly canvas: HTMLCanvasElement,
    private readonly title: string,
    private readonly unit: string,
    private readonly channels: ChartChannel[],
  ) {
    this.ctx = canvas.getContext('2d')!;
    new ResizeObserver(() => this.resize()).observe(canvas);
    this.resize();
  }

  private resize(): void {
    const dpr = window.devicePixelRatio || 1;
    this.width = this.canvas.clientWidth;
    this.height = this.canvas.clientHeight;
    this.canvas.width = Math.max(1, Math.round(this.width * dpr));
    this.canvas.height = Math.max(1, Math.round(this.height * dpr));
    this.ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  }

  draw(f: ChartFrame): void {
    const { ctx, width: w, height: h } = this;
    const pw = w - M.left - M.right;
    const ph = h - M.top - M.bottom;
    ctx.clearRect(0, 0, w, h);
    if (pw <= 10 || ph <= 10) return;

    const span = f.t1 - f.t0;
    const px = (t: number): number => M.left + ((t - f.t0) / span) * pw;
    const py = (v: number): number => M.top + ph / 2 - (v / f.range) * (ph / 2);

    ctx.font = '11px ui-monospace, "SF Mono", Menlo, Consolas, monospace';
    ctx.textBaseline = 'middle';
    ctx.lineWidth = 1;

    // Title and legend
    ctx.fillStyle = LABEL;
    ctx.textAlign = 'left';
    ctx.fillText(`${this.title} (${this.unit})`, M.left, 11);
    let lx = M.left + ctx.measureText(`${this.title} (${this.unit})`).width + 16;
    for (const ch of this.channels) {
      ctx.fillStyle = ch.color;
      ctx.fillRect(lx, 8, 14, 3);
      ctx.fillText(ch.label, lx + 18, 11);
      lx += 18 + ctx.measureText(ch.label).width + 14;
    }

    // Value grid: 0, +-half, +-full, labelled like the VGA plots
    ctx.textAlign = 'right';
    for (const frac of [1, 0.5, 0, -0.5, -1]) {
      const y = Math.round(py(frac * f.range)) + 0.5;
      ctx.strokeStyle = frac === 0 ? AXIS_LINE : GRID;
      ctx.beginPath();
      ctx.moveTo(M.left - 5, y);
      ctx.lineTo(M.left + pw, y);
      ctx.stroke();
      ctx.fillStyle = LABEL;
      ctx.fillText(formatTick(frac * f.range), M.left - 8, y);
    }

    // Time grid, in seconds before the view's end (0 at the right edge)
    const step = niceStep(span / 8);
    ctx.textAlign = 'center';
    ctx.textBaseline = 'top';
    for (let t = f.t1; t >= f.t0; t -= step) {
      const x = Math.round(px(t)) + 0.5;
      ctx.strokeStyle = GRID;
      ctx.beginPath();
      ctx.moveTo(x, M.top);
      ctx.lineTo(x, M.top + ph);
      ctx.stroke();
      ctx.fillStyle = LABEL;
      ctx.textAlign = t === f.t1 ? 'right' : 'center';   // keep the "0 s" label inside the canvas
      ctx.fillText(`${((t - f.t1) / 1000).toFixed(step < 100 ? 2 : 1)} s`, x, M.top + ph + 4);
    }
    ctx.textBaseline = 'middle';

    // Left axis line
    ctx.strokeStyle = AXIS_LINE;
    ctx.beginPath();
    ctx.moveTo(M.left + 0.5, M.top);
    ctx.lineTo(M.left + 0.5, M.top + ph);
    ctx.stroke();

    ctx.save();
    ctx.beginPath();
    ctx.rect(M.left, M.top, pw, ph);
    ctx.clip();

    // Threshold lines
    ctx.setLineDash([5, 4]);
    for (const hl of f.hlines) {
      const y = Math.round(py(hl.value)) + 0.5;
      ctx.strokeStyle = hl.color;
      ctx.beginPath();
      ctx.moveTo(M.left, y);
      ctx.lineTo(M.left + pw, y);
      ctx.stroke();
      if (hl.label) {
        ctx.fillStyle = hl.color;
        ctx.textAlign = 'right';
        ctx.fillText(hl.label, M.left + pw - 4, y + ((hl.labelBelow ?? hl.value < 0) ? 8 : -8));
      }
    }
    ctx.setLineDash([]);

    // Swing marks from the remote's detector
    ctx.textAlign = 'left';
    for (const m of f.trace.swings) {
      if (m.tick < f.t0 || m.tick > f.t1) continue;
      const x = Math.round(px(m.tick)) + 0.5;
      ctx.strokeStyle = MARK;
      ctx.beginPath();
      ctx.moveTo(x, M.top);
      ctx.lineTo(x, M.top + ph);
      ctx.stroke();
      ctx.fillStyle = MARK;
      const dir = ['left', 'straight', 'right'][aimSide(m.aimDps) + 1];
      ctx.fillText(`swing ${m.peakG.toFixed(2)} g → ${m.peakDps}°/s, gx ${m.aimDps}°/s → ${dir}`, x + 4, M.top + 8);
    }

    // Traces: bucket samples by pixel column and draw each column's
    // first/min/max/last, so a 10 s window stays fast and keeps its spikes
    const tr = f.trace;
    const i0 = Math.max(0, tr.lowerBound(f.t0) - 1);
    const i1 = Math.min(tr.length, tr.lowerBound(f.t1) + 1);
    ctx.lineWidth = 1.25;
    ctx.lineJoin = 'round';
    for (const ch of this.channels) {
      const vals = tr.values[ch.index];
      ctx.strokeStyle = ch.color;
      ctx.beginPath();
      let col = NaN, first = 0, lo = 0, hi = 0, last = 0, prevTick = -Infinity;
      const flush = (): void => {
        if (Number.isNaN(col)) return;
        ctx.lineTo(col, first);
        if (lo !== first) ctx.lineTo(col, lo);
        if (hi !== lo) ctx.lineTo(col, hi);
        if (last !== hi) ctx.lineTo(col, last);
      };
      for (let i = i0; i < i1; i++) {
        const s = tr.slot(i);
        const t = tr.ticks[s];
        const x = Math.round(px(t));
        const y = py(vals[s]);
        if (t - prevTick > 3 * f.stepMs) {
          // Gap in the data (or the first point): start a new line
          flush();
          col = NaN;
          ctx.moveTo(x, y);
        }
        prevTick = t;
        if (x !== col) {
          flush();
          col = x;
          first = lo = hi = last = y;
        } else {
          if (y < lo) lo = y;
          if (y > hi) hi = y;
          last = y;
        }
      }
      flush();
      ctx.stroke();
    }
    ctx.restore();
  }
}

function niceStep(raw: number): number {
  const pow = 10 ** Math.floor(Math.log10(raw));
  for (const m of [1, 2, 5, 10]) if (m * pow >= raw) return m * pow;
  return 10 * pow;
}

function formatTick(v: number): string {
  if (v === 0) return '0';
  const s = Math.abs(v) >= 10 ? v.toFixed(0) : String(+v.toFixed(2));
  return v > 0 ? `+${s}` : s;
}
