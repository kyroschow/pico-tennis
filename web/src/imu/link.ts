// Web Serial link to one remote's USB serial port, for the IMU dashboard.
// Asks the remote to stream ("imu 1"), splits what comes back into lines, and
// reopens the port when the same board is plugged back in (e.g. after flashing).

import { LineSplitter, parseLine, type DashLine } from './lines';

const PICO_FILTER: SerialPortFilter = { usbVendorId: 0x2e8a };
// No data this long after asking: ask again, and tell the user after a few tries
const RETRY_MS = 1500;
const GIVE_UP_HINT_AFTER = 2;

export type RemoteLinkStatus =
  | { kind: 'unsupported' }
  | { kind: 'idle' }
  | { kind: 'connecting' }
  | { kind: 'waiting'; long: boolean }   // open, no IMU data yet
  | { kind: 'streaming' }
  | { kind: 'lost' }
  | { kind: 'error'; message: string };

export interface RemoteLinkHandlers {
  onLine(line: DashLine): void;
  onStatus(status: RemoteLinkStatus): void;
}

export class RemoteLink {
  private port: SerialPort | null = null;
  private reader: ReadableStreamDefaultReader<Uint8Array> | null = null;
  private readDone: Promise<void> = Promise.resolve();
  private writeChain: Promise<void> = Promise.resolve();
  private splitter = new LineSplitter();
  private retryTimer: number | undefined;
  private retries = 0;
  private closing = false;
  private status: RemoteLinkStatus = { kind: 'idle' };
  private lpfShift: number;

  constructor(private readonly handlers: RemoteLinkHandlers, lpfShift: number) {
    this.lpfShift = lpfShift;
    if (!('serial' in navigator)) {
      this.setStatus({ kind: 'unsupported' });
      return;
    }
    navigator.serial.addEventListener('disconnect', (e) => {
      if (e.target === this.port) void this.handleUnplug();
    });
    navigator.serial.addEventListener('connect', (e) => {
      // A reflashed remote comes back as a new SerialPort object, so match by USB IDs
      const port = e.target as SerialPort;
      const was = this.port?.getInfo();
      const now = port.getInfo();
      if (this.status.kind === 'lost' && was && now.usbVendorId === was.usbVendorId && now.usbProductId === was.usbProductId) {
        void this.open(port);
      }
    });
  }

  get current(): RemoteLinkStatus {
    return this.status;
  }

  get connected(): boolean {
    return this.status.kind === 'waiting' || this.status.kind === 'streaming';
  }

  /** Show the browser's port chooser. Must be called from a click handler. */
  async choose(): Promise<void> {
    let port: SerialPort;
    try {
      port = await navigator.serial.requestPort({ filters: [PICO_FILTER] });
    } catch {
      return; // chooser dismissed
    }
    await this.close();
    await this.open(port);
  }

  async close(): Promise<void> {
    if (!this.port) return;
    this.closing = true;
    window.clearInterval(this.retryTimer);
    if (this.connected) this.sendLine('imu 0');
    try { await this.writeChain; } catch { /* port gone */ }
    try { await this.reader?.cancel(); } catch { /* already gone */ }
    await this.readDone;
    try { await this.port.close(); } catch { /* already closed */ }
    this.closing = false;
    this.setStatus({ kind: 'idle' });
  }

  setLpfShift(shift: number): void {
    this.lpfShift = shift;
    if (this.connected) this.sendLine(`lpf ${shift}`);
  }

  private sendLine(text: string): void {
    const port = this.port;
    if (!port?.writable) return;
    const bytes = new TextEncoder().encode(text + '\n');
    this.writeChain = this.writeChain.then(async () => {
      if (!port.writable) return;
      const writer = port.writable.getWriter();
      try { await writer.write(bytes); } catch { /* port went away; status handles it */ }
      finally { writer.releaseLock(); }
    });
  }

  private askToStream(): void {
    this.sendLine(`lpf ${this.lpfShift}`);
    this.sendLine('imu 1');
  }

  private async open(port: SerialPort): Promise<void> {
    this.port = port;
    this.setStatus({ kind: 'connecting' });
    try {
      // The baud rate is ignored for USB CDC, but open() requires one.
      // The remote only streams while DTR is asserted.
      await port.open({ baudRate: 115200 });
      await port.setSignals({ dataTerminalReady: true });
    } catch (err) {
      const message = err instanceof DOMException && err.name === 'InvalidStateError'
        ? 'The port is already open in this page.'
        : 'Could not open the port. Close any serial monitor or other tab (e.g. the game page) using it.';
      this.setStatus({ kind: 'error', message });
      return;
    }
    this.splitter.reset();
    this.setStatus({ kind: 'waiting', long: false });
    this.readDone = this.readLoop(port);
    this.retries = 0;
    this.askToStream();
    window.clearInterval(this.retryTimer);
    this.retryTimer = window.setInterval(() => {
      if (this.status.kind !== 'waiting') return;
      // The remote may still have been booting, or this isn't a remote
      this.askToStream();
      if (++this.retries >= GIVE_UP_HINT_AFTER) this.setStatus({ kind: 'waiting', long: true });
    }, RETRY_MS);
  }

  private async readLoop(port: SerialPort): Promise<void> {
    while (port.readable && !this.closing) {
      const reader = port.readable.getReader();
      this.reader = reader;
      try {
        for (;;) {
          const { value, done } = await reader.read();
          if (done) break;
          if (value) this.handleChunk(value);
        }
      } catch {
        // Non-fatal errors (e.g. a buffer overrun) end this reader; the loop
        // gets a new one. A lost device leaves port.readable null.
      } finally {
        reader.releaseLock();
        this.reader = null;
      }
    }
  }

  private handleChunk(chunk: Uint8Array): void {
    for (const raw of this.splitter.push(chunk)) {
      for (const line of parseLine(raw)) {
        if ((line.kind === 'sample' || line.kind === 'config') && this.status.kind === 'waiting') {
          this.setStatus({ kind: 'streaming' });
        }
        this.handlers.onLine(line);
      }
    }
  }

  private async handleUnplug(): Promise<void> {
    window.clearInterval(this.retryTimer);
    this.setStatus({ kind: 'lost' });
    await this.readDone;
  }

  private setStatus(status: RemoteLinkStatus): void {
    this.status = status;
    this.handlers.onStatus(status);
  }
}

export function describeRemoteStatus(status: RemoteLinkStatus): string {
  switch (status.kind) {
    case 'unsupported': return 'Web Serial is not available. Open this page in Chrome or Edge on a desktop.';
    case 'idle': return 'Not connected. Plug a remote into this computer, click Connect, and pick its port.';
    case 'connecting': return 'Connecting...';
    case 'waiting': return status.long
      ? 'Port open, but no IMU data. Is this a remote (not the console) running the current tennis_remote firmware?'
      : 'Port open, asking the remote to stream...';
    case 'streaming': return 'Streaming.';
    case 'lost': return 'Remote unplugged or rebooting. It reconnects when it comes back.';
    case 'error': return status.message;
  }
}
