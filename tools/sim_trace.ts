// Event trace of a seeded auto rally from the TypeScript sim, in the same
// format as `firmware/test/run.sh trace`, to check the C port against it:
//   (cd web && npx vite-node ../tools/sim_trace.ts) > ts.txt
// ################## BEGIN AI-GENERATED CODE ##################
import { TennisSim } from '../web/src/game/sim';

let seed = 7;
function mulberry32(): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
}

const sim = new TennisSim(() => false, mulberry32);
const f = (v: number, w: number, d: number): string => v.toFixed(d).padStart(w);
for (let i = 1; i <= 60 * 30; i++) {
  sim.step();
  for (const e of sim.takeEvents()) {
    if (e.type !== 'hit' && e.type !== 'bounce' && e.type !== 'net' && e.type !== 'point') continue;
    const p = e.type === 'hit' ? e.player : e.type === 'point' ? e.winner : 0;
    const b = sim.ball, [x0, x1] = sim.playerX, [y0, y1] = sim.playerY;
    console.log(`${String(i).padStart(5)} ${e.type.padEnd(6)} p${p} ball ${f(b.x, 7, 3)} ${f(b.y, 7, 3)} ${f(b.z, 6, 3)}` +
      `  p0 ${f(x0, 6, 3)} ${f(y0, 6, 3)}  p1 ${f(x1, 6, 3)} ${f(y1, 6, 3)}`);
  }
}
// ################### END AI-GENERATED CODE ###################
