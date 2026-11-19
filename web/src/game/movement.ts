// Shot shape, path prediction, contact planning and player movement
// (PLAN.md, "Player movement"). Pure functions, no DOM, tested in Vitest.
//
// As in Wii Tennis, the game moves the players and the remote only controls
// the swing. When a shot is hit, the receiver gets a contact point they can
// reach in time, and the hitter recovers toward home.

import {
  AIM_DEADBAND_DPS, ANGLE_SHORTEN_M, BALL_R, BODY_CENTER_H, BODY_OFFSET_X, CONTACT_H, COURT_L, DEPTH_HARD_M, DEPTH_SOFT_M, DT, G,
  HALF_W_DOUBLES, HALF_W_SINGLES, HIT_ANGLE_DEG, HIT_LINE_Y, MAX_BACK_M, MAX_VOLLEY_H, MIN_CONTACT_H, MIN_NET_DIST_M,
  MIN_SIDE_OFFSET_M, MIN_VOLLEY_H, NET_CLEAR_M, NET_H_CENTER, NET_PLAYER_M, NET_Y, PLAYER_ACCEL, PLAYER_SPEED,
  REACH_MARGIN_S, RETURN_DEPTH_M, SERVE_DEPTH_M, SERVE_X, VOLLEY_NET_DIST_M, VOLLEY_READY_M,
} from './constants';
import { stepBall, type Vec3 } from './physics';

export interface Point2 { x: number; y: number }

const clamp = (v: number, lo: number, hi: number): number => (v < lo ? lo : v > hi ? hi : v);

/**
 * +1 for player 0, -1 for player 1. It is both the direction toward the net
 * along y and the player's right along x (player 0 faces +y, player 1 faces -y).
 */
export const facing = (p: number): number => (p === 0 ? 1 : -1);

/** A point d meters behind player p's baseline */
export const behindBaseline = (p: number, d: number): number => HIT_LINE_Y[p] - facing(p) * d;

/** The y range from MAX_BACK_M behind player p's baseline to netDist from the net */
function rangeY(p: number, netDist: number): [number, number] {
  return p === 0 ? [-MAX_BACK_M, NET_Y - netDist] : [NET_Y + netDist, COURT_L + MAX_BACK_M];
}

/** Where player p may stand: from just behind the baseline to VOLLEY_NET_DIST_M from the net */
export const zoneY = (p: number): [number, number] => rangeY(p, VOLLEY_NET_DIST_M);

/** Where player p meets a ball after the bounce: no closer than MIN_NET_DIST_M to the net */
export const groundZoneY = (p: number): [number, number] => rangeY(p, MIN_NET_DIST_M);

/** Player p is at the net: closer to it than NET_PLAYER_M, so they volley when they can */
export const atNet = (from: Point2): boolean => Math.abs(from.y - NET_Y) < NET_PLAYER_M;

export const MAX_PLAYER_X = HALF_W_DOUBLES + 2;
export const MAX_AIM_X = 0.8 * HALF_W_SINGLES;

// ---------------------------------------------------------------- positions

/**
 * Where the hitter recovers to: the center line, at the depth they hit from;
 * after a volley, the net position (VOLLEY_READY_M from the net)
 */
export function recoveryPosition(p: number, from: Point2, volley = false): Point2 {
  return { x: 0, y: volley ? NET_Y - facing(p) * VOLLEY_READY_M : from.y };
}

/** The server's spot, just behind the baseline right of the center mark */
export function serveSpot(p: number): Point2 {
  return { x: SERVE_X * facing(p), y: behindBaseline(p, SERVE_DEPTH_M) };
}

/** The receiver's spot for a serve aimed at serveX */
export function returnSpot(p: number, serveX: number): Point2 {
  return { x: serveX, y: behindBaseline(p, RETURN_DEPTH_M) };
}

// ---------------------------------------------------------------- shot shape

/**
 * Where player p's shot lands. speed (0..1, from the swing's peak rate) sets
 * the depth, from DEPTH_SOFT_M to DEPTH_HARD_M inside the opponent's baseline;
 * a wider aim lands up to ANGLE_SHORTEN_M shorter. Always inside the singles court.
 */
export function shotLanding(p: number, speed: number, aimX: number): Point2 {
  const x = clamp(aimX, -MAX_AIM_X, MAX_AIM_X);
  const s = clamp(speed, 0, 1);
  const depth = Math.min(
    DEPTH_SOFT_M + s * (DEPTH_HARD_M - DEPTH_SOFT_M) + ANGLE_SHORTEN_M * Math.abs(x) / MAX_AIM_X,
    NET_Y - 0.5,
  );
  const opp = 1 - p;
  return { x, y: HIT_LINE_Y[opp] + facing(opp) * depth };
}

/**
 * Which way a swing sends the ball, from gyro X at its peak acceleration
 * (the remote's aim_dps): -1 to the player's left (gyro X positive), +1 to
 * their right (negative), 0 straight inside the deadband.
 */
export function aimSide(aimDps: number): number {
  return aimDps > AIM_DEADBAND_DPS ? -1 : aimDps < -AIM_DEADBAND_DPS ? 1 : 0;
}

/**
 * Where a swing from player p, hitting the ball at `from`, aims across the
 * court (Patrick's rule): straight down the court from the ball's x, or
 * HIT_ANGLE_DEG to the player's left or right over the straight shot's
 * length. shotLanding() then keeps it inside the singles court.
 */
export function swingAimX(p: number, from: Point2, speed: number, aimDps: number): number {
  const length = Math.abs(shotLanding(p, speed, 0).y - from.y);
  const lateral = Math.tan((HIT_ANGLE_DEG * Math.PI) / 180) * length;
  // The player's right is +x for player 0 (facing +y), -x for player 1
  return from.x + aimSide(aimDps) * facing(p) * lateral;
}

/**
 * The flight time to use for a shot from `from` landing at y = ty: T, or
 * longer if T would put the ball into the net. With the launch hitBall() uses,
 * the height where the ball crosses the net plane (a fraction f of the way) is
 *   z0 + (BALL_R - z0) f + G T^2 (f - f^2) / 2
 * so clearing it by NET_CLEAR_M needs T >= sqrt(2 (H - z0 - (BALL_R - z0) f) / (G (f - f^2))).
 */
export function netClearingFlightTime(from: Vec3, ty: number, T: number): number {
  const f = (NET_Y - from.y) / (ty - from.y);
  if (!(f > 0 && f < 1)) return T;
  const need = NET_H_CENTER + NET_CLEAR_M - from.z - (BALL_R - from.z) * f;
  if (need <= 0) return T;
  return Math.max(T, Math.sqrt((2 * need) / (G * (f - f * f))));
}

/** Launch velocity that takes the ball from b to (tx, ty) on the ground in T seconds */
export function launchVelocity(b: Vec3, T: number, tx: number, ty: number): Vec3 {
  return { x: (tx - b.x) / T, y: (ty - b.y) / T, z: (BALL_R - b.z) / T + 0.5 * G * T };
}

// ---------------------------------------------------------------- prediction

export interface PathPoint {
  t: number;        // seconds after the prediction started
  x: number;
  y: number;
  z: number;
  bounces: number;  // bounces so far, including this step's
}

/**
 * The ball's path from now, step by step, using the simulation's own
 * integrator so it matches exactly. Stops at the second bounce, the net, or
 * after maxS seconds.
 */
export function predictPath(ball: Vec3, vel: Vec3, maxS = 4): PathPoint[] {
  const b = { ...ball }, v = { ...vel };
  const out: PathPoint[] = [];
  let bounces = 0;
  for (let i = 1; i <= Math.round(maxS / DT); i++) {
    const r = stepBall(b, v);
    if (r.net) break;
    if (r.bounced) bounces++;
    out.push({ t: i * DT, x: b.x, y: b.y, z: b.z, bounces });
    if (bounces >= 2) break;
  }
  return out;
}

// ---------------------------------------------------------------- contact planning

/**
 * Seconds to cover dist from rest and stop there, with PLAYER_SPEED and
 * PLAYER_ACCEL, both multiplied by boost (a sprint, see planContact)
 */
export function reachTimeS(dist: number, boost = 1): number {
  const v = PLAYER_SPEED * boost, a = PLAYER_ACCEL * boost;
  const full = (v * v) / a;   // distance to reach top speed and brake again
  return dist < full ? 2 * Math.sqrt(dist / a) : (2 * v) / a + (dist - full) / v;
}

export interface ContactPlan {
  x: number;          // where the ball is met
  y: number;
  z: number;
  t: number;          // seconds after the shot was hit
  forehand: boolean;  // ball on the player's right
  stand: Point2;      // where the player stands to meet it
  boost: number;      // speed and acceleration multiplier needed to get there (1 = normal)
  reachable: boolean; // the player can get there in time, within the allowed boost
  volley: boolean;    // met before the bounce
}

export interface PlanOptions {
  /** Consider volleys (not for a serve, which must bounce) */
  allowVolley?: boolean;
  /** Most sprint boost allowed (1 = none) */
  maxBoost?: number;
}

/**
 * How far to the side of the body a ball at height z is met: the racket's
 * reach (BODY_OFFSET_X from the body center), less for a ball well above or
 * below the body center, so the strings stay on the ball
 */
export function sideOffset(z: number): number {
  const dz = z - BODY_CENTER_H;
  return Math.max(Math.sqrt(Math.max(BODY_OFFSET_X * BODY_OFFSET_X - dz * dz, 0)), MIN_SIDE_OFFSET_M);
}

/** Where player p stands to meet the ball at c, coming from `from` */
function standFor(p: number, c: Vec3, from: Point2): { stand: Point2; forehand: boolean } {
  // Forehand unless the ball is clearly on the backhand side of where they are
  const off = sideOffset(c.z);
  const forehand = (c.x - from.x) * facing(p) >= -off;
  const side = forehand ? 1 : -1;
  return { stand: { x: clamp(c.x - side * facing(p) * off, -MAX_PLAYER_X, MAX_PLAYER_X), y: c.y }, forehand };
}

/** Seconds player p needs to be standing at `stand`, from `from` */
const needS = (stand: Point2, from: Point2, reactionS: number, boost: number): number =>
  reactionS + reachTimeS(Math.hypot(stand.x - from.x, stand.y - from.y), boost) + REACH_MARGIN_S;

/**
 * Where player p meets the ball on this path. Players work from the baseline
 * inward, taking the ball on the rise: ideally where it first climbs back to
 * CONTACT_H after the bounce (or the top of the bounce, if lower). That moves
 * players with the shot: a hard, deep ball is met at the baseline (the zone's
 * back edge), a medium one just inside, and a soft or short one well into the
 * court. Only points after the first bounce, at least MIN_CONTACT_H high and
 * inside the player's zone, count. If the ideal isn't reachable after the reaction delay, take the
 * reachable point closest to it in time (for a wide ball, an earlier one: the
 * player cuts it off).
 *
 * The game promises the player gets to the ball, so if no point is reachable
 * (say, a wide shot while they're stranded on the other side), they sprint:
 * speed and acceleration go up by the smallest boost, up to MAX_BOOST, that
 * makes one reachable. Null if the ball never reaches the player's half (the
 * net, or out).
 */
export function planGroundstroke(path: PathPoint[], p: number, from: Point2, reactionS: number,
  maxBoost = MAX_BOOST): ContactPlan | null {
  const [lo, hi] = groundZoneY(p);
  const afterBounce = path.filter((q) => q.bounces === 1);
  if (afterBounce.length === 0) return null;
  let candidates = afterBounce.filter((q) => q.y >= lo && q.y <= hi && q.z >= MIN_CONTACT_H);
  if (candidates.length === 0) candidates = afterBounce.filter((q) => q.y >= lo && q.y <= hi);
  if (candidates.length === 0) return null;

  const apex = afterBounce.reduce((a, q) => (q.z > a.z ? q : a));
  const rising = afterBounce.find((q) => q.t <= apex.t && q.z >= CONTACT_H);
  const idealT = (rising ?? apex).t;
  let best: ContactPlan | null = null;
  for (let boost = 1; boost <= maxBoost + 1e-9; boost += BOOST_STEP) {
    let bestCost = Infinity;
    best = null;
    for (const q of candidates) {
      const { stand, forehand } = standFor(p, q, from);
      const late = needS(stand, from, reactionS, boost) - q.t;
      const reachable = late <= 0;
      // Reachable points by closeness to the ideal; unreachable ones only if
      // nothing is reachable, least late first
      const cost = reachable ? Math.abs(q.t - idealT) : 1e6 + late;
      if (cost < bestCost) {
        bestCost = cost;
        best = { x: q.x, y: q.y, z: q.z, t: q.t, forehand, stand, boost, reachable, volley: false };
      }
    }
    if (best?.reachable) break;
  }
  return best;
}

/**
 * Where player p can volley the ball on this path: before the bounce, on their
 * side of the net and no closer than VOLLEY_NET_DIST_M to it, between
 * MIN_VOLLEY_H and MAX_VOLLEY_H high, and reachable without a sprint. Of those,
 * the one they reach with the least running (where the ball passes closest),
 * the earlier one on a tie. Null if there's none.
 */
export function planVolley(path: PathPoint[], p: number, from: Point2, reactionS: number): ContactPlan | null {
  const [lo, hi] = zoneY(p);
  let best: ContactPlan | null = null;
  let bestRun = Infinity;
  for (const q of path) {
    if (q.bounces !== 0) break;   // the path is in time order: everything after is post-bounce
    if (q.y < lo || q.y > hi || q.z < MIN_VOLLEY_H || q.z > MAX_VOLLEY_H) continue;
    const { stand, forehand } = standFor(p, q, from);
    const run = needS(stand, from, reactionS, 1);
    if (run > q.t || run >= bestRun) continue;   // not reachable, or no shorter run than one found earlier
    bestRun = run;
    best = { x: q.x, y: q.y, z: q.z, t: q.t, forehand, stand, boost: 1, reachable: true, volley: true };
  }
  return best;
}

/**
 * Player p's plan for meeting the ball on this path: a volley (planVolley)
 * or a groundstroke (planGroundstroke). Volley when there's a volley point
 * and either the player is at the net (atNet), or the groundstroke is worse:
 * there's none, it isn't reachable, it needs a sprint, or it's only at the
 * fallback height below MIN_CONTACT_H. So a baseliner doesn't charge in to
 * volley a deep ball, and someone who came in for a short ball cuts the reply off.
 */
export function planContact(path: PathPoint[], p: number, from: Point2, reactionS: number,
  opts: PlanOptions = {}): ContactPlan | null {
  const ground = planGroundstroke(path, p, from, reactionS, opts.maxBoost ?? MAX_BOOST);
  if (!opts.allowVolley) return ground;
  const volley = planVolley(path, p, from, reactionS);
  if (!volley) return ground;
  const groundWorse = !ground || !ground.reachable || ground.boost > 1 || ground.z < MIN_CONTACT_H;
  return atNet(from) || groundWorse ? volley : ground;
}

/** Most a sprint can multiply speed and acceleration by, and the search step */
export const MAX_BOOST = 2;
const BOOST_STEP = 0.1;

// ---------------------------------------------------------------- moving

export interface Mover { x: number; y: number; vx: number; vy: number }

/** Where a moving player comes to rest when braking at amax (v^2 / 2a along v) */
export function restPoint(m: Mover, amax: number): Point2 {
  const v = Math.hypot(m.vx, m.vy);
  const k = v / (2 * amax);
  return { x: m.x + m.vx * k, y: m.y + m.vy * k };
}

/**
 * One DT step toward (tx, ty), or braking to a stop when !go. Speed is capped
 * at vmax and at what still lets the player brake in time; the change in
 * velocity is capped at amax. The sim passes the running limits (times the
 * plan's boost during a sprint) or the slower recovery ones. Keeps the player
 * inside their zone.
 */
export function moveToward(
  m: Mover, p: number, tx: number, ty: number, go: boolean,
  vmax = PLAYER_SPEED, amax = PLAYER_ACCEL,
): void {
  let wx = 0, wy = 0;
  if (go) {
    const dx = tx - m.x, dy = ty - m.y;
    const d = Math.hypot(dx, dy);
    if (d > 1e-4) {
      const s = Math.min(vmax, Math.sqrt(2 * amax * d), d / DT);
      wx = (dx / d) * s;
      wy = (dy / d) * s;
    }
  }
  let ax = wx - m.vx, ay = wy - m.vy;
  const a = Math.hypot(ax, ay);
  const maxDv = amax * DT;
  if (a > maxDv) {
    ax *= maxDv / a;
    ay *= maxDv / a;
  }
  m.vx += ax;
  m.vy += ay;
  m.x = clamp(m.x + m.vx * DT, -MAX_PLAYER_X, MAX_PLAYER_X);
  const [lo, hi] = zoneY(p);
  m.y = clamp(m.y + m.vy * DT, lo, hi);
}
