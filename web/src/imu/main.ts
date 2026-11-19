// IMU dashboard: plots one remote's low-passed accelerometer and gyro readings,
// streamed over its USB serial port, like the Lab 3 / MPU6050 demo VGA plots.
// Built for watching what the readings do during a real swing: freeze on a
// swing, step through it, and save it as CSV.

import './imu.css';
import { AIM_DEADBAND_DPS } from '../game/constants';
import { aimSide } from '../game/movement';
import { AXIS_COLORS, MAG_COLOR, StripChart, type HLine } from './chart';
import { lpfTimeConstantMs, type DashLine, type RemoteConfig } from './lines';
import { RemoteLink, describeRemoteStatus } from './link';
import { ACCEL_MAG, Trace } from './trace';

const BUFFER_SECONDS = 120;
const MAX_RATE_HZ = 1000;
const LOG_LINES = 300;
const TRIGGER_POST_FRACTION = 0.4;   // a triggered freeze leaves the swing 60% of the way across
const TRIGGER_COLOR = '#ffd84d';
const DEFAULT_LPF = 3;
const LPF_MAX = 8;
const LAB3_LPF = 5;

const CHANNEL_NAMES = ['ax', 'ay', 'az', 'gx', 'gy', 'gz', '|a|'];
const CHANNEL_UNITS = ['g', 'g', 'g', '°/s', '°/s', '°/s', 'g'];
const channelColor = (c: number): string => (c === ACCEL_MAG ? MAG_COLOR : AXIS_COLORS[c % 3]);
const AIM_WORDS = ['left', 'straight', 'right'];

const $ = <T extends HTMLElement>(id: string): T => document.getElementById(id) as T;

// ---------------------------------------------------------------- settings
// Remembered per browser; the page works the same without them
const STORE_KEY = 'pico-tennis-imu-settings';
interface Settings { windowMs: number; lpf: number; gyroRange: number; accelRange: number; trigger: boolean; triggerDps: number }
const settings: Settings = { windowMs: 2000, lpf: DEFAULT_LPF, gyroRange: 2000, accelRange: 16, trigger: true, triggerDps: 300 };
try {
  Object.assign(settings, JSON.parse(localStorage.getItem(STORE_KEY) ?? '{}'));
} catch { /* storage unavailable or corrupt */ }
function saveSettings(): void {
  try { localStorage.setItem(STORE_KEY, JSON.stringify(settings)); } catch { /* storage unavailable */ }
}

// ---------------------------------------------------------------- state
const trace = new Trace(BUFFER_SECONDS * MAX_RATE_HZ);
let config: RemoteConfig | null = null;
let stepMs = 2;
let lastTick: number | null = null;
let gaps = 0;
let reboots = 0;
let rateHz = 0;
let samplesThisSecond = 0;
// Live: the view ends at the newest sample. Paused: it ends at viewEnd.
let viewEnd: number | null = null;
let triggerTick: number | null = null;
let triggeredBy = '';

// ---------------------------------------------------------------- UI elements
const gyroChart = new StripChart($('gyro-chart'), 'Gyro, low-passed', '°/s',
  [0, 1, 2].map((i) => ({ index: 3 + i, label: CHANNEL_NAMES[3 + i], color: AXIS_COLORS[i] })));
const accelChart = new StripChart($('accel-chart'), 'Accel, low-passed', 'g',
  [0, 1, 2, ACCEL_MAG].map((i) => ({ index: i, label: CHANNEL_NAMES[i], color: channelColor(i) })));

const statusEl = $('status');
const logEl = $('log');
const statsEl = $('stats');
const hintEl = $('hint');
const pauseBtn = $<HTMLButtonElement>('pause');
const connectBtn = $<HTMLButtonElement>('connect');
const disconnectBtn = $<HTMLButtonElement>('disconnect');
const windowSel = $<HTMLSelectElement>('window');
const lpfSel = $<HTMLSelectElement>('lpf');
const gyroSel = $<HTMLSelectElement>('gyro-range');
const accelSel = $<HTMLSelectElement>('accel-range');
const triggerBox = $<HTMLInputElement>('trigger');
const triggerDps = $<HTMLInputElement>('trigger-dps');

for (let k = 0; k <= LPF_MAX; k++) {
  const tau = lpfTimeConstantMs(k);
  const text = k === 0
    ? '0: off (raw)'
    : `${k}: τ ${tau.toFixed(1)} ms, ~${Math.round(1000 / (2 * Math.PI * tau))} Hz${k === LAB3_LPF ? ' (Lab 3)' : ''}`;
  lpfSel.add(new Option(text, String(k)));
}

function selectValue(sel: HTMLSelectElement, v: number): void {
  if ([...sel.options].some((o) => Number(o.value) === v)) sel.value = String(v);
}
selectValue(windowSel, settings.windowMs);
selectValue(lpfSel, settings.lpf);
selectValue(gyroSel, settings.gyroRange);
selectValue(accelSel, settings.accelRange);
triggerBox.checked = settings.trigger;
triggerDps.value = String(settings.triggerDps);

// Readout table: now / min / max over the visible window, |a| after the accel axes
const READOUT_ORDER = [0, 1, 2, ACCEL_MAG, 3, 4, 5];
const readoutCells: HTMLTableCellElement[][] = [];
const tbody = $('readout').querySelector('tbody')!;
for (const c of READOUT_ORDER) {
  const tr = tbody.insertRow();
  if (c === 3) tr.className = 'sep';
  const name = tr.insertCell();
  name.textContent = `${CHANNEL_NAMES[c]} ${CHANNEL_UNITS[c]}`;
  name.style.color = channelColor(c);
  readoutCells[c] = [tr.insertCell(), tr.insertCell(), tr.insertCell()];
}

// ---------------------------------------------------------------- link
const link = new RemoteLink({
  onLine: handleLine,
  onStatus: (s) => {
    statusEl.textContent = describeRemoteStatus(s);
    statusEl.dataset.kind = s.kind;
    connectBtn.disabled = s.kind === 'unsupported';
    disconnectBtn.disabled = !(link?.connected || s.kind === 'lost');
    if (s.kind === 'idle' || s.kind === 'lost') config = null;
  },
}, settings.lpf);
statusEl.textContent = describeRemoteStatus(link.current);
statusEl.dataset.kind = link.current.kind;
disconnectBtn.disabled = true;

function handleLine(line: DashLine): void {
  switch (line.kind) {
    case 'sample': {
      if (lastTick !== null && line.tick > lastTick + 1.5 * stepMs) gaps++;
      if (!trace.push(line.tick, line.v)) {
        // The remote rebooted: its clock restarted, so the old samples don't line up
        reboots++;
        gaps = 0;
        if (viewEnd !== null) resume();
      }
      lastTick = line.tick;
      samplesThisSecond++;
      checkTrigger(line.tick, line.v);
      break;
    }
    case 'swing':
      trace.addSwing({
        tick: line.tick, peakDps: line.peakDps, durationMs: line.durationMs, peakG: line.peakG, aimDps: line.aimDps,
      });
      break;
    case 'config':
      config = line;
      stepMs = 1000 / line.rateHz;
      break;
    case 'text':
    case 'bad':
      appendLog(line.text);
      break;
  }
}

function appendLog(text: string): void {
  const atBottom = logEl.scrollTop + logEl.clientHeight >= logEl.scrollHeight - 4;
  const lines = (logEl.textContent + text + '\n').split('\n');
  if (lines.length > LOG_LINES) logEl.textContent = lines.slice(-LOG_LINES).join('\n');
  else logEl.textContent += text + '\n';
  if (atBottom) logEl.scrollTop = logEl.scrollHeight;
}

// ---------------------------------------------------------------- freeze on swing
function checkTrigger(tick: number, v: ArrayLike<number>): void {
  if (!settings.trigger || viewEnd !== null) return;
  if (triggerTick === null) {
    for (let c = 3; c < 6; c++) {
      if (Math.abs(v[c]) >= settings.triggerDps) {
        triggerTick = tick;
        triggeredBy = `${CHANNEL_NAMES[c]} ${v[c].toFixed(0)}°/s`;
        break;
      }
    }
  } else if (tick >= triggerTick + settings.windowMs * TRIGGER_POST_FRACTION) {
    pause(triggerTick + settings.windowMs * TRIGGER_POST_FRACTION);
  }
}

function pause(end: number | null = trace.lastTick): void {
  if (end === null) return;
  viewEnd = end;
  pauseBtn.textContent = 'Resume';
  pauseBtn.setAttribute('aria-pressed', 'true');
}

function resume(): void {
  viewEnd = null;
  triggerTick = null;
  triggeredBy = '';
  pauseBtn.textContent = 'Pause';
  pauseBtn.setAttribute('aria-pressed', 'false');
}

// ---------------------------------------------------------------- controls
connectBtn.addEventListener('click', () => void link.choose());
disconnectBtn.addEventListener('click', () => void link.close());
pauseBtn.addEventListener('click', () => (viewEnd === null ? pause() : resume()));
$('clear').addEventListener('click', () => {
  trace.clear();
  lastTick = null;
  gaps = 0;
  resume();
});
$('save').addEventListener('click', () => {
  const [t0, t1] = viewRange();
  if (t1 === null) return;
  const blob = new Blob([trace.toCsv(t0, t1)], { type: 'text/csv' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
  a.download = `imu-p${config?.player ?? 'x'}-lpf${config?.lpfShift ?? settings.lpf}-${stamp}.csv`;
  a.click();
  URL.revokeObjectURL(a.href);
});
windowSel.addEventListener('change', () => { settings.windowMs = Number(windowSel.value); saveSettings(); });
gyroSel.addEventListener('change', () => { settings.gyroRange = Number(gyroSel.value); saveSettings(); });
accelSel.addEventListener('change', () => { settings.accelRange = Number(accelSel.value); saveSettings(); });
lpfSel.addEventListener('change', () => {
  settings.lpf = Number(lpfSel.value);
  link.setLpfShift(settings.lpf);
  saveSettings();
});
triggerBox.addEventListener('change', () => {
  settings.trigger = triggerBox.checked;
  triggerTick = null;
  saveSettings();
});
triggerDps.addEventListener('change', () => {
  const v = Number(triggerDps.value);
  if (Number.isFinite(v) && v > 0) settings.triggerDps = v;
  triggerDps.value = String(settings.triggerDps);
  saveSettings();
});

// Space: pause/resume. Arrows (paused): step the view through the buffer.
window.addEventListener('keydown', (e) => {
  if (e.target instanceof HTMLInputElement || e.target instanceof HTMLSelectElement) return;
  if (e.code === 'Space') {
    e.preventDefault();
    if (viewEnd === null) pause(); else resume();
  } else if ((e.code === 'ArrowLeft' || e.code === 'ArrowRight') && viewEnd !== null) {
    e.preventDefault();
    const step = settings.windowMs * (e.shiftKey ? 0.5 : 0.1) * (e.code === 'ArrowLeft' ? -1 : 1);
    const first = trace.firstTick ?? 0, last = trace.lastTick ?? 0;
    viewEnd = Math.min(last, Math.max(first + settings.windowMs, viewEnd + step));
  }
});

// ---------------------------------------------------------------- drawing
function viewRange(): [number, number | null] {
  const end = viewEnd ?? trace.lastTick;
  if (end === null) return [0, null];
  return [end - settings.windowMs, end];
}

function fmt(v: number, c: number): string {
  return c < 3 || c === ACCEL_MAG ? v.toFixed(2) : v.toFixed(0);
}

function updateReadout(t0: number, t1: number): void {
  const i0 = trace.lowerBound(t0);
  const i1 = trace.lowerBound(t1 + 0.5);
  let biggest = -1, biggestVal = 0;
  for (const c of READOUT_ORDER) {
    const vals = trace.values[c];
    let lo = Infinity, hi = -Infinity;
    for (let i = i0; i < i1; i++) {
      const v = vals[trace.slot(i)];
      if (v < lo) lo = v;
      if (v > hi) hi = v;
    }
    const cells = readoutCells[c];
    const now = i1 > 0 ? vals[trace.slot(i1 - 1)] : NaN;
    cells[0].textContent = Number.isNaN(now) ? '-' : fmt(now, c);
    cells[1].textContent = lo === Infinity ? '-' : fmt(lo, c);
    cells[2].textContent = hi === -Infinity ? '-' : fmt(hi, c);
    if (c >= 3 && c < ACCEL_MAG) {
      const peak = Math.abs(lo) > Math.abs(hi) ? lo : hi;
      if (Number.isFinite(peak) && Math.abs(peak) > Math.abs(biggestVal)) { biggest = c - 3; biggestVal = peak; }
    }
  }
  // The newest swing in view, as the game reads it; without one, the biggest rotation
  const swing = trace.swings.filter((m) => m.tick >= t0 && m.tick <= t1).pop();
  if (swing) {
    hintEl.textContent = `Swing: peak |a| ${swing.peakG.toFixed(2)} g → strength ${swing.peakDps}°/s; ` +
      `gx at the peak ${swing.aimDps}°/s → ${AIM_WORDS[aimSide(swing.aimDps) + 1]} ` +
      `(within ±${AIM_DEADBAND_DPS}°/s is straight); ${swing.durationMs} ms.`;
  } else if (biggest >= 0 && Math.abs(biggestVal) >= 100) {
    hintEl.textContent = `Largest rotation in view: ${CHANNEL_NAMES[3 + biggest]} ${biggestVal.toFixed(0)}°/s. ` +
      `The shot's direction reads gx.`;
  } else {
    hintEl.textContent = '';
  }
}

function updateStats(): void {
  const parts = [
    `rate ${rateHz} Hz`,
    `buffered ${(trace.length * stepMs / 1000).toFixed(0)} s`,
    `gaps ${gaps}`,
    `swings ${trace.swings.length}`,
  ];
  if (config) {
    parts.push(`remote P${config.player}, lpf ${config.lpfShift}, FS ±${config.gyroFsDps}°/s ±${config.accelFsG} g, ` +
      `dropped ${config.dropped}`);
    parts.push(`swing detector: |a| start ${config.startG} g, end ${config.endG} g, full power ${config.fastG} g`);
  }
  if (reboots) parts.push(`remote restarted ${reboots}×`);
  if (viewEnd !== null) {
    parts.push(triggeredBy
      ? `frozen on ${triggeredBy}. Space resumes, ←/→ step (Shift: bigger steps).`
      : 'paused. Space resumes, ←/→ step (Shift: bigger steps).');
  } else if (settings.trigger) {
    parts.push(triggerTick !== null ? `triggered on ${triggeredBy}...` : `armed: freezes when any gyro axis passes ±${settings.triggerDps}°/s`);
  }
  statsEl.textContent = parts.join(' · ');
}

window.setInterval(() => {
  rateHz = samplesThisSecond;
  samplesThisSecond = 0;
}, 1000);

// imu.html?demo: synthetic data in the remote's line format, a swing every
// 2.5 s, for working on the page without a remote
if (new URLSearchParams(location.search).has('demo')) {
  let tick = 0;
  handleLine({ kind: 'config', player: 1, rateHz: 500, lpfShift: settings.lpf, gyroFsDps: 2000, accelFsG: 16,
    startG: 2, endG: 1.3, fastG: 4, dropped: 0 });
  window.setInterval(() => {
    for (let k = 0; k < 10; k++) {
      tick += 2;
      const p = ((tick % 2500) - 1200) / 60;           // swing centred 1.2 s into each 2.5 s
      const bump = Math.exp(-p * p);
      const dir = [1, 0, -1][Math.floor(tick / 2500) % 3];  // gx at the peak: left, straight, right in turn
      const noise = (): number => (Math.random() - 0.5) * 0.02;
      handleLine({ kind: 'sample', tick, v: [
        -0.1 + 3.5 * bump * Math.sign(p) + noise(), 0.05 + 1.2 * bump + noise(), 1 - 2.5 * bump + noise(),
        150 * bump * p + 400 * dir * bump + 300 * noise(), -400 * bump + 300 * noise(), 1500 * bump + 300 * noise(),
      ] });
      if (tick % 2500 === 1200) {
        handleLine({ kind: 'swing', tick, peakDps: 1494, durationMs: 130, peakG: 3.99, aimDps: 400 * dir });
      }
    }
  }, 20);
}

function frame(): void {
  const [t0, t1] = viewRange();
  if (t1 !== null) {
    // The game's aim deadband on gx: above it the shot goes left, below it right
    const gyroLines: HLine[] = [
      { value: AIM_DEADBAND_DPS, color: AXIS_COLORS[0], label: 'gx: aim left' },
      { value: -AIM_DEADBAND_DPS, color: AXIS_COLORS[0], label: 'gx: aim right' },
    ];
    // The firmware's swing thresholds, on |a|
    const accelLines: HLine[] = config
      ? [
          { value: config.startG, color: MAG_COLOR, label: '|a| swing start' },
          { value: config.endG, color: MAG_COLOR, label: '|a| swing end', labelBelow: true },
        ]
      : [];
    if (settings.trigger) {
      gyroLines.push({ value: settings.triggerDps, color: TRIGGER_COLOR }, { value: -settings.triggerDps, color: TRIGGER_COLOR });
    }
    gyroChart.draw({ trace, t0, t1, range: settings.gyroRange, hlines: gyroLines, stepMs });
    accelChart.draw({ trace, t0, t1, range: settings.accelRange, hlines: accelLines, stepMs });
    updateReadout(t0, t1);
  } else {
    gyroChart.draw({ trace, t0: 0, t1: settings.windowMs, range: settings.gyroRange, hlines: [], stepMs });
    accelChart.draw({ trace, t0: 0, t1: settings.windowMs, range: settings.accelRange, hlines: [], stepMs });
  }
  updateStats();
  requestAnimationFrame(frame);
}
requestAnimationFrame(frame);
