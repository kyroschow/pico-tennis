// Player input: swings and serve presses from the remotes, forwarded by the
// console. The remotes are the only human control.
//
// A player counts as controlled while their remote has been heard from within
// REMOTE_TIMEOUT_MS (heartbeats arrive every 500 ms). Uncontrolled players are
// played by the simulation's placeholder auto-player.

import { PKT, REMOTE_TIMEOUT_MS, type RemotePkt } from './protocol';

export type InputEvent =
  | { kind: 'swing'; player: number; peakDps: number; aimDps: number }
  | { kind: 'button'; player: number };

export type InputSource = 'remote' | 'auto';

export class Inputs {
  readonly lastSwingDps: [number, number] = [0, 0];
  readonly seqGaps: [number, number] = [0, 0];
  private queue: InputEvent[] = [];
  private remoteHeardAt: [number, number] = [-Infinity, -Infinity];
  private lastSeq: [number | null, number | null] = [null, null];

  /** A packet a remote sent, forwarded by the console. */
  onRemotePkt(pkt: RemotePkt, receivedAt: number): void {
    const p = pkt.player - 1;
    if (p !== 0 && p !== 1) return;
    this.remoteHeardAt[p] = receivedAt;

    const last = this.lastSeq[p];
    // Swings and presses arrive up to EVENT_SENDS times with the same seq
    // (firmware/common/tennis_net.h): act on the first copy only
    if (last !== null && pkt.seq === last) return;
    if (last !== null && ((pkt.seq - last) & 0xff) > 1) this.seqGaps[p]++;
    this.lastSeq[p] = pkt.seq;

    if (pkt.type === PKT.SWING) {
      this.lastSwingDps[p] = pkt.peakDps;
      this.queue.push({ kind: 'swing', player: p, peakDps: pkt.peakDps, aimDps: pkt.aimDps });
    } else if (pkt.type === PKT.BUTTON) {
      this.queue.push({ kind: 'button', player: p });
    }
  }

  source(p: number, now: number): InputSource {
    return now - this.remoteHeardAt[p] < REMOTE_TIMEOUT_MS ? 'remote' : 'auto';
  }

  isControlled(p: number, now: number): boolean {
    return this.source(p, now) === 'remote';
  }

  /** Events since the last call, in arrival order. */
  drain(): InputEvent[] {
    const out = this.queue;
    this.queue = [];
    return out;
  }
}
