// The racket and its swing (PLAN.md, "Player model and racket"). Pure math in
// the game frame (x across, y along the court, z up), no Three.js, so Vitest
// can test it. The scene turns the result into a quaternion.
//
// The racket is a spoke out from the center of the player's body: the handle
// points back into the body and the head points out. A swing is a timed
// stroke around the body, keyed to the planned contact: ready, take-back,
// forward swing, and follow-through. At contact the head is at the ball with
// the strings facing the net, so the ball meets the face, not the edge.

import { BODY_CENTER_H } from './game/constants';
import { facing } from './game/movement';
import type { Vec3 } from './game/physics';

// The body: a sphere this big, its center BODY_CENTER_H (constants.ts) up.
// The swing turns about the center.
export const BODY_R = 0.45;
export { BODY_CENTER_H };

// Racket dimensions (m, before RACKET_DRAW_SCALE), shared with scene/racket.ts
export const RACKET_DRAW_SCALE = 1.6;
export const HANDLE_L = 0.30;
export const HEAD_L = 0.34;
export const HEAD_W = 0.27;
// The grip sits just outside the body sphere, on the spoke
export const GRIP_FROM_CENTER_M = BODY_R + 0.05;
/** Body center to the middle of the strings: how far from the body the ball is met.
 *  BODY_OFFSET_X (constants.ts) must match it; a test checks. */
export const RACKET_REACH_M = GRIP_FROM_CENTER_M + (HANDLE_L + HEAD_L / 2) * RACKET_DRAW_SCALE;

// The stroke, in degrees. Azimuth is measured from the player's facing toward
// their racket side (their right for a forehand, left for a backhand), so 90
// is straight out to the side and more than 90 is behind them.
export const READY = { az: 50, el: 15 };
export const TAKEBACK_EXTRA_AZ = 50;      // take-back: this much further back than contact
export const TAKEBACK_EXTRA_EL = 15;
export const FINISH = { az: -20, el: 45 }; // follow-through: across the front, finishing high
export const CONTACT_AZ_RANGE: readonly [number, number] = [60, 120];
export const ELEVATION_RANGE: readonly [number, number] = [-50, 70];

// Stroke timing, seconds relative to contact (negative = before)
export const PREP_S = 0.6;        // start taking the racket back
export const FORWARD_S = 0.15;    // start of the forward swing
export const FINISH_S = 0.25;     // end of the follow-through
export const RECOVER_S = 0.65;    // back to ready

/** One stroke's shape: take-back and follow-through relative to contact, and its timing */
interface Stroke {
  backAz: number; backEl: number;        // take-back, added to the contact angles
  finish: (c: Angles) => Angles;         // follow-through
  prep: number; forward: number; finishS: number; recover: number;
}

const GROUNDSTROKE: Stroke = {
  backAz: TAKEBACK_EXTRA_AZ, backEl: TAKEBACK_EXTRA_EL, finish: () => FINISH,
  prep: PREP_S, forward: FORWARD_S, finishS: FINISH_S, recover: RECOVER_S,
};

// A volley is a punch: a small take-back, a short push through the ball, and
// a short follow-through, all quicker
export const VOLLEY_STROKE: Stroke = {
  backAz: 20, backEl: 5, finish: (c) => ({ az: c.az - 30, el: c.el + 10 }),
  prep: 0.3, forward: 0.1, finishS: 0.12, recover: 0.4,
};

const DEG = Math.PI / 180;
const clamp = (v: number, lo: number, hi: number): number => (v < lo ? lo : v > hi ? hi : v);
const smooth = (t: number): number => { const u = clamp(t, 0, 1); return u * u * (3 - 2 * u); };
const mix = (a: number, b: number, t: number): number => a + (b - a) * smooth(t);

export interface Angles { az: number; el: number }

/** The racket's grip, its long axis (grip to head) and its string-bed normal, unit vectors */
export interface RacketPose {
  grip: Vec3;
  dir: Vec3;
  normal: Vec3;
}

/** The center of player p's body, standing at (x, y) */
export const bodyCenter = (x: number, y: number): Vec3 => ({ x, y, z: BODY_CENTER_H });

/**
 * Where a point is as seen from the body center, as stroke angles for a
 * racket on `side` (+1 forehand = their right, -1 backhand)
 */
export function anglesTo(p: number, center: Vec3, point: Vec3, side: number): Angles {
  const dx = point.x - center.x, dy = point.y - center.y, dz = point.z - center.z;
  const f = facing(p);
  // Signed azimuth: + toward the player's right; flip for the backhand side
  const azRight = Math.atan2(dx * f, dy * f) / DEG;
  return { az: azRight * side, el: Math.atan2(dz, Math.hypot(dx, dy)) / DEG };
}

/**
 * The stroke's angles at time tau (seconds from contact; null = not in a
 * stroke: ready). contact is the planned contact's angles, from anglesTo(). It
 * is kept within CONTACT_AZ_RANGE so the stroke always passes beside the body.
 * A volley is a shorter, quicker punch (VOLLEY_STROKE).
 */
export function swingAngles(tau: number | null, contact: Angles, volley = false): Angles {
  const k = volley ? VOLLEY_STROKE : GROUNDSTROKE;
  if (tau === null || tau <= -k.prep || tau >= k.recover) return { ...READY };
  const c = { az: clamp(contact.az, ...CONTACT_AZ_RANGE), el: clamp(contact.el, ...ELEVATION_RANGE) };
  const back = { az: c.az + k.backAz, el: c.el + k.backEl };
  const finish = k.finish(c);
  let a: Angles, b: Angles, t: number;
  if (tau < -k.forward) { a = READY; b = back; t = (tau + k.prep) / (k.prep - k.forward); }
  else if (tau < 0) { a = back; b = c; t = (tau + k.forward) / k.forward; }
  else if (tau < k.finishS) { a = c; b = finish; t = tau / k.finishS; }
  else { a = finish; b = READY; t = (tau - k.finishS) / (k.recover - k.finishS); }
  return { az: mix(a.az, b.az, t), el: mix(a.el, b.el, t) };
}

/**
 * The racket for player p with its body center at `center`, on `side` (+1
 * forehand, -1 backhand; in between while it changes sides), at the stroke
 * angles. The long axis runs out from the body center, so the handle points
 * into the body. The strings stand upright and face the way the head travels
 * in the forward swing, so at contact (out to the side) they face the net.
 */
export function racketPose(p: number, center: Vec3, side: number, angles: Angles): RacketPose {
  const f = facing(p);
  const s = side >= 0 ? 1 : -1;
  const az = angles.az * side * DEG;   // toward the right for +, scaled while changing sides
  const el = clamp(angles.el, ...ELEVATION_RANGE) * DEG;
  // Facing is (0, f); the player's right is (f, 0)
  const h = Math.cos(el);
  const dir = { x: f * h * Math.sin(az), y: f * h * Math.cos(az), z: Math.sin(el) };
  const grip = {
    x: center.x + dir.x * GRIP_FROM_CENTER_M,
    y: center.y + dir.y * GRIP_FROM_CENTER_M,
    z: center.z + dir.z * GRIP_FROM_CENTER_M,
  };
  // up × dir is level and a quarter turn from dir: forward for a racket out
  // on the right. Flip it for the backhand side, which swings the other way.
  const n = Math.hypot(dir.x, dir.y);
  const normal = { x: (s * -dir.y) / n, y: (s * dir.x) / n, z: 0 };
  return { grip, dir, normal };
}
