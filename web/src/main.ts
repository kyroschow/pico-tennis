// Wires the serial link, input, game simulation, Three.js scene and HUD
// together, and runs the main loop.

import './style.css';
import { DT } from './game/constants';
import { TennisSim, type GameEvent, type Snapshot } from './game/sim';
import { Hud } from './hud';
import { Inputs } from './input';
import { encodeHaptic } from './protocol';
import { TennisScene } from './scene';
import { ConsoleLink, serialSupported, type LinkStatus } from './serial';

const STEP_MS = DT * 1000;
const MAX_FRAME_MS = 250;   // after a stall (e.g. a background tab), don't try to catch up more than this
const HAPTIC_HIT_MS = 60;

const inputs = new Inputs();
inputs.attachKeyboard(window);

let linkStatus: LinkStatus = { kind: 'idle' };
let lastLog = '';

const link = new ConsoleLink({
  onRemotePkt: (pkt, receivedAt) => inputs.onRemotePkt(pkt, receivedAt),
  onLog: (text) => {
    lastLog = `console: ${text}`;
    console.info('[console]', text);
  },
  onStatus: (status) => { linkStatus = status; },
});
linkStatus = link.current;

const sim = new TennisSim((p) => inputs.isControlled(p, performance.now()));
const scene = new TennisScene(document.getElementById('view')!);
const hud = new Hud();

function onGameEvent(e: GameEvent): void {
  // Buzz the hitter's remote on contact. Sound and effects come later.
  if (e.type === 'hit' && inputs.source(e.player, performance.now()) === 'remote') {
    link.send(encodeHaptic(e.player + 1, HAPTIC_HIT_MS));
  }
}

// ---------------------------------------------------------------- buttons

const connectBtn = document.getElementById('connect') as HTMLButtonElement;
const forgetBtn = document.getElementById('forget') as HTMLButtonElement;
const fullscreenBtn = document.getElementById('fullscreen') as HTMLButtonElement;

if (!serialSupported()) {
  connectBtn.disabled = true;
  forgetBtn.disabled = true;
} else {
  connectBtn.addEventListener('click', () => void link.choose());
  forgetBtn.addEventListener('click', () => void link.forget());
  // Reopen a console this site was already allowed to use, without a prompt
  void link.reconnectKnown();
}
fullscreenBtn.addEventListener('click', () => {
  if (document.fullscreenElement) void document.exitFullscreen();
  else void document.documentElement.requestFullscreen();
});

// ---------------------------------------------------------------- main loop

let prev: Snapshot = sim.snapshot();
let curr: Snapshot = prev;
let acc = 0;
let last = performance.now();
let fps = 60;

scene.renderer.setAnimationLoop(() => {
  const now = performance.now();
  const frameMs = Math.min(now - last, MAX_FRAME_MS);
  last = now;
  fps += (1000 / Math.max(frameMs, 1) - fps) * 0.05;

  // Fixed-step simulation: as many DT steps as the elapsed time needs
  acc += frameMs;
  while (acc >= STEP_MS) {
    for (const ev of inputs.drain()) {
      if (ev.kind === 'swing') sim.onSwing(ev.player, ev.peakDps);
      else sim.onButton(ev.player);
    }
    prev = curr;
    sim.step();
    curr = sim.snapshot();
    for (const e of sim.takeEvents()) onGameEvent(e);
    acc -= STEP_MS;
  }

  // Draw between the last two steps, so motion is smooth at any refresh rate
  scene.update(prev, curr, acc / STEP_MS);
  scene.render();

  hud.update({
    points: sim.points,
    server: sim.server,
    sources: [inputs.source(0, now), inputs.source(1, now)],
    lastSwingDps: inputs.lastSwingDps,
    link: linkStatus,
    stats: link.stats,
    fps,
    lastLog,
  });
});
