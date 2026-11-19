// Shot shape, prediction, contact planning and player movement
// (PLAN.md, "Player movement").

import { describe, expect, it } from 'vitest';
import {
  AIM_DEADBAND_DPS, COURT_L, DT, FLIGHT_FAST_S, HIT_ANGLE_DEG, MAX_BACK_M, FLIGHT_SLOW_S, HALF_W_SINGLES, HIT_LINE_Y, NET_H_CENTER, NET_Y,
  PLAYER_ACCEL, PLAYER_SPEED, RECOVER_SPEED, RETURN_DEPTH_M,
  REACH_MARGIN_S, REACTION_MS, MAX_VOLLEY_H, MIN_VOLLEY_H, VOLLEY_NET_DIST_M, VOLLEY_READY_M,
} from '../src/game/constants';
import {
  aimSide, behindBaseline, facing, launchVelocity, moveToward, netClearingFlightTime, planContact, planVolley,
  predictPath, reachTimeS, shotLanding, swingAimX, zoneY,
} from '../src/game/movement';
import { TennisSim, type GameEvent } from '../src/game/sim';

/** Seeded random numbers, so the rally tests are repeatable */
function mulberry32(seed: number): () => number {
  return () => {
    seed = (seed + 0x6d2b79f5) | 0;
    let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

/** A shot from player p at (x, y, z) with this speed and aim, as the sim launches it */
function shot(p: number, x: number, y: number, z: number, speed: number, aim: number) {
  const ball = { x, y, z };
  const land = shotLanding(p, speed, aim);
  const T = netClearingFlightTime(ball, land.y, FLIGHT_SLOW_S + speed * (FLIGHT_FAST_S - FLIGHT_SLOW_S));
  const vel = launchVelocity(ball, T, land.x, land.y);
  return { ball, vel, land, path: predictPath(ball, vel) };
}

const SPEEDS = [0, 0.25, 0.5, 0.75, 1];
const AIMS = [-3.3, -1.5, 0, 1.5, 3.3];

describe('shot shape', () => {
  it('lands deeper for a faster swing and shorter for a wider aim', () => {
    // Player 0 hits toward the far baseline, so deeper is larger y
    expect(shotLanding(0, 1, 0).y).toBeGreaterThan(shotLanding(0, 0.5, 0).y);
    expect(shotLanding(0, 0.5, 0).y).toBeGreaterThan(shotLanding(0, 0, 0).y);
    expect(shotLanding(0, 0.5, 3).y).toBeLessThan(shotLanding(0, 0.5, 0).y);
    // Player 1 hits toward the near baseline
    expect(shotLanding(1, 1, 0).y).toBeLessThan(shotLanding(1, 0, 0).y);
  });

  it('always lands inside the singles court, in the opponent half', () => {
    for (const p of [0, 1]) for (const s of SPEEDS) for (const a of [-9, ...AIMS, 9]) {
      const { x, y } = shotLanding(p, s, a);
      expect(Math.abs(x)).toBeLessThanOrEqual(HALF_W_SINGLES);
      if (p === 0) expect(y > NET_Y && y < COURT_L).toBe(true);
      else expect(y > 0 && y < NET_Y).toBe(true);
    }
  });

  it('clears the net and lands where aimed from anywhere a player can stand', () => {
    const [lo, hi] = zoneY(0);
    for (let y = lo; y <= hi; y += 1) for (const x of [-4, 0, 4]) for (const z of [0.5, 1, 1.6])
      for (const s of SPEEDS) for (const a of AIMS) {
        const { path, land } = shot(0, x, y, z, s, a);
        const firstBounce = path.find((q) => q.bounces === 1);
        expect(firstBounce, `from (${x}, ${y}, ${z}) speed ${s} aim ${a}`).toBeDefined();
        expect(firstBounce!.y).toBeCloseTo(land.y, 0);
        expect(Math.abs(firstBounce!.x - land.x)).toBeLessThan(0.3);
      }
  });

  it('only lengthens the flight when the net is in the way', () => {
    expect(netClearingFlightTime({ x: 0, y: -1, z: 1 }, 20, 1.1)).toBe(1.1);
    const T = netClearingFlightTime({ x: 0, y: 8, z: 0.5 }, 22, 0.5);
    expect(T).toBeGreaterThan(0.5);
    // ...and then by just enough: the ball crosses the net plane above the net
    const path = predictPath({ x: 0, y: 8, z: 0.5 }, launchVelocity({ x: 0, y: 8, z: 0.5 }, T, 0, 22));
    const atNet = path.find((q) => q.y >= NET_Y)!;
    expect(atNet.z).toBeGreaterThan(NET_H_CENTER);
  });
});

describe('contact planning', () => {
  const home1 = { x: 0, y: behindBaseline(1, RETURN_DEPTH_M) };

  it('meets a hard, deep ball at the baseline and comes in for a softer one', () => {
    const plan = (speed: number): number =>
      planContact(shot(0, 0, -0.3, 1, speed, 0).path, 1, home1, REACTION_MS / 1000)!.y;
    // Player 2's baseline is at COURT_L; inside the court is smaller y
    expect(Math.abs(plan(1) - COURT_L)).toBeLessThanOrEqual(MAX_BACK_M);   // at the baseline
    expect(plan(0.5)).toBeLessThan(COURT_L);                               // inside
    expect(plan(0)).toBeLessThan(COURT_L - 4);                             // well inside
    expect(plan(0)).toBeLessThan(plan(0.5));
  });

  it('never takes a player more than MAX_BACK_M behind the baseline', () => {
    for (const s of SPEEDS) for (const a of AIMS) {
      const p = planContact(shot(0, 0, 2, 1, s, a).path, 1, home1, REACTION_MS / 1000)!;
      expect(p.y - COURT_L).toBeLessThanOrEqual(MAX_BACK_M + 1e-9);
      expect(p.stand.y - COURT_L).toBeLessThanOrEqual(MAX_BACK_M + 1e-9);
    }
  });

  it('meets the ball after the bounce, inside the zone, and in time', () => {
    const [lo, hi] = zoneY(1);
    let sprints = 0, plans = 0;
    for (const fromY of [-4, -1, 3, 8]) for (const fromX of [-4, 0, 4])
      for (const s of SPEEDS) for (const a of AIMS) for (const startX of [-3, -1, 0, 1, 3]) {
        const { path } = shot(0, fromX, fromY, 1, s, a);
        const start = { x: startX, y: behindBaseline(1, RETURN_DEPTH_M) };
        const plan = planContact(path, 1, start, REACTION_MS / 1000)!;
        const where = `from (${fromX}, ${fromY}) speed ${s} aim ${a}, receiver at x ${startX}`;
        expect(plan, where).not.toBeNull();
        expect(plan.reachable, where).toBe(true);
        plans++;
        // A sprint is for extreme cases: a stranded receiver, or a full-pace
        // angle from the corner
        if (plan.boost > 1) sprints++;
        expect(plan.y).toBeGreaterThanOrEqual(lo);
        expect(plan.y).toBeLessThanOrEqual(hi);
        const bounceT = path.find((q) => q.bounces === 1)!.t;
        expect(plan.t).toBeGreaterThan(bounceT);
      }
    expect(sprints / plans).toBeLessThan(0.1);
  });
});

describe('moving', () => {
  it('gets there and stops within the planned time, sprinting or not', () => {
    for (const boost of [1, 1.5, 2]) for (const d of [0.3, 1, 2.56, 4, 7]) {
      const m = { x: 0, y: 0, vx: 0, vy: 0 };
      let t = 0;
      while (Math.hypot(m.x - d, m.y) > 0.05 && t < 5) {
        moveToward(m, 0, d, 0, true, PLAYER_SPEED * boost, PLAYER_ACCEL * boost);
        t += DT;
      }
      expect(t, `distance ${d}, boost ${boost}`).toBeLessThanOrEqual(reachTimeS(d, boost) + REACH_MARGIN_S);
    }
  });
});

describe('players in a rally', () => {
  /** Run an auto rally, calling check(sim, event) on every hit; returns the hit count */
  function rally(seed: number, steps: number, check: (sim: TennisSim, e: GameEvent, before: TennisSim['plans']) => void): number {
    const sim = new TennisSim(() => false, mulberry32(seed));
    let hits = 0;
    for (let i = 0; i < steps; i++) {
      const before = [sim.plans[0] && { ...sim.plans[0] }, sim.plans[1] && { ...sim.plans[1] }] as TennisSim['plans'];
      sim.step();
      for (const e of sim.takeEvents()) {
        if (e.type === 'hit') {
          hits++;
          check(sim, e, before);
        }
      }
    }
    return hits;
  }

  it('meets the ball exactly where planned, standing at the planned spot', () => {
    let returns = 0, unreachable = 0;
    for (const seed of [1, 2, 3, 4, 5, 6, 7, 8]) {
      rally(seed, 60 * 30, (sim, e, before) => {
        if (e.type !== 'hit') return;
        const plan = before[e.player];
        if (!plan) return;   // a serve
        returns++;
        // The prediction runs the same integrator, so the ball is exactly there
        expect(sim.ball.x).toBeCloseTo(plan.x, 9);
        expect(sim.ball.y).toBeCloseTo(plan.y, 9);
        expect(sim.ball.z).toBeCloseTo(plan.z, 9);
        const pl = sim.players[e.player];
        const miss = Math.hypot(pl.x - plan.stand.x, pl.y - plan.stand.y);
        if (plan.reachable) {
          expect(miss).toBeLessThan(0.1);
        } else {
          // Out of reach even sprinting (e.g. still deep in the court from
          // the last shot when a fast reply comes): close, but late
          unreachable++;
          expect(miss).toBeLessThan(0.5);
        }
      });
    }
    expect(returns).toBeGreaterThan(80);
    expect(unreachable / returns).toBeLessThan(0.02);
  });

  it('jogs the hitter toward the center line: at their depth, or at the net after a volley', () => {
    rally(7, 60 * 20, (sim, e, before) => {
      if (e.type !== 'hit') return;
      const p = e.player;
      expect(sim.recovering[p]).toBe(true);
      expect(sim.recovering[1 - p]).toBe(false);
      expect(sim.targets[p].x).toBe(0);
      const y = before[p]?.volley ? NET_Y - (p === 0 ? 1 : -1) * VOLLEY_READY_M : sim.players[p].y;
      expect(sim.targets[p].y).toBeCloseTo(y, 9);
    });
  });

  it('never recovers faster than a jog', () => {
    const sim = new TennisSim(() => false, mulberry32(8));
    // A player may still be moving when they hit; recovery only ever slows them
    // to the jog, never speeds them past it
    const cap: [number, number] = [Infinity, Infinity];
    let checked = 0;
    for (let i = 0; i < 60 * 30; i++) {
      sim.step();
      for (const e of sim.takeEvents()) {
        if (e.type === 'hit') {
          const pl = sim.players[e.player];
          cap[e.player] = Math.max(RECOVER_SPEED, Math.hypot(pl.vx, pl.vy));
        }
      }
      for (const p of [0, 1]) {
        if (!sim.recovering[p]) continue;
        const pl = sim.players[p];
        const speed = Math.hypot(pl.vx, pl.vy);
        expect(speed).toBeLessThanOrEqual(cap[p] + 1e-9);
        cap[p] = Math.max(RECOVER_SPEED, speed);
        checked++;
      }
    }
    expect(checked).toBeGreaterThan(500);
  });

  it('does not set off before the reaction delay', () => {
    const sim = new TennisSim(() => false, mulberry32(11));
    let hitAt = -1, receiver = -1, speedAtHit = 0, checked = 0;
    for (let i = 0; i < 60 * 20; i++) {
      sim.step();
      const now = i * DT * 1000;
      for (const e of sim.takeEvents()) {
        if (e.type === 'hit') {
          hitAt = now;
          receiver = 1 - e.player;
          speedAtHit = Math.hypot(sim.players[receiver].vx, sim.players[receiver].vy);
        }
      }
      if (hitAt >= 0 && now > hitAt && now < hitAt + REACTION_MS - DT * 1000) {
        const pl = sim.players[receiver];
        expect(Math.hypot(pl.vx, pl.vy)).toBeLessThanOrEqual(speedAtHit + 1e-9);
        checked++;
      }
    }
    expect(checked).toBeGreaterThan(50);
  });

  it('keeps every player inside their zone', () => {
    rally(5, 60 * 30, (sim) => {
      for (const p of [0, 1]) {
        const [lo, hi] = zoneY(p);
        expect(sim.players[p].y).toBeGreaterThanOrEqual(lo);
        expect(sim.players[p].y).toBeLessThanOrEqual(hi);
      }
    });
  });

  it('auto rallies go on without errors', () => {
    for (const seed of [1, 2, 3]) {
      const sim = new TennisSim(() => false, mulberry32(seed));
      for (let i = 0; i < 60 * 30; i++) sim.step();
      expect(sim.points, `seed ${seed}`).toEqual([0, 0]);
    }
  });
});

describe('hit window', () => {
  it('is measured from the planned contact point', () => {
    const sim = new TennisSim((p) => p === 1, () => 0.5);
    for (let i = 0; i < 600 && !sim.plans[1]; i++) sim.step();
    const plan = sim.plans[1]!;
    expect(plan).not.toBeNull();
    // Player 2 faces -y, so "past" is toward larger y
    expect(sim.ballPastLine(1)).toBeCloseTo(sim.ball.y - plan.y, 9);
    expect(plan.y).not.toBe(HIT_LINE_Y[1]);
  });
});

describe('volleys', () => {
  /** Player 1 (far) hits toward player 0 from their baseline */
  const reply = (speed: number, aim = 0) => shot(1, 0, COURT_L + 0.3, 1, speed, aim).path;
  const reaction = REACTION_MS / 1000;

  it('cuts the ball off at the net, but lets it bounce from the baseline', () => {
    const atNet = planContact(reply(0.5), 0, { x: 0, y: NET_Y - 4 }, reaction, { allowVolley: true })!;
    const back = planContact(reply(0.5), 0, { x: 0, y: -0.3 }, reaction, { allowVolley: true })!;
    expect(atNet.volley).toBe(true);
    expect(back.volley).toBe(false);
  });

  it('never volleys when volleys aren\'t allowed (a serve)', () => {
    const plan = planContact(reply(0.5), 0, { x: 0, y: NET_Y - 4 }, reaction, { allowVolley: false })!;
    expect(plan.volley).toBe(false);
  });

  it('only plans volleys before the bounce, in the zone, at a hittable height, in time', () => {
    let found = 0;
    for (const s of SPEEDS) for (const a of AIMS) for (const fy of [2, 5, 8, 10]) for (const fx of [-2, 0, 2]) {
      const path = reply(s, a);
      const v = planVolley(path, 0, { x: fx, y: fy }, reaction);
      if (!v) continue;
      found++;
      const bounceT = path.find((q) => q.bounces === 1)?.t ?? Infinity;
      expect(v.t).toBeLessThan(bounceT);
      expect(v.y).toBeLessThanOrEqual(NET_Y - VOLLEY_NET_DIST_M + 1e-9);
      expect(v.z).toBeGreaterThanOrEqual(MIN_VOLLEY_H);
      expect(v.z).toBeLessThanOrEqual(MAX_VOLLEY_H);
      expect(reaction + reachTimeS(Math.hypot(v.stand.x - fx, v.stand.y - fy)) + REACH_MARGIN_S).toBeLessThanOrEqual(v.t);
    }
    expect(found).toBeGreaterThan(50);
  });

  it('happens in auto rallies, never on a serve, and never closer than VOLLEY_NET_DIST_M to the net', () => {
    let volleys = 0;
    for (const seed of [1, 2, 3, 4]) {
      const sim = new TennisSim(() => false, mulberry32(seed));
      for (let i = 0; i < 60 * 30; i++) {
        const before = sim.plans.map((p) => p && { ...p });
        sim.step();
        for (const e of sim.takeEvents()) {
          if (e.type === 'hit' && before[e.player]?.volley) {
            volleys++;
            // Before the bounce, exactly where planned
            expect(sim.ball.y).toBeCloseTo(before[e.player]!.y, 9);
          }
          if (e.type === 'serve') expect(sim.plans[1 - e.player]?.volley ?? false).toBe(false);
        }
        for (const p of [0, 1]) expect(Math.abs(sim.players[p].y - NET_Y)).toBeGreaterThanOrEqual(VOLLEY_NET_DIST_M - 1e-9);
      }
    }
    expect(volleys).toBeGreaterThan(10);
  });

  /**
   * Player 0 controlled, standing in near the net when player 1 (auto) hits:
   * step until player 0 has a volley plan, or give up
   */
  function volleySetup(seed: number): TennisSim | null {
    const sim = new TennisSim((p) => p === 0, mulberry32(seed));
    sim.onButton(0);   // player 0 serves
    for (let i = 0; i < 60 * 4; i++) {
      // Keep player 0 in at the net until player 1 replies
      if (sim.lastHitter === 0) Object.assign(sim.players[0], { x: 0, y: NET_Y - 4, vx: 0, vy: 0 });
      sim.step();
      sim.takeEvents();
      if (sim.lastHitter === 1) return sim.plans[0]?.volley ? sim : null;
    }
    return null;
  }

  it('takes a swing before the bounce for a volley plan', () => {
    let tested = 0;
    for (const seed of [1, 2, 3, 4, 5, 6]) {
      const sim = volleySetup(seed);
      if (!sim) continue;
      for (let i = 0; i < 240 && sim.ballPastLine(0) < -1; i++) sim.step();
      sim.takeEvents();
      expect(sim.state).toBe(1);   // Rally
      sim.onSwing(0, 1000);
      expect(sim.takeEvents().map((e) => e.type)).toContain('hit');
      expect(sim.lastHitter).toBe(0);
      tested++;
    }
    expect(tested).toBeGreaterThan(0);
  });

  it('chases a missed volley that slows enough to be played after the bounce', () => {
    // With today's shot speeds a missed volley is never catchable, so slow the
    // ball to a lob just as it reaches the volley point
    let tested = 0;
    for (const seed of [1, 2, 3, 4, 5, 6]) {
      const sim = volleySetup(seed);
      if (!sim) continue;
      // Slow it half a meter before the volley point, before the chase is planned
      for (let i = 0; i < 240 && sim.ballPastLine(0) < -0.5; i++) sim.step();
      Object.assign(sim.vel, { x: 0, y: -3, z: 3 });
      let switched = false;
      for (let i = 0; i < 60 * 3 && !switched; i++) {
        sim.step();
        sim.takeEvents();
        const plan = sim.plans[0];
        if (plan && !plan.volley) {
          switched = true;
          // The chase: a reachable groundstroke, already the target
          expect(plan.reachable).toBe(true);
          expect(plan.boost).toBe(1);
          expect(sim.targets[0]).toEqual(plan.stand);
        }
      }
      expect(switched).toBe(true);
      tested++;
    }
    expect(tested).toBeGreaterThan(0);
  });

  it('chases a missed volley, and loses the point if the chase fails', () => {
    let tested = 0;
    for (const seed of [1, 2, 3, 4, 5, 6]) {
      const sim = volleySetup(seed);
      if (!sim) continue;
      tested++;
      const volleyTarget = { ...sim.targets[0] };
      let chased = false, windowClosed = false, winner = -1;
      for (let i = 0; i < 60 * 5 && winner < 0; i++) {
        sim.step();
        for (const e of sim.takeEvents()) if (e.type === 'point') winner = e.winner;
        const plan = sim.plans[0];
        // Once the ball is past the volley point, the target moves (if a chase is reachable)
        if (sim.ballPastLine(0) >= 0 && (sim.targets[0].x !== volleyTarget.x || sim.targets[0].y !== volleyTarget.y)) chased = true;
        if (!windowClosed && (!plan || !plan.volley)) {
          windowClosed = true;
          // The volley window closed: a reachable groundstroke, or nothing
          if (plan) {
            expect(plan.reachable).toBe(true);
            expect(chased).toBe(true);
          }
        }
      }
      // Player 0 never swings, so player 1 wins the point
      expect(windowClosed).toBe(true);
      expect(winner).toBe(1);
    }
    expect(tested).toBeGreaterThan(0);
  });
});

describe('swing aim (gyro X at the peak acceleration)', () => {
  it('reads left, right or straight, with a deadband', () => {
    expect(aimSide(500)).toBe(-1);
    expect(aimSide(-500)).toBe(1);
    expect(aimSide(AIM_DEADBAND_DPS)).toBe(0);
    expect(aimSide(-AIM_DEADBAND_DPS)).toBe(0);
    expect(aimSide(0)).toBe(0);
  });

  it(`aims straight, or ${HIT_ANGLE_DEG} degrees to the player's own left or right`, () => {
    for (const p of [0, 1]) {
      const from = { x: 0.5, y: HIT_LINE_Y[p] };
      const length = Math.abs(shotLanding(p, 0.5, 0).y - from.y);
      const lateral = Math.tan((HIT_ANGLE_DEG * Math.PI) / 180) * length;
      expect(swingAimX(p, from, 0.5, 50)).toBe(0.5);
      // The player's right is +x for player 0 and -x for player 1
      expect(swingAimX(p, from, 0.5, -400)).toBeCloseTo(0.5 + facing(p) * lateral, 9);
      expect(swingAimX(p, from, 0.5, 400)).toBeCloseTo(0.5 - facing(p) * lateral, 9);
    }
  });
});
