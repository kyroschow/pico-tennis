// The game simulation: ball physics, hit window, serving and points.
//
// A close port of the original console firmware's game logic (physics_step(),
// on_swing(), hit_ball(), serve(), point_to(); Hunter-Adams-RP2040-Demos repo,
// git show a593de2:Labs/Final_Tennis/console/console.c), now run in the browser. It
// steps at a fixed DT and keeps its own clock, so it behaves the same at any
// display refresh rate and can be tested in Node.

import {
  AIM_SPREAD_M, AUTO_SERVE_MS, BALL_R, BOUNCE_COEF, BOUNCE_FRICTION, CHEER_DELAY_MS, COURT_L, DT,
  FLIGHT_AUTO_S, FLIGHT_FAST_S, FLIGHT_SLOW_S, G, HALF_W_DOUBLES, HALF_W_SINGLES, HIT_LINE_Y,
  HIT_ZONE_M, NET_DAMPING, NET_H_CENTER, NET_Y, PLAYER_SPEED, POINT_PAUSE_MS, POST_X,
  SERVICE_D, STAND_OFFSET_Y, SWING_FAST_DPS, SWING_SLOW_DPS,
} from './constants';

export const GameState = { ServeWait: 0, Rally: 1, PointOver: 2 } as const;
export type GameState = (typeof GameState)[keyof typeof GameState];

export type GameEvent =
  | { type: 'swing'; player: number; peakDps: number }  // every swing, hit or miss
  | { type: 'hit'; player: number }
  | { type: 'serve'; player: number }
  | { type: 'bounce'; loud: boolean }
  | { type: 'net' }
  | { type: 'point'; winner: number }
  | { type: 'cheer' };

export interface Vec3 { x: number; y: number; z: number }

/** What the renderer needs; copied each step so it can interpolate. */
export interface Snapshot {
  ball: Vec3;
  playerX: [number, number];
}

const clamp = (v: number, lo: number, hi: number): number => (v < lo ? lo : v > hi ? hi : v);

export class TennisSim {
  state: GameState = GameState.ServeWait;
  readonly ball: Vec3 = { x: 0, y: 0, z: 1 };
  readonly vel: Vec3 = { x: 0, y: 0, z: 0 };
  readonly playerX: [number, number] = [0, 0];
  readonly points: [number, number] = [0, 0];
  server = 0;
  lastHitter = 0;
  private bounces = 0;
  private cheered = false;
  private timeMs = 0;
  private stateTimeMs = 0;
  private pending: GameEvent[] = [];

  /**
   * isControlled(p): true while player p has a live input (remote or
   * keyboard). Uncontrolled players are the placeholder auto-player.
   */
  constructor(
    private readonly isControlled: (p: number) => boolean,
    private readonly random: () => number = Math.random,
  ) {}

  /** Events since the last call, in order. */
  takeEvents(): GameEvent[] {
    const out = this.pending;
    this.pending = [];
    return out;
  }

  snapshot(): Snapshot {
    return { ball: { ...this.ball }, playerX: [this.playerX[0], this.playerX[1]] };
  }

  resetScore(): void {
    this.points[0] = this.points[1] = 0;
    this.setState(GameState.ServeWait);
  }

  /** How far the ball is past player p's hitting line (positive = behind them). */
  ballPastLine(p: number): number {
    return p === 0 ? HIT_LINE_Y[0] - this.ball.y : this.ball.y - HIT_LINE_Y[1];
  }

  /** A swing from player p's remote (peakDps: + forehand, - backhand). */
  onSwing(p: number, peakDps: number): void {
    this.emit({ type: 'swing', player: p, peakDps });
    if (this.state === GameState.ServeWait && p === this.server) {
      this.serve(p);
      return;
    }
    const receiver = 1 - this.lastHitter;
    if (this.state !== GameState.Rally || p !== receiver) return;

    const past = this.ballPastLine(p);
    if (past < -HIT_ZONE_M || past > HIT_ZONE_M) return; // missed the window

    // early is +1 at the front of the window, -1 at the back
    const early = -past / HIT_ZONE_M;
    const speed = clamp((Math.abs(peakDps) - SWING_SLOW_DPS) / (SWING_FAST_DPS - SWING_SLOW_DPS), 0, 1);
    const T = FLIGHT_SLOW_S + speed * (FLIGHT_FAST_S - FLIGHT_SLOW_S);
    // Forehand and backhand pull the ball opposite ways
    const aim = early * AIM_SPREAD_M * (peakDps >= 0 ? 1 : -1);
    this.hitTowardOpponent(p, T, aim);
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

    // Players drift toward the ball's x, or back to the center between points
    // (the ball is held beside the server then, so following it would run away)
    const targetX = this.state === GameState.ServeWait ? 0 : b.x;
    for (let p = 0; p < 2; p++) {
      const dx = clamp(targetX - this.playerX[p], -PLAYER_SPEED * DT, PLAYER_SPEED * DT);
      this.playerX[p] = clamp(this.playerX[p] + dx, -HALF_W_DOUBLES - 1, HALF_W_DOUBLES + 1);
    }

    if (this.state === GameState.ServeWait) {
      // Hold the ball beside the server until they swing (or press serve)
      b.x = this.playerX[this.server] + 0.4;
      b.y = HIT_LINE_Y[this.server] + STAND_OFFSET_Y[this.server];
      b.z = 1;
      v.x = v.y = v.z = 0;
      // Without a live input, serve automatically
      if (!this.isControlled(this.server) && t > AUTO_SERVE_MS) this.serve(this.server);
      return;
    }

    if (this.state === GameState.PointOver) {
      if (!this.cheered && t > CHEER_DELAY_MS) {
        this.emit({ type: 'cheer' });
        this.cheered = true;
      }
      if (t > POINT_PAUSE_MS) this.setState(GameState.ServeWait);
    }

    // Ballistic flight. The ball keeps moving after a point so it rolls out.
    const prevY = b.y;
    v.z -= G * DT;
    b.x += v.x * DT;
    b.y += v.y * DT;
    b.z += v.z * DT;

    // Net: crossing the net plane below the net height
    if ((prevY - NET_Y) * (b.y - NET_Y) < 0 && b.z < NET_H_CENTER && Math.abs(b.x) < POST_X) {
      b.y = prevY;
      v.y = -NET_DAMPING * v.y;
      v.x *= NET_DAMPING;
      this.emit({ type: 'net' });
      if (this.state === GameState.Rally) this.pointTo(1 - this.lastHitter);
    }

    // Bounce
    if (b.z < BALL_R && v.z < 0) {
      b.z = BALL_R;
      v.z = -v.z * BOUNCE_COEF;
      v.x *= BOUNCE_FRICTION;
      v.y *= BOUNCE_FRICTION;
      this.emit({ type: 'bounce', loud: Math.abs(v.z) > 0.5 });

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

    if (this.state === GameState.Rally) {
      const receiver = 1 - this.lastHitter;
      const past = this.ballPastLine(receiver);
      if (!this.isControlled(receiver) && past >= 0) {
        // PLACEHOLDER: no live input for this player, so return the ball automatically
        this.hitTowardOpponent(receiver, FLIGHT_AUTO_S, -2.5 + 5 * this.random());
      } else if (past > HIT_ZONE_M) {
        this.pointTo(this.lastHitter); // the receiver let it go by
      }
    }
  }

  private emit(e: GameEvent): void {
    this.pending.push(e);
  }

  private setState(s: GameState): void {
    this.state = s;
    this.stateTimeMs = this.timeMs;
  }

  // Launch the ball from where it is so it lands at (tx, ty) after T seconds
  private hitBall(p: number, T: number, tx: number, ty: number): void {
    const b = this.ball, v = this.vel;
    v.x = (tx - b.x) / T;
    v.y = (ty - b.y) / T;
    v.z = (BALL_R - b.z) / T + 0.5 * G * T;
    this.lastHitter = p;
    this.bounces = 0;
    this.emit({ type: 'hit', player: p });
  }

  // A point deep in the opponent's half, shifted sideways by aimX
  private hitTowardOpponent(p: number, T: number, aimX: number): void {
    const ty = p === 0 ? COURT_L - 4 : 4;
    this.hitBall(p, T, clamp(aimX, -0.8 * HALF_W_SINGLES, 0.8 * HALF_W_SINGLES), ty);
  }

  private serve(p: number): void {
    const b = this.ball;
    b.x = this.playerX[p];
    b.y = HIT_LINE_Y[p] + STAND_OFFSET_Y[p];
    b.z = 2.5; // top of the toss
    const ty = p === 0 ? NET_Y + 0.8 * SERVICE_D : NET_Y - 0.8 * SERVICE_D;
    this.hitBall(p, 0.9, 0, ty);
    this.emit({ type: 'serve', player: p });
    this.setState(GameState.Rally);
  }

  private pointTo(p: number): void {
    this.points[p]++;
    this.cheered = false;
    this.setState(GameState.PointOver);
    this.emit({ type: 'point', winner: p });
    // TODO: tennis scoring (15/30/40, deuce, games, sets) and changing servers
  }
}
