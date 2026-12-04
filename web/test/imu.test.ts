// The IMU dashboard's line format, mirrored from firmware/remote/remote.c
// ("IMU dashboard"), and its sample buffer.

import { describe, expect, it } from 'vitest';
import { LineSplitter, lpfTimeConstantMs, parseLine } from '../src/imu/lines';
import { ACCEL_MAG, Trace } from '../src/imu/trace';

const bytes = (s: string): Uint8Array => new TextEncoder().encode(s);

describe('parseLine', () => {
  it('converts a sample to g and deg/s', () => {
    expect(parseLine('$I,1234,-981,20,1003,-15234,5,19999')).toEqual([
      { kind: 'sample', tick: 1234, v: [-0.981, 0.02, 1.003, -1523.4, 0.5, 1999.9] },
    ]);
  });

  it('reads swing marks and settings', () => {
    expect(parseLine('$S,5000,1236,140,3120,-420')).toEqual([
      { kind: 'swing', tick: 5000, peakDps: 1236, durationMs: 140, peakG: 3.12, aimDps: -420 },
    ]);
    expect(parseLine('$C,1,500,3,2000,16,2000,1300,4000,0')).toEqual([{
      kind: 'config', player: 1, rateHz: 500, lpfShift: 3, gyroFsDps: 2000, accelFsG: 16,
      startG: 2, endG: 1.3, fastG: 4, dropped: 0,
    }]);
  });

  it('passes printf text through and skips blank lines', () => {
    expect(parseLine('P1 WiFi up, IP 192.168.4.16')).toEqual([{ kind: 'text', text: 'P1 WiFi up, IP 192.168.4.16' }]);
    expect(parseLine('')).toEqual([]);
  });

  it('splits a data record out of the middle of a text line', () => {
    // A printf from core 0 interrupted by a batch from core 1
    expect(parseLine('P1 WiFi up, IP 19$I,2,0,0,1000,0,0,0')).toEqual([
      { kind: 'text', text: 'P1 WiFi up, IP 19' },
      { kind: 'sample', tick: 2, v: [0, 0, 1, 0, 0, 0] },
    ]);
  });

  it('rejects malformed records', () => {
    for (const bad of ['$I,1,2,3', '$I,1,2,3,4,5,6,x', '$Q,1', '$S,1,2,3', '$S,1,2,3,4,5,6']) {
      expect(parseLine(bad)[0].kind).toBe('bad');
    }
  });
});

describe('LineSplitter', () => {
  it('joins lines split across chunks and strips CR', () => {
    const s = new LineSplitter();
    expect(s.push(bytes('$I,2,0,0,10'))).toEqual([]);
    expect(s.push(bytes('00,0,0,0\nhello\r\nwor'))).toEqual(['$I,2,0,0,1000,0,0,0', 'hello']);
    expect(s.push(bytes('ld\n'))).toEqual(['world']);
  });
});

describe('lpfTimeConstantMs', () => {
  it('matches x += (raw - x) >> k at 1 kHz', () => {
    expect(lpfTimeConstantMs(0)).toBe(0);
    expect(lpfTimeConstantMs(3)).toBeCloseTo(7.49, 2);
    expect(lpfTimeConstantMs(5)).toBeCloseTo(31.5, 1);
  });
});

describe('Trace', () => {
  const v = (x: number): number[] => [x, 0, 0, 0, 0, 0];

  it('keeps the newest samples in order once full', () => {
    const t = new Trace(3);
    for (let i = 1; i <= 5; i++) t.push(i * 2, v(i));
    expect(t.length).toBe(3);
    expect([0, 1, 2].map((i) => t.tickAt(i))).toEqual([6, 8, 10]);
    expect(t.values[0][t.slot(0)]).toBe(3);
    expect(t.lowerBound(7)).toBe(1);
  });

  it('starts over when the remote reboots', () => {
    const t = new Trace(10);
    t.push(100, v(1));
    t.addSwing({ tick: 100, peakDps: 900, durationMs: 120, peakG: 2.5, aimDps: 0 });
    expect(t.push(2, v(2))).toBe(false);
    expect(t.length).toBe(1);
    expect(t.swings).toEqual([]);
  });

  it('exports the visible range as CSV', () => {
    const t = new Trace(10);
    for (let i = 1; i <= 4; i++) t.push(i * 2, v(i / 4));
    t.addSwing({ tick: 6, peakDps: 1500, durationMs: 100, peakG: 4.2, aimDps: 350 });
    expect(t.toCsv(4, 6)).toBe(
      'tick_ms,ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps,a_mag_g\n4,0.5,0,0,0,0,0,0.5\n6,0.75,0,0,0,0,0,0.75\n' +
      '\nswing_peak_tick_ms,strength_dps,duration_ms,peak_g,gyro_x_dps\n6,1500,100,4.2,350\n',
    );
  });

  it('adds the total acceleration |a|, the swing detector input', () => {
    const t = new Trace(4);
    t.push(2, [0.6, 0, 0.8, 100, 0, 0]);
    expect(t.values[ACCEL_MAG][t.slot(0)]).toBeCloseTo(1, 6);
  });
});

// ################## BEGIN AI-GENERATED CODE ##################
import { AIM_DEADBAND_DPS, aimSide } from '../src/imu/aim';

describe('aimSide', () => {
  it('reads gyro X as the console does: + left, - right, straight inside the deadband', () => {
    expect(aimSide(500)).toBe(-1);
    expect(aimSide(-500)).toBe(1);
    expect(aimSide(AIM_DEADBAND_DPS)).toBe(0);
  });
});
// ################### END AI-GENERATED CODE ###################
