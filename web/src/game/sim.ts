// The game simulation: ball physics, hit window, serving, points and player
// movement.
//
// Started as a close port of the original console firmware's game logic
// (physics_step(), on_swing(), hit_ball(), serve(), point_to(); Hunter-Adams-
// RP2040-Demos repo, git show a593de2:Labs/Final_Tennis/console/console.c).
// Player movement and shot depth follow PLAN.md, "Player movement"
// (movement.ts). It steps at a fixed DT and keeps its own clock, so it behaves
// the same at any display refresh rate and can be tested in Node.

import {
  AUTO_SERVE_MS, CHEER_DELAY_MS, COURT_L, DT, FLIGHT_FAST_S, FLIGHT_SLOW_S, HALF_W_SINGLES,
  HIT_LINE_Y, HIT_ZONE_M, NET_Y, PLAYER_ACCEL, PLAYER_SPEED, POINT_PAUSE_MS, REACTION_MS, RECOVER_ACCEL,
  RECOVER_SPEED, SERVE_FLIGHT_S, SERVE_TARGET_X,
  SERVICE_D, SPLIT_STEP_MS, SWING_FAST_DPS, SWING_SLOW_DPS, VOLLEY_HIT_ZONE_M, VOLLEY_PACE,
} from './constants';
import {
  facing, launchVelocity, moveToward, netClearingFlightTime, planContact, planGroundstroke, predictPath,
  recoveryPosition, restPoint, returnSpot, serveSpot, shotLanding, swingAimX, type ContactPlan, type Mover,
  type Point2,
} from './movement';
import { stepBall, type Vec3 } from './physics';

export type { Vec3 } from './physics';

export const GameState = { ServeWait: 0, Rally: 1, PointOver: 2 } as const;
export type GameState = (typeof GameState)[keyof typeof GameState];

export type GameEvent =
  | { type: 'swing'; player: number; peakDps: number; aimDps: number }  // every swing, hit or miss
  | { type: 'hit'; player: number }
  | { type: 'serve'; player: number }
  | { type: 'bounce'; loud: boolean }
  | { type: 'net' }
  | { type: 'point'; winner: number }
  | { type: 'cheer' };

/** What the renderer needs; copied each step so it can interpolate. */
export interface Snapshot {
  ball: Vec3;
  playerX: [number, number];
  playerY: [number, number];
  /** Which side each player holds the racket on: true = forehand (their right) */
  forehand: [boolean, boolean];
  /**
   * Each player's stroke clock: seconds from their planned contact (negative
   * before it) while they're the receiver, or since their last hit; null if
   * they haven't hit yet
   */
  swingTau: [number | null, number | null];
  /** The receiver's planned contact point (null for the hitter, or between points) */
  contact: [Vec3 | null, Vec3 | null];
  /** Each player's stroke is a volley (a short punch), kept through the follow-through */
  volley: [boolean, boolean];
}

const clamp = (v: number, lo: number, hi: number): number => (v < lo ? lo : v > hi ? hi : v);

export class TennisSim {
  state: GameState = GameState.ServeWait;
  readonly ball: Vec3 = { x: 0, y: 0, z: 1 };
  readonly vel: Vec3 = { x: 0, y: 0, z: 0 };
  readonly players: [Mover, Mover];
  /** Where each player is heading */
  readonly targets: [Point2, Point2];
  /** The receiver's plan for the shot in flight (null for the hitter, or between points) */
  readonly plans: [ContactPlan | null, ContactPlan | null] = [null, null];
  readonly points: [number, number] = [0, 0];
  server = 0;
  lastHitter = 0;
  private bounces = 0;
  private cheered = false;
  private timeMs = 0;
  private stateTimeMs = 0;
  // Movement timing: a player doesn't move before holdUntilMs (reaction
  // delay), and stops from stopAtMs (split step, or the point is over)
  private readonly holdUntilMs: [number, number] = [0, 0];
  private readonly stopAtMs: [number, number] = [Infinity, Infinity];
  /** True for the player who just hit, while they jog back toward the center */
  readonly recovering: [boolean, boolean] = [false, false];
  /** Racket side: the receiver's planned side, kept after they hit until their next plan */
  readonly forehand: [boolean, boolean] = [true, true];
  // For the stroke animation: when the receiver's planned contact is, and when each player last hit
  private readonly contactAtMs: [number, number] = [0, 0];
  private readonly lastHitMs: [number, number] = [-Infinity, -Infinity];
  /** Each player's last plan was a volley: for the stroke, and where they recover to */
  readonly volleyStroke: [boolean, boolean] = [false, false];
  // A missed volley: the groundstroke the receiver chases while the volley
  // window is still open, and when it was planned (its t counts from then)
  private chase: ContactPlan | null = null;
  private chaseFromMs = 0;
  private serveX = 0;
  private pending: GameEvent[] = [];

  /**
   * isControlled(p): true while player p's remote is connected.
   * Uncontrolled players are the placeholder auto-player.
   */
  constructor(
    private readonly isControlled: (p: number) => boolean,
    private readonly random: () => number = Math.random,
  ) {
    const s = serveSpot(0), r = returnSpot(1, -SERVE_TARGET_X);
    this.players = [{ x: s.x, y: s.y, vx: 0, vy: 0 }, { x: r.x, y: r.y, vx: 0, vy: 0 }];
    this.targets = [{ ...s }, { ...r }];
    this.enterServeWait();
  }

  get playerX(): [number, number] {
    return [this.players[0].x, this.players[1].x];
  }

  get playerY(): [number, number] {
    return [this.players[0].y, this.players[1].y];
  }

  /** See Snapshot.swingTau */
  private swingTau(p: number): number | null {
    if (this.plans[p]) return (this.timeMs - this.contactAtMs[p]) / 1000;
    if (this.lastHitMs[p] > -Infinity) return (this.timeMs - this.lastHitMs[p]) / 1000;
    return null;
  }

  /** Events since the last call, in order. */
  takeEvents(): GameEvent[] {
    const out = this.pending;
    this.pending = [];
    return out;
  }

  snapshot(): Snapshot {
    return {
      ball: { ...this.ball },
      playerX: this.playerX,
      playerY: this.playerY,
      forehand: [this.forehand[0], this.forehand[1]],
      swingTau: [this.swingTau(0), this.swingTau(1)],
      contact: [0, 1].map((p) => {
        const c = this.plans[p];
        return c ? { x: c.x, y: c.y, z: c.z } : null;
      }) as [Vec3 | null, Vec3 | null],
      volley: [this.volleyStroke[0], this.volleyStroke[1]],
    };
  }

  resetScore(): void {
    this.points[0] = this.points[1] = 0;
    this.enterServeWait();
  }

  /**
   * How far the ball is past player p's contact point along the court
   * (positive = behind them). Measured from the planned contact point, or
   * the baseline when there's no plan.
   */
  ballPastLine(p: number): number {
    const line = this.plans[p]?.y ?? HIT_LINE_Y[p];
    return facing(p) * (line - this.ball.y);
  }

  /**
   * A swing from player p's remote. peakDps is its strength (300..1500, from
   * the peak acceleration), aimDps gyro X at that peak: + left, - right.
   */
  onSwing(p: number, peakDps: number, aimDps = 0): void {
    this.emit({ type: 'swing', player: p, peakDps, aimDps });
    if (this.state === GameState.ServeWait && p === this.server) {
      this.serve(p);
      return;
    }
    const receiver = 1 - this.lastHitter;
    const plan = this.plans[p];
    if (this.state !== GameState.Rally || p !== receiver || !plan) return;
    // A volley is hit before the bounce, a groundstroke after it
    if (this.bounces !== (plan.volley ? 0 : 1)) return;

    const zone = plan.volley ? VOLLEY_HIT_ZONE_M : HIT_ZONE_M;
    const past = this.ballPastLine(p);
    if (past < -zone || past > zone) return; // missed the window

    // Strength sets depth and pace; the remote's twist (gyro X) the direction
    const speed = clamp((Math.abs(peakDps) - SWING_SLOW_DPS) / (SWING_FAST_DPS - SWING_SLOW_DPS), 0, 1);
    this.hitTowardOpponent(p, speed, swingAimX(p, this.ball, speed, aimDps), plan.volley ? VOLLEY_PACE : 1);
  }

  /** The serve button on player p's remote. */
  onButton(p: number): void {
    if (this.state === GameState.ServeWait && p === this.server) this.serve(p);
  }

  /** Advance the game by one fixed step of DT seconds. */
  step(): void {
    this.timeMs += DT * 1000;
    const t = this.timeMs - this.stateTimeMs;
    const b = this.ball, v = this.vel;

    for (let p = 0; p < 2; p++) {
      const go = this.timeMs >= this.holdUntilMs[p] && this.timeMs < this.stopAtMs[p];
      // Recovering after a hit: a jog. Otherwise full speed, and a receiver
      // whose plan needs a sprint gets it for this shot only.
      const boost = this.plans[p]?.boost ?? 1;
      const [vmax, amax] = this.recovering[p]
        ? [RECOVER_SPEED, RECOVER_ACCEL]
        : [PLAYER_SPEED * boost, PLAYER_ACCEL * boost];
      moveToward(this.players[p], p, this.targets[p].x, this.targets[p].y, go, vmax, amax);
    }

    if (this.state === GameState.ServeWait) {
      // Hold the ball beside the server (on their right) until they swing or press serve
      const s = this.players[this.server];
      b.x = s.x + 0.4 * facing(this.server);
      b.y = s.y;
      b.z = 1;
      v.x = v.y = v.z = 0;
      // Without a live input, serve automatically once at the serving spot
      const spot = this.targets[this.server];
      const ready = Math.hypot(s.x - spot.x, s.y - spot.y) < 0.2 || t > 3 * AUTO_SERVE_MS;
      if (!this.isControlled(this.server) && t > AUTO_SERVE_MS && ready) this.serve(this.server);
      return;
    }

    if (this.state === GameState.PointOver) {
      if (!this.cheered && t > CHEER_DELAY_MS) {
        this.emit({ type: 'cheer' });
        this.cheered = true;
      }
      if (t > POINT_PAUSE_MS) {
        this.enterServeWait();
        return;
      }
    }

    // Ballistic flight. The ball keeps moving after a point so it rolls out.
    const r = stepBall(b, v);
    if (r.net) {
      this.emit({ type: 'net' });
      if (this.state === GameState.Rally) this.pointTo(1 - this.lastHitter);
    }
    if (r.bounced) {
      this.emit({ type: 'bounce', loud: Math.abs(r.bounceVz) > 0.5 });
      if (this.state === GameState.Rally) {
        const receiver = 1 - this.lastHitter;
        this.bounces++;
        if (this.bounces === 1) {
          // First bounce must land in the receiver's half, inside the singles lines
          const inHalf = receiver === 0 ? b.y >= 0 && b.y < NET_Y : b.y > NET_Y && b.y <= COURT_L;
          if (!inHalf || Math.abs(b.x) > HALF_W_SINGLES) this.pointTo(receiver);
        } else {
          this.pointTo(this.lastHitter); // double bounce
        }
      }
    }

    if (this.state === GameState.Rally) this.receiverStep();
  }

  // The receiver's side of the step: the auto-player's return, a missed
  // volley turning into a chase, and a ball let go by
  private receiverStep(): void {
    const r = 1 - this.lastHitter;
    const plan = this.plans[r];
    const past = this.ballPastLine(r);
    const auto = !this.isControlled(r);

    if (plan?.volley) {
      if (this.bounces === 0 && past >= 0 && auto) {
        // PLACEHOLDER: no live input for this player, so volley the ball back automatically
        this.hitTowardOpponent(r, this.random(), -2.5 + 5 * this.random(), VOLLEY_PACE);
        return;
      }
      if (past >= 0 && !this.chase) {
        // The ball is past the volley point and they haven't hit it: start
        // chasing the groundstroke now, while still taking a late volley until
        // the window closes. No reaction delay (they're watching the ball) and
        // no sprint (a missed volley isn't rescued by superhuman speed).
        this.chase = planGroundstroke(predictPath(this.ball, this.vel), r,
          restPoint(this.players[r], PLAYER_ACCEL), 0, 1);
        this.chaseFromMs = this.timeMs;
        if (this.chase?.reachable) {
          Object.assign(this.targets[r], this.chase.stand);
          this.holdUntilMs[r] = this.timeMs;
        }
      }
      if (past > VOLLEY_HIT_ZONE_M) {
        // Volley window closed: play the chase if it's reachable, else let it go
        const c = this.chase?.reachable ? this.chase : null;
        this.plans[r] = c;
        if (c) {
          this.forehand[r] = c.forehand;
          this.volleyStroke[r] = false;
          this.contactAtMs[r] = this.chaseFromMs + c.t * 1000;
        }
        this.chase = null;
      }
      return;
    }

    if (plan && this.bounces === 1) {
      if (auto && past >= 0) {
        // PLACEHOLDER: no live input for this player, so return the ball automatically
        this.hitTowardOpponent(r, this.random(), -2.5 + 5 * this.random());
      } else if (past > HIT_ZONE_M) {
        this.pointTo(this.lastHitter); // the receiver let it go by
      }
    } else if (!plan && past > HIT_ZONE_M) {
      // No plan (a missed volley with nothing to chase): the ball passed them
      this.pointTo(this.lastHitter);
    }
  }

  private emit(e: GameEvent): void {
    this.pending.push(e);
  }

  private setState(s: GameState): void {
    this.state = s;
    this.stateTimeMs = this.timeMs;
  }

  // Server to the serving spot, receiver to the return position
  private enterServeWait(): void {
    this.setState(GameState.ServeWait);
    const s = this.server, r = 1 - s;
    this.serveX = -facing(s) * SERVE_TARGET_X;   // into the diagonal box
    Object.assign(this.targets[s], serveSpot(s));
    Object.assign(this.targets[r], returnSpot(r, this.serveX));
    this.plans[0] = this.plans[1] = null;
    this.chase = null;
    this.recovering[0] = this.recovering[1] = false;
    this.forehand[0] = this.forehand[1] = true;
    this.volleyStroke[0] = this.volleyStroke[1] = false;
    for (let p = 0; p < 2; p++) {
      this.holdUntilMs[p] = this.timeMs;
      this.stopAtMs[p] = Infinity;
    }
  }

  // Launch the ball from where it is so it lands at (tx, ty) after T seconds,
  // then plan both players' movement for this shot. A serve can't be volleyed.
  private hitBall(p: number, T: number, tx: number, ty: number, isServe = false): void {
    Object.assign(this.vel, launchVelocity(this.ball, T, tx, ty));
    this.lastHitter = p;
    this.lastHitMs[p] = this.timeMs;
    this.bounces = 0;
    this.chase = null;
    this.emit({ type: 'hit', player: p });

    // Receiver: wait the reaction delay, then run to the contact point. They
    // may still be jogging from their own recovery, and brake to a stop
    // during the delay, so plan from where they'll come to rest.
    const r = 1 - p;
    const from = restPoint(this.players[r], PLAYER_ACCEL);
    const plan = planContact(predictPath(this.ball, this.vel), r, from, REACTION_MS / 1000, { allowVolley: !isServe });
    const hitterVolleyed = this.plans[p]?.volley ?? false;
    this.plans[r] = plan;
    this.plans[p] = null;
    if (plan) Object.assign(this.targets[r], plan.stand);
    this.holdUntilMs[r] = this.timeMs + REACTION_MS;
    this.stopAtMs[r] = Infinity;
    this.recovering[r] = false;
    if (plan) {
      this.forehand[r] = plan.forehand;
      this.volleyStroke[r] = plan.volley;
      this.contactAtMs[r] = this.timeMs + plan.t * 1000;
    }

    // Hitter: jog toward the center line at the depth they hit from (after a
    // volley, to the net position), and split-step before the opponent's contact
    Object.assign(this.targets[p], recoveryPosition(p, this.players[p], hitterVolleyed));
    this.recovering[p] = true;
    this.holdUntilMs[p] = this.timeMs;
    this.stopAtMs[p] = plan ? this.timeMs + plan.t * 1000 - SPLIT_STEP_MS : Infinity;
  }

  // A shot from player p: speed (0..1) sets the depth and pace, aimX the
  // width. pace (VOLLEY_PACE for a volley) scales the pace only: a volley is
  // a slower ball, not a shorter one.
  private hitTowardOpponent(p: number, speed: number, aimX: number, pace = 1): void {
    const land = shotLanding(p, speed, aimX);
    const T = netClearingFlightTime(this.ball, land.y,
      FLIGHT_SLOW_S + clamp(speed * pace, 0, 1) * (FLIGHT_FAST_S - FLIGHT_SLOW_S));
    this.hitBall(p, T, land.x, land.y);
  }

  private serve(p: number): void {
    const b = this.ball;
    b.x = this.players[p].x;
    b.y = this.players[p].y;
    b.z = 2.5; // top of the toss
    const ty = NET_Y + facing(p) * 0.8 * SERVICE_D;   // deep in the box past the net
    this.hitBall(p, netClearingFlightTime(b, ty, SERVE_FLIGHT_S), this.serveX, ty, true);
    this.emit({ type: 'serve', player: p });
    this.setState(GameState.Rally);
  }

  private pointTo(p: number): void {
    this.points[p]++;
    this.cheered = false;
    this.setState(GameState.PointOver);
    this.emit({ type: 'point', winner: p });
    // Both players pull up where they are
    this.stopAtMs[0] = this.stopAtMs[1] = this.timeMs;
    // TODO: tennis scoring (15/30/40, deuce, games, sets) and changing servers
  }
}
