// The racket and its swing (PLAN.md, "Player model and racket").

import { describe, expect, it } from 'vitest';
import { BODY_OFFSET_X } from '../src/game/constants';
import { facing } from '../src/game/movement';
import type { Vec3 } from '../src/game/physics';
import { TennisSim } from '../src/game/sim';
import {
  FINISH, FINISH_S, FORWARD_S, GRIP_FROM_CENTER_M, HANDLE_L, HEAD_L, PREP_S, RACKET_DRAW_SCALE,
  RACKET_REACH_M, READY, RECOVER_S, TAKEBACK_EXTRA_AZ, VOLLEY_STROKE, anglesTo, bodyCenter, racketPose, swingAngles,
} from '../src/pose';

const len = (v: Vec3): number => Math.hypot(v.x, v.y, v.z);
const dot = (a: Vec3, b: Vec3): number => a.x * b.x + a.y * b.y + a.z * b.z;
const along = (o: Vec3, d: Vec3, k: number): Vec3 => ({ x: o.x + d.x * k, y: o.y + d.y * k, z: o.z + d.z * k });
const headCenter = (grip: Vec3, dir: Vec3): Vec3 => along(grip, dir, (HANDLE_L + HEAD_L / 2) * RACKET_DRAW_SCALE);

function mulberry32(seed: number): () => number {
  return () => {
    seed = (seed + 0x6d2b79f5) | 0;
    let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

describe('racket geometry', () => {
  it('reaches where the sim puts the ball', () => {
    expect(Math.abs(RACKET_REACH_M - BODY_OFFSET_X)).toBeLessThan(0.1);
  });

  it('runs out from the body center: the handle points into the body', () => {
    for (const p of [0, 1]) for (const side of [1, -1]) for (const az of [-20, 50, 90, 140]) for (const el of [-30, 0, 45]) {
      const c = bodyCenter(1, p === 0 ? 0 : 23.77);
      const { grip, dir, normal } = racketPose(p, c, side, { az, el });
      expect(len(dir)).toBeCloseTo(1, 9);
      // grip = center + dir * GRIP_FROM_CENTER_M: on the spoke, just outside the body
      const fromCenter = { x: grip.x - c.x, y: grip.y - c.y, z: grip.z - c.z };
      expect(len(fromCenter)).toBeCloseTo(GRIP_FROM_CENTER_M, 9);
      expect(dot(fromCenter, dir) / len(fromCenter)).toBeCloseTo(1, 9);
      // Strings: upright face, across the long axis
      expect(len(normal)).toBeCloseTo(1, 9);
      expect(normal.z).toBe(0);
      expect(dot(normal, dir)).toBeCloseTo(0, 9);
    }
  });

  it('faces the net out to the side, forehand and backhand, for both players', () => {
    for (const p of [0, 1]) for (const side of [1, -1]) {
      const { dir, normal } = racketPose(p, bodyCenter(0, 0), side, { az: 90, el: 0 });
      // Out to the player's right for a forehand, left for a backhand
      expect(dir.x * facing(p) * side).toBeCloseTo(1, 9);
      expect(normal.y * facing(p)).toBeCloseTo(1, 9);
    }
  });
});

describe('the stroke', () => {
  const contact = { az: 90, el: 5 };

  it('goes ready, back, through contact, and finishes across the front', () => {
    expect(swingAngles(null, contact)).toEqual(READY);
    expect(swingAngles(-PREP_S - 0.1, contact)).toEqual(READY);
    const back = swingAngles(-FORWARD_S, contact);
    expect(back.az).toBeCloseTo(contact.az + TAKEBACK_EXTRA_AZ, 9);
    const hit = swingAngles(0, contact);
    expect(hit.az).toBeCloseTo(contact.az, 9);
    expect(hit.el).toBeCloseTo(contact.el, 9);
    const finish = swingAngles(FINISH_S, contact);
    expect(finish.az).toBeCloseTo(FINISH.az, 9);
    expect(swingAngles(RECOVER_S, contact)).toEqual(READY);
  });

  it('moves smoothly, with no jumps', () => {
    let last = swingAngles(-1, contact);
    for (let t = -1; t <= 1; t += 0.005) {
      const a = swingAngles(t, contact);
      expect(Math.abs(a.az - last.az), `at ${t.toFixed(3)} s`).toBeLessThan(5);
      expect(Math.abs(a.el - last.el)).toBeLessThan(5);
      last = a;
    }
  });

  it('punches a volley: a small take-back and a short follow-through, quicker', () => {
    const c = { az: 90, el: 20 };
    expect(swingAngles(-0.1, c, true).az).toBeCloseTo(c.az + VOLLEY_STROKE.backAz, 9);
    expect(swingAngles(0, c, true)).toEqual(c);
    expect(swingAngles(0.12, c, true).az).toBeCloseTo(c.az - 30, 9);
    // Ready again well before a groundstroke would be
    expect(swingAngles(0.45, c, true)).toEqual(READY);
    expect(swingAngles(0.45, c, false)).not.toEqual(READY);
    // and the take-back starts later
    expect(swingAngles(-0.4, c, true)).toEqual(READY);
    expect(swingAngles(-0.4, c, false)).not.toEqual(READY);
  });

  it('keeps contact beside the body even if the ball is planned in front', () => {
    expect(swingAngles(0, { az: 10, el: 0 }).az).toBe(60);
  });
});

describe('anglesTo', () => {
  it('measures toward the racket side', () => {
    const c = bodyCenter(0, 0);
    const right = { x: 1.2, y: 0, z: c.z };   // player 0's right
    expect(anglesTo(0, c, right, 1).az).toBeCloseTo(90, 9);
    expect(anglesTo(0, c, right, -1).az).toBeCloseTo(-90, 9);
    expect(anglesTo(0, c, { x: 0, y: 1, z: c.z + 1 }, 1).el).toBeCloseTo(45, 9);
  });
});

describe('in a rally', () => {
  it('meets the ball with the strings, face to the net, at the moment of contact', () => {
    let checked = 0;
    for (const seed of [1, 2, 3, 4]) {
      const sim = new TennisSim(() => false, mulberry32(seed));
      for (let i = 0; i < 60 * 30; i++) {
        const before = sim.snapshot();
        sim.step();
        for (const e of sim.takeEvents()) {
          if (e.type !== 'hit' || !before.contact[e.player]) continue;   // serves have no plan
          const p = e.player;
          const side = before.forehand[p] ? 1 : -1;
          const center = bodyCenter(sim.players[p].x, sim.players[p].y);
          const angles = swingAngles(0, anglesTo(p, center, sim.ball, side));
          const { grip, dir, normal } = racketPose(p, center, side, angles);
          // The middle of the strings is at the ball...
          const h = headCenter(grip, dir);
          expect(len({ x: h.x - sim.ball.x, y: h.y - sim.ball.y, z: h.z - sim.ball.z })).toBeLessThan(0.35);
          // ...and the face points toward the net, into the incoming ball
          expect(normal.y * facing(p)).toBeGreaterThan(0.8);
          checked++;
        }
      }
    }
    expect(checked).toBeGreaterThan(40);
  });
});
