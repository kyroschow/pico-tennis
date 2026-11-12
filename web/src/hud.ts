// The HTML overlay: score box (as on the VGA console), link status, stats.
// Each element is only touched when its text changes.

import type { InputSource } from './input';
import { describeStatus, type LinkStats, type LinkStatus } from './serial';

export interface HudState {
  points: [number, number];
  server: number;
  sources: [InputSource, InputSource];
  lastSwingDps: [number, number];
  link: LinkStatus;
  stats: LinkStats;
  fps: number;
  lastLog: string;
}

const SOURCE_LABEL: Record<InputSource, string> = { remote: 'remote', keyboard: 'keyboard', auto: 'auto' };

function el(id: string): HTMLElement {
  const e = document.getElementById(id);
  if (!e) throw new Error(`missing #${id}`);
  return e;
}

export class Hud {
  private readonly cache = new Map<HTMLElement, string>();
  private readonly score = [el('score-p1'), el('score-p2')];
  private readonly swing = el('swing');
  private readonly status = el('link-status');
  private readonly statusBox = el('link');
  private readonly stats = el('stats');
  private readonly log = el('console-log');

  update(s: HudState): void {
    for (let p = 0; p < 2; p++) {
      const serving = s.server === p ? '*' : ' ';
      this.set(this.score[p], `${serving}P${p + 1} ${String(s.points[p]).padStart(2, ' ')}  ${SOURCE_LABEL[s.sources[p]]}`);
    }
    this.set(this.swing, `swing P1 ${s.lastSwingDps[0]}  P2 ${s.lastSwingDps[1]} dps`);
    this.set(this.status, describeStatus(s.link));
    this.statusBox.dataset.kind = s.link.kind;

    const rtt = s.stats.rttMs === null ? '-' : `${s.stats.rttMs} ms`;
    this.set(this.stats, `RTT ${rtt} · ${s.stats.messages} msgs · ${s.stats.badMessages} bad · ${s.fps.toFixed(0)} fps`);
    this.set(this.log, s.lastLog);
  }

  private set(e: HTMLElement, text: string): void {
    if (this.cache.get(e) === text) return;
    this.cache.set(e, text);
    e.textContent = text;
  }
}
