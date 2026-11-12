// Player input: swings and serve presses from the remotes (forwarded by the
// console), plus a keyboard fallback for playing without hardware.
//
// A player counts as controlled while their remote has been heard from within
// REMOTE_TIMEOUT_MS (heartbeats arrive every 500 ms), or they pressed a game
// key recently. Uncontrolled players are played by the simulation's
// placeholder auto-player.

import { PKT, REMOTE_TIMEOUT_MS, type RemotePkt } from './protocol';

export type InputEvent =
  | { kind: 'swing'; player: number; peakDps: number }
  | { kind: 'button'; player: number };

export type InputSource = 'remote' | 'keyboard' | 'auto';

const KEYBOARD_TIMEOUT_MS = 10_000;
const KEYBOARD_SWING_DPS = 1000;

// key -> what it does; player 0 is P1 (near side)
const KEYMAP: Record<string, InputEvent> = {
  KeyF: { kind: 'swing', player: 0, peakDps: KEYBOARD_SWING_DPS },   // P1 forehand
  KeyD: { kind: 'swing', player: 0, peakDps: -KEYBOARD_SWING_DPS },  // P1 backhand
  Space: { kind: 'button', player: 0 },                             // P1 serve
  KeyJ: { kind: 'swing', player: 1, peakDps: KEYBOARD_SWING_DPS },   // P2 forehand
  KeyK: { kind: 'swing', player: 1, peakDps: -KEYBOARD_SWING_DPS },  // P2 backhand
  Enter: { kind: 'button', player: 1 },                             // P2 serve
};

export class Inputs {
  readonly lastSwingDps: [number, number] = [0, 0];
  readonly seqGaps: [number, number] = [0, 0];
  private queue: InputEvent[] = [];
  private remoteHeardAt: [number, number] = [-Infinity, -Infinity];
  private keyboardAt: [number, number] = [-Infinity, -Infinity];
  private lastSeq: [number | null, number | null] = [null, null];

  /** A packet a remote sent, forwarded by the console. */
  onRemotePkt(pkt: RemotePkt, receivedAt: number): void {
    const p = pkt.player - 1;
    if (p !== 0 && p !== 1) return;
    this.remoteHeardAt[p] = receivedAt;

    const last = this.lastSeq[p];
    if (last !== null && ((pkt.seq - last) & 0xff) > 1) this.seqGaps[p]++;
    this.lastSeq[p] = pkt.seq;

    if (pkt.type === PKT.SWING) {
      this.lastSwingDps[p] = pkt.peakDps;
      this.queue.push({ kind: 'swing', player: p, peakDps: pkt.peakDps });
    } else if (pkt.type === PKT.BUTTON) {
      this.queue.push({ kind: 'button', player: p });
    }
  }

  attachKeyboard(target: Window): void {
    target.addEventListener('keydown', (e) => {
      const action = KEYMAP[e.code];
      if (!action || e.repeat || e.metaKey || e.ctrlKey || e.altKey) return;
      e.preventDefault(); // Space and Enter would otherwise click a focused button
      this.keyboardAt[action.player] = performance.now();
      if (action.kind === 'swing') this.lastSwingDps[action.player] = action.peakDps;
      this.queue.push(action);
    });
  }

  source(p: number, now: number): InputSource {
    if (now - this.remoteHeardAt[p] < REMOTE_TIMEOUT_MS) return 'remote';
    if (now - this.keyboardAt[p] < KEYBOARD_TIMEOUT_MS) return 'keyboard';
    return 'auto';
  }

  isControlled(p: number, now: number): boolean {
    return this.source(p, now) !== 'auto';
  }

  /** Events since the last call, in arrival order. */
  drain(): InputEvent[] {
    const out = this.queue;
    this.queue = [];
    return out;
  }
}
