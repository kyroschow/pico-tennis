// Remote packets -> input events (src/input.ts)
// ################## BEGIN AI-GENERATED CODE ##################
import { describe, expect, it } from 'vitest';
import { Inputs } from '../src/input';
import { PKT, type RemotePkt } from '../src/protocol';

const pkt = (seq: number, type: number = PKT.HEARTBEAT): RemotePkt => ({
  consoleMs: 0, type, player: 1, seq, remoteMs: 0, peakDps: 900, durationMs: 50,
  pitchDeg: 0, rollDeg: 0, aimDps: 0, peakG: 3,
});

describe('Inputs', () => {
  it('acts on a resent swing once', () => {
    const inputs = new Inputs();
    for (let i = 0; i < 3; i++) inputs.onRemotePkt(pkt(7, PKT.SWING), i * 15);
    expect(inputs.drain()).toEqual([{ kind: 'swing', player: 0, peakDps: 900, aimDps: 0 }]);
    // ...but every copy counts as hearing from the remote
    expect(inputs.isControlled(0, 30 + 1999)).toBe(true);
  });

  it('counts lost packets as gaps, not resends', () => {
    const inputs = new Inputs();
    inputs.onRemotePkt(pkt(1), 0);
    inputs.onRemotePkt(pkt(1), 1);
    inputs.onRemotePkt(pkt(4), 2);
    expect(inputs.seqGaps[0]).toBe(1);
  });
});
// ################### END AI-GENERATED CODE ###################
