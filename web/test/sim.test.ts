import { describe, expect, it } from 'vitest';
import { HALF_W_SINGLES, NET_Y, SERVICE_D } from '../src/game/constants';
import { GameState, TennisSim, type GameEvent } from '../src/game/sim';

/** Step until done() or the step budget runs out; returns all events. */
function run(sim: TennisSim, steps: number, done: () => boolean = () => false): GameEvent[] {
  const events: GameEvent[] = [];
  for (let i = 0; i < steps && !done(); i++) {
    sim.step();
    events.push(...sim.takeEvents());
  }
  return events;
}

const fixedRandom = () => 0.5;

describe('TennisSim', () => {
  it('auto-serves without input, and the serve lands in the receiver service box', () => {
    const sim = new TennisSim(() => false, fixedRandom);
    let firstBounce: { x: number; y: number } | null = null;
    for (let i = 0; i < 600 && !firstBounce; i++) {
      sim.step();
      if (sim.takeEvents().some((e) => e.type === 'bounce')) firstBounce = { x: sim.ball.x, y: sim.ball.y };
    }
    expect(firstBounce).not.toBeNull();
    expect(firstBounce!.y).toBeGreaterThan(NET_Y);
    expect(firstBounce!.y).toBeLessThan(NET_Y + SERVICE_D);
    expect(Math.abs(firstBounce!.x)).toBeLessThan(HALF_W_SINGLES);
  });

  it('keeps a rally going between two auto-players', () => {
    const sim = new TennisSim(() => false, fixedRandom);
    const events = run(sim, 60 * 15);
    expect(events.filter((e) => e.type === 'hit').length).toBeGreaterThan(8);
    expect(sim.points).toEqual([0, 0]);
  });

  it('gives the point to the server when a controlled receiver never swings', () => {
    const sim = new TennisSim((p) => p === 1, fixedRandom);
    const events = run(sim, 60 * 6, () => sim.state === GameState.PointOver);
    expect(events.some((e) => e.type === 'point' && e.winner === 0)).toBe(true);
    expect(sim.points).toEqual([1, 0]);
  });

  it('returns the ball when the receiver swings inside the hit window', () => {
    const sim = new TennisSim((p) => p === 1, fixedRandom);
    run(sim, 60 * 6, () => sim.state === GameState.Rally && sim.lastHitter === 0 && sim.ballPastLine(1) > -0.5);
    expect(sim.ballPastLine(1)).toBeGreaterThan(-0.5);
    sim.onSwing(1, 1200);
    const events = sim.takeEvents();
    expect(events).toContainEqual({ type: 'swing', player: 1, peakDps: 1200, aimDps: 0 });
    expect(events).toContainEqual({ type: 'hit', player: 1 });
    expect(sim.lastHitter).toBe(1);
    expect(sim.vel.y).toBeLessThan(0); // heading back toward player 1
  });

  it("aims with the remote's gyro X: the receiver's left, straight, or right", () => {
    const vx: Record<string, number> = {};
    for (const [name, aimDps] of [['left', 500], ['straight', 0], ['right', -500]] as const) {
      const sim = new TennisSim((p) => p === 1, fixedRandom);
      run(sim, 60 * 6, () => sim.state === GameState.Rally && sim.lastHitter === 0 && sim.ballPastLine(1) > -0.5);
      sim.onSwing(1, 1200, aimDps);
      expect(sim.lastHitter).toBe(1);
      vx[name] = sim.vel.x;
    }
    // Player 1 faces -y, so their left is +x; straight keeps the ball's x
    expect(vx.straight).toBeCloseTo(0, 6);
    expect(vx.left).toBeGreaterThan(1);
    expect(vx.right).toBeLessThan(-1);
  });

  it('ignores a swing while the ball is still far away', () => {
    const sim = new TennisSim((p) => p === 1, fixedRandom);
    run(sim, 60 * 3, () => sim.state === GameState.Rally);
    expect(sim.state).toBe(GameState.Rally);
    sim.onSwing(1, 1200);
    const events = sim.takeEvents();
    expect(events).toEqual([{ type: 'swing', player: 1, peakDps: 1200, aimDps: 0 }]);
    expect(sim.lastHitter).toBe(0);
  });

  it('lets a controlled server serve with a swing or the button', () => {
    const sim = new TennisSim(() => true, fixedRandom);
    run(sim, 120);
    expect(sim.state).toBe(GameState.ServeWait); // no auto-serve for a controlled server
    sim.onButton(0);
    expect(sim.state).toBe(GameState.Rally);
    expect(sim.takeEvents().map((e) => e.type)).toEqual(['hit', 'serve']);
  });
});
