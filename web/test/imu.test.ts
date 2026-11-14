// The IMU dashboard's line format, mirrored from firmware/remote/remote.c
// ("IMU dashboard"), and its sample buffer.

import { describe, expect, it } from 'vitest';
import { LineSplitter, lpfTimeConstantMs, parseLine } from '../src/imu/lines';
import { Trace } from '../src/imu/trace';

const bytes = (s: string): Uint8Array => new TextEncoder().encode(s);

describe('parseLine', () => {
  it('converts a sample to g and deg/s', () => {
    expect(parseLine('$I,1234,-981,20,1003,-15234,5,19999')).toEqual([
      { kind: 'sample', tick: 1234, v: [-0.981, 0.02, 1.003, -1523.4, 0.5, 1999.9] },
    ]);
  });

  it('reads swing marks and settings', () => {
    expect(parseLine('$S,5000,-1520,140')).toEqual([{ kind: 'swing', tick: 5000, peakDps: -1520, durationMs: 140 }]);
    expect(parseLine('$C,1,500,3,2000,16,2,1,300,150,0')).toEqual([{
      kind: 'config', player: 1, rateHz: 500, lpfShift: 3, gyroFsDps: 2000, accelFsG: 16,
      swingAxis: 2, swingSign: 1, swingStartDps: 300, swingEndDps: 150, dropped: 0,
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
    for (const bad of ['$I,1,2,3', '$I,1,2,3,4,5,6,x', '$Q,1', '$S,1,2,3,4']) {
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
    t.addSwing(100, 900, 120);
    expect(t.push(2, v(2))).toBe(false);
    expect(t.length).toBe(1);
    expect(t.swings).toEqual([]);
  });

  it('exports the visible range as CSV', () => {
    const t = new Trace(10);
    for (let i = 1; i <= 4; i++) t.push(i * 2, v(i / 4));
    t.addSwing(6, 1500, 100);
    expect(t.toCsv(4, 6)).toBe(
      'tick_ms,ax_g,ay_g,az_g,gx_dps,gy_dps,gz_dps\n4,0.5,0,0,0,0,0\n6,0.75,0,0,0,0,0\n' +
      '\nswing_peak_tick_ms,peak_dps,duration_ms\n6,1500,100\n',
    );
  });
});
