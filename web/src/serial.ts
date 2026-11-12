// Web Serial link to the tennis console (USB CDC on the Pico W).
//
// Opens the port, splits the byte stream into messages, checks them, and hands
// decoded messages to onMessage. Also pings the console every second and
// reopens the port when the same console is plugged back in.

import {
  FrameSplitter, MSG, PROTO_VERSION, REMOTE_PKT_PAYLOAD,
  decodeLog, decodePong, decodeRemotePkt, encodePing, parseEnvelope,
  type RemotePkt,
} from './protocol';

// The SDK's USB CDC device uses the Raspberry Pi vendor ID
const PICO_FILTER: SerialPortFilter = { usbVendorId: 0x2e8a };

// The console says hello on connect and forwards remote heartbeats, so a
// silent port this long after opening probably isn't a tennis console
const NO_CONSOLE_MS = 2500;

export type LinkStatus =
  | { kind: 'unsupported' }
  | { kind: 'idle' }
  | { kind: 'connecting' }
  | { kind: 'open' }
  | { kind: 'silent'; long: boolean }        // open, but nothing valid received yet
  | { kind: 'version'; firmware: number }    // firmware speaks another protocol version
  | { kind: 'lost' }                         // unplugged; will reopen when it comes back
  | { kind: 'error'; message: string };

export interface LinkStats {
  messages: number;
  badMessages: number;
  rttMs: number | null;
}

export interface LinkHandlers {
  onRemotePkt(pkt: RemotePkt, receivedAt: number): void;
  onLog(text: string): void;
  onStatus(status: LinkStatus): void;
}

export const serialSupported = (): boolean => 'serial' in navigator;

export class ConsoleLink {
  readonly stats: LinkStats = { messages: 0, badMessages: 0, rttMs: null };

  private port: SerialPort | null = null;
  private reader: ReadableStreamDefaultReader<Uint8Array> | null = null;
  private readDone: Promise<void> = Promise.resolve();
  private writeChain: Promise<void> = Promise.resolve();
  private splitter = new FrameSplitter();
  private pingTimer: number | undefined;
  private silenceTimer: number | undefined;
  private closing = false;
  private validSinceOpen = false;   // a message failing before the first good one is a partial we joined mid-way
  private status: LinkStatus = { kind: 'idle' };

  constructor(private readonly handlers: LinkHandlers) {
    if (!serialSupported()) {
      this.setStatus({ kind: 'unsupported' });
      return;
    }
    navigator.serial.addEventListener('disconnect', (e) => {
      if (e.target === this.port) void this.handleUnplug();
    });
    navigator.serial.addEventListener('connect', (e) => {
      // A replugged console may come back as a new SerialPort object, so match by USB IDs
      const port = e.target as SerialPort;
      const was = this.port?.getInfo();
      const now = port.getInfo();
      if (this.status.kind === 'lost' && was && now.usbVendorId === was.usbVendorId && now.usbProductId === was.usbProductId) {
        void this.open(port);
      }
    });
  }

  get current(): LinkStatus {
    return this.status;
  }

  /** Reopen a console this site was already allowed to use, without a prompt. */
  async reconnectKnown(): Promise<boolean> {
    if (!serialSupported()) return false;
    const ports = await navigator.serial.getPorts();
    const pico = ports.find((p) => p.getInfo().usbVendorId === PICO_FILTER.usbVendorId);
    if (!pico) return false;
    await this.open(pico);
    return true;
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

  /** Close the port and drop this site's permission for it. */
  async forget(): Promise<void> {
    const port = this.port;
    await this.close();
    this.port = null;
    if (port && 'forget' in port) await port.forget();
    this.setStatus({ kind: 'idle' });
  }

  async close(): Promise<void> {
    this.closing = true;
    this.stopTimers();
    try { await this.reader?.cancel(); } catch { /* already gone */ }
    await this.readDone;
    try { await this.port?.close(); } catch { /* already closed */ }
    this.closing = false;
    if (this.status.kind !== 'lost') this.setStatus({ kind: 'idle' });
  }

  /** Queue bytes for the console. Writes go out one at a time, in order. */
  send(bytes: Uint8Array): void {
    const port = this.port;
    if (!port?.writable || !this.isOpen()) return;
    this.writeChain = this.writeChain.then(async () => {
      if (!port.writable) return;
      const writer = port.writable.getWriter();
      try { await writer.write(bytes); } catch { /* port went away; status handles it */ }
      finally { writer.releaseLock(); }
    });
  }

  private isOpen(): boolean {
    return this.status.kind === 'open' || this.status.kind === 'silent';
  }

  private async open(port: SerialPort): Promise<void> {
    this.port = port;
    this.setStatus({ kind: 'connecting' });
    try {
      // The baud rate is ignored for USB CDC, but open() requires one
      await port.open({ baudRate: 115200 });
      // The console only sends while DTR is asserted
      await port.setSignals({ dataTerminalReady: true });
    } catch (err) {
      const message = err instanceof DOMException && err.name === 'InvalidStateError'
        ? 'The port is already open in this page.'
        : 'Could not open the port. Close any serial monitor or other tab using it.';
      this.setStatus({ kind: 'error', message });
      return;
    }
    this.splitter.reset();
    this.validSinceOpen = false;
    this.setStatus({ kind: 'silent', long: false });
    this.readDone = this.readLoop(port);
    this.startTimers();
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
        // Non-fatal errors (e.g. a framing or buffer error) end this reader;
        // the loop gets a new one. A lost device leaves port.readable null.
      } finally {
        reader.releaseLock();
        this.reader = null;
      }
    }
  }

  private handleChunk(chunk: Uint8Array): void {
    const receivedAt = performance.now();
    for (const frame of this.splitter.push(chunk)) {
      const msg = parseEnvelope(frame);
      if (!msg.ok) {
        if (!this.validSinceOpen && msg.error !== 'version') continue;
        this.stats.badMessages++;
        if (msg.error === 'version') this.setStatus({ kind: 'version', firmware: msg.version ?? -1 });
        continue;
      }
      this.stats.messages++;
      this.validSinceOpen = true;
      if (this.status.kind === 'silent') this.setStatus({ kind: 'open' });

      switch (msg.type) {
        case MSG.REMOTE_PKT:
          if (msg.payloadLength === REMOTE_PKT_PAYLOAD) this.handlers.onRemotePkt(decodeRemotePkt(msg.dv), receivedAt);
          break;
        case MSG.PONG: {
          const { browserMs } = decodePong(msg.dv);
          this.stats.rttMs = ((Math.floor(receivedAt) >>> 0) - browserMs) >>> 0;
          break;
        }
        case MSG.LOG:
          this.handlers.onLog(decodeLog(msg.dv, msg.payloadLength));
          break;
        default:
          this.stats.badMessages++;
      }
    }
  }

  private async handleUnplug(): Promise<void> {
    this.setStatus({ kind: 'lost' });
    this.stopTimers();
    await this.readDone;
  }

  private startTimers(): void {
    this.stopTimers();
    this.pingTimer = window.setInterval(() => this.send(encodePing(Math.floor(performance.now()))), 1000);
    this.silenceTimer = window.setTimeout(() => {
      if (this.status.kind === 'silent') this.setStatus({ kind: 'silent', long: true });
    }, NO_CONSOLE_MS);
  }

  private stopTimers(): void {
    window.clearInterval(this.pingTimer);
    window.clearTimeout(this.silenceTimer);
  }

  private setStatus(status: LinkStatus): void {
    this.status = status;
    this.handlers.onStatus(status);
  }
}

export function describeStatus(status: LinkStatus): string {
  switch (status.kind) {
    case 'unsupported': return 'Web Serial is not available. Open this page in Chrome or Edge on a desktop.';
    case 'idle': return 'Not connected. Click Connect and pick "Pico Tennis Console".';
    case 'connecting': return 'Connecting...';
    case 'open': return 'Console connected.';
    case 'silent': return status.long
      ? 'Port open, but no tennis console messages. Is this the right port, with the console firmware?'
      : 'Port open, waiting for the console...';
    case 'version': return `Firmware speaks protocol v${status.firmware}, this page speaks v${PROTO_VERSION}. Update one of them.`;
    case 'lost': return 'Console unplugged. Plug it back in to reconnect.';
    case 'error': return status.message;
  }
}
