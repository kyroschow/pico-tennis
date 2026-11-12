# Final project: Pico W remotes, a WiFi-to-USB console, and a browser game

Decided 2026-11-12. All three boards are **Pico W (RP2040)**.

- **Remotes.** Two handheld remotes detect swings with an MPU6050 and send them over
  WiFi (UDP).
- **Console.** It is only a **bridge**. It runs the WiFi access point the remotes
  join, forwards every remote packet over its **USB cable** to a laptop, and relays
  haptic commands back to the remotes.
- **Web page.** It runs the **game, graphics, and sound**. It reads the console with
  the **Web Serial API**, is written in **TypeScript**, renders with **Three.js**,
  plays sound with **Web Audio**, and is built with **Vite** and hosted on GitHub
  Pages.
- **Link format.** Messages on the USB link are fixed-layout C structs, framed with
  **COBS** and checked with a **CRC-16**.

**Why not VGA:** the RP2040 has 264 KB of SRAM, so the VGA driver only fits
single-buffered: one 153.6 KB frame buffer, since two don't fit. Every frame would be
cleared and redrawn while it is being scanned out. On a Cortex-M0+ without an FPU,
that can't hold 60 fps without tearing.

**Why USB instead of WiFi to the browser:**

- USB doesn't lose packets, so there are no TCP retransmission stalls.
- A message reaches the laptop within about 1–2 ms.
- The console needs no web server, WebSocket code, or SHA-1.
- The laptop keeps its normal internet connection.
- The page can be hosted anywhere with HTTPS.

The alternatives considered were a WebSocket over the console's WiFi, and USB
networking (TinyUSB NCM) with the Pico serving the page.

**Why the game runs in the browser:**

- The page renders and plays sound anyway, so keeping the game state there removes
  the need to stream state or smooth over network gaps.
- The physics gets a hardware FPU and a fast edit-reload loop.
- The console firmware shrinks to the access point, two ring buffers, and USB.

The cost is course fit: the embedded work is now the remotes and the bridge (see
[Caveats](#caveats)).

## Repository layout

```
pico-tennis/
  CMakeLists.txt, pico_sdk_import.cmake   firmware CMake project (Pico SDK 2.3.0, PICO_BOARD=pico_w)
  firmware/common/      tennis_net.h (UDP packet), web_proto.h + cobs.c (USB protocol), lwIP opts, protothreads
  firmware/console/     tennis_console: access point + WiFi-to-USB bridge
  firmware/remote/      tennis_remote_p1/p2: IMU, swing detection, serve button, haptics
  web/                  the web app (TypeScript, Three.js, Vite, Vitest)
  tools/serial_dump.py  talk to the console over USB without the web app
  docs/PLAN.md          this file
  .vscode/              Pico extension + CMake Tools setup, flash/debug/web tasks
  .github/workflows/    deploy web/ to GitHub Pages
```

## Status (2026-11-12)

| Piece | State |
|---|---|
| Console bridge firmware (`firmware/console/`) | Written and builds for `pico_w`; **not yet run on hardware** |
| Protocol (`firmware/common/web_proto.h`, `firmware/common/cobs.c`) | Written; COBS, CRC, and both message directions tested on the laptop against `tools/serial_dump.py` |
| `tools/serial_dump.py` | Written; tested on the laptop, not yet against a board |
| Remotes | Unchanged code, comments updated; builds for `pico_w`; ISR timing not yet measured |
| Web app (`web/`) | Baseline written: Web Serial link, protocol, game logic ported from `console.c`, keyboard fallback, Three.js view matching the old VGA picture. 16 Vitest tests pass; type check and build pass; a headless Chrome run shows auto-rallies. **Not yet tested against a console**, not a git repo yet, no sound |

## What changes at a glance

| Part | Before (Pico 2 W, VGA) | Now (Pico W, Web Serial) |
|---|---|---|
| Boards | 3 × Pico 2 W: RP2350, Cortex-M33 with FPU, 520 KB SRAM | 3 × Pico W: RP2040, Cortex-M0+ without FPU, 264 KB SRAM |
| Build | `PICO_BOARD=pico2_w` | `PICO_BOARD=pico_w` (`build/`), the only board this repo builds for |
| Console job | Access point, physics, scoring, VGA drawing, DAC sound | Access point, forward remote packets over USB, relay haptics |
| Console cores | Core 0: WiFi, game, sound; core 1: VGA | Core 0 only: WiFi, USB, two protothreads |
| Game logic (physics, hit window, scoring) | `console.c` | Web app, `src/game/` (ported from the old `console.c`) |
| Graphics | VGA, `draw_*()` in `console.c` | Three.js scene in the web app |
| Sound | MCP4822 DAC, DDS ISR (`sound.c`) | Web Audio in the web app, through the laptop's speakers |
| Haptics | Console buzzed a remote on every swing | Page decides when (on a hit) and sends `HAPTIC`; console relays it |
| Remotes | — | Same code, rebuilt for the RP2040; recheck the ISR timing |

The old game, drawing, and sound code is in the `Hunter-Adams-RP2040-Demos` repo's git
history, where this project started:
`git show a593de2:Labs/Final_Tennis/console/console.c` and
`git show a593de2:Labs/Final_Tennis/console/sound.c`. A single-board Pico 2 test
build that still runs that code (IMU as player 1, VGA, DAC sound) is on that
repo's `final-tennis-rp2350-standalone` branch; it is not part of this repo.

## Architecture

```
 Remotes 1 and 2 (Pico W)          Console (Pico W), core 0 only        Laptop: Chrome / Edge
+-------------------------+      +-----------------------------+      +------------------------------+
| core 1: IMU 1 kHz ISR,  | UDP  | CYW43 AP + DHCP + lwIP      | USB  | page from GitHub Pages       |
|   swing detector        | ---> |   UDP 4760 -> rx ring       | CDC  |   Web Serial: COBS, CRC      |
| core 0: WiFi station,   |      | protothread_remote_rx:      | ---> |   game: physics, hit window, |
|   serve button,         | <--- |   forward each packet       | <--- |     scoring (60 Hz step)     |
|   haptic motor          | UDP  | protothread_page_link:      |      |   Three.js renderer          |
+-------------------------+      |   tud_task, PING, HAPTIC    |      |   Web Audio sound effects    |
                                 +-----------------------------+      +------------------------------+
```

The console has no game state. If the page closes, the console simply stops
forwarding until a page opens the port again.

## The protocol

Web Serial carries an unstructured byte stream, so we define the messages ourselves in
three layers:

| Layer | What it adds | Defined in |
|---|---|---|
| Payload | A fixed-layout C struct per message type, little-endian | `firmware/common/web_proto.h` (and `firmware/common/tennis_net.h` for the remote packet), mirrored in the web app's `src/protocol.ts` |
| Envelope | `version`, `type`, payload, then a CRC-16 of all of those | Same |
| Framing | COBS encoding, so no `0x00` appears inside a message, then a single `0x00` delimiter | `firmware/common/cobs.c`, `web/src/protocol.ts` |

### Envelope (before COBS)

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | Protocol version, `WEB_PROTO_VERSION` (currently 1); bump it whenever any layout changes |
| 1 | 1 | Message type |
| 2 | N | Payload, fixed size per type (variable only for `LOG`) |
| 2+N | 2 | CRC-16/CCITT-FALSE over bytes 0 .. 1+N, little-endian |

The CRC uses polynomial `0x1021` with initial value `0xFFFF`, no reflection, and no
final XOR. Its standard check value is `crc("123456789") = 0x29B1`. USB already
checks its own packets, so this CRC exists to catch the page and the firmware
disagreeing: a parser bug, a stale build, or a wrong port being picked.

Envelopes are at most 254 bytes. That keeps the COBS code simple, because a run of
254 non-zero bytes never needs splitting.

### Message types

| Type | Direction | Payload | Purpose |
|---|---|---|---|
| `0x01 REMOTE_PKT` | console → page | `web_remote_pkt_t`, 20 B | One remote packet (swing, button, heartbeat), forwarded as soon as it arrives |
| `0x02 PONG` | console → page | `web_pong_t`, 8 B | Reply to `PING`, for measuring round-trip time |
| `0x03 LOG` | console → page | text, 0–200 B | Debug text. The console sends one when a page connects |
| `0x81 PING` | page → console | `web_ping_t`, 4 B | Sent every second with the page's clock |
| `0x82 HAPTIC` | page → console | `web_haptic_t`, 4 B | Buzz one remote's motor; the console relays it as `PKT_HAPTIC` |

Types `0x80` and up go from the page to the console, so a message's direction is
obvious from its type in a dump.

### Payloads

`web_remote_pkt_t` is the remote's 16-byte `tennis_pkt_t`, unchanged, after the
console's clock at arrival. Offsets are relative to the start of the payload, which
is envelope byte 2:

| Offset | Type | Field |
|---|---|---|
| 0 | u32 | `console_ms`: console clock (ms since boot) when the packet arrived |
| 4 | u8 | `magic` (`0x7E`) |
| 5 | u8 | `type`: 1 heartbeat, 2 swing, 3 serve button |
| 6 | u8 | `player`: 1 or 2 |
| 7 | u8 | `seq`: per-remote counter, used to spot drops |
| 8 | u32 | `remote_ms`: the remote's clock when the event happened |
| 12 | i16 | `peak_dps`: swing only, peak rate on the swing axis; sign = forehand (+) / backhand (−) |
| 14 | u16 | `duration_ms`: swing only, time above the start threshold |
| 16 | i16 | `pitch_cdeg`: orientation at the event, hundredths of a degree |
| 18 | i16 | `roll_cdeg` |

The other payloads:

```c
typedef struct { uint8_t player; uint8_t reserved; uint16_t duration_ms; } web_haptic_t;  // 4 B
typedef struct { uint32_t browser_ms; uint32_t console_ms; } web_pong_t;                 // 8 B
typedef struct { uint32_t browser_ms; } web_ping_t;                                      // 4 B
```

`_Static_assert`s in `web_proto.h` pin these sizes and offsets. Every field sits at
its natural alignment.

## Data flow, end to end

### Remote → console → page (a swing)

1. **Remote.** The remote's swing detector sends a 16-byte `tennis_pkt_t` over UDP
   (`remote.c`).
2. **Copy out of lwIP.** In the lwIP background interrupt, `remote_udp_recv()` checks
   the length, magic, and player, then copies the packet and the arrival time into
   `remote_rx_ring`.
3. **Fill the struct.** `protothread_remote_rx` builds a `web_remote_pkt_t`
   (`console_ms` + the packet).
4. **Serialize.** `page_send()` writes `[version][type]`, then `memcpy`s the payload
   in, then appends the CRC, for a 24-byte envelope. It uses `memcpy`, never a cast:
   `&env[2]` isn't word-aligned, and the M0+ faults on unaligned word access.
5. **COBS encode.** This gives 25 bytes with no zeros. Adding the `0x00` makes 26
   bytes on the wire.
6. **Send.** If `tud_cdc_write_available()` has room, `tud_cdc_write()` and
   `tud_cdc_write_flush()`. If it doesn't, the packet **stays in the ring** and is
   retried on the next pass, so swings aren't dropped while a page is connected. With
   no page connected, packets are logged to the UART and discarded.
7. **USB → Chrome.** The laptop polls the Pico every 1 ms USB frame. Chrome hands the
   page's reader arbitrary chunks.
8. **Split.** The page appends each chunk to an accumulator and cuts at every `0x00`.
   Bytes before the first `0x00` after connecting are a partial message, so they're
   discarded.
9. **Decode and check.** `cobsDecode()`, then check that the length is at least 4,
   the CRC matches, and `version === WEB_PROTO_VERSION`. On a version mismatch, show
   "firmware and page don't match".
10. **Deserialize.** `decodeRemotePkt(dv)` reads the fields at the offsets above, with
    the payload starting at envelope offset 2.
11. **Use.** The packet goes onto the game's input queue, stamped with the page's
    `performance.now()`. See [Data flow inside the page](#data-flow-inside-the-page).

### Page → console → remote (HAPTIC, PING)

1. **Serialize.** The page builds the envelope with a `DataView`: version, type,
   payload. For `HAPTIC`: `setUint8(2, player)`, `setUint8(3, 0)`,
   `setUint16(4, ms, true)`.
2. **CRC.** Compute the CRC over everything so far and append it, low byte first.
3. **COBS encode** and append `0x00`.
4. **Send.** `await writer.write(bytes)`.
5. **Split.** `protothread_page_link` calls `tud_task()`, drains `tud_cdc_read()`, and
   feeds each byte to `page_rx_byte()`. That function collects bytes until `0x00` and
   discards an overlong message up to the next delimiter.
6. **Decode and check.** `page_handle_message()` does COBS decode and the CRC and
   version checks, then copies the payload into a local struct with `memcpy`.
7. **Act.**
   - `PING` → reply with `PONG`: the same `browser_ms`, plus `console_ms`.
   - `HAPTIC` → `remote_send_haptic()` sends `PKT_HAPTIC` over UDP to the address that
     player's remote last sent from. If that remote hasn't been heard from yet, the
     command is ignored.

### Test vectors

These are the same in C (`cobs.c`), Python (`tools/serial_dump.py`), and the web app's
Vitest suite:

```
CRC-16       crc("123456789") = 0x29B1

PING         browser_ms = 256
  envelope   01 81 | 00 01 00 00 | 01 f4
  wire       03 01 81 02 01 01 03 01 f4 00

HAPTIC       player 1, 80 ms
  wire       04 01 82 01 02 50 03 e8 55 00

REMOTE_PKT   console_ms 123456, swing, player 2, seq 7, remote_ms 99999,
             peak_dps -1234, duration 0, pitch -1.50°, roll 45.00°
  envelope   01 01 | 40 e2 01 00 | 7e 02 02 07 | 9f 86 01 00 | 2e fb | 00 00 | 6a ff | 94 11 | 27 8c
  wire       06 01 01 40 e2 01 08 7e 02 02 07 9f 86 01 03 2e fb 01 07 6a ff 94 11 27 8c 00
```

To decode COBS, read a code byte `c`, copy the next `c − 1` bytes, then output a
`0x00` unless `c` was `0xFF` or the input has ended. For the PING: `03` → `01 81` +
`00`, `02` → `01` + `00`, `01` → `00`, `03` → `01 f4`, end.

### COBS and CRC in TypeScript (`src/protocol.ts`)

The C versions are in `firmware/common/cobs.c`. These are the same algorithms, already tested
as JavaScript; only the type annotations are new.

```ts
export function cobsEncode(raw: Uint8Array): Uint8Array {   // encoded bytes + the 0x00 delimiter
  const out = new Uint8Array(raw.length + 2);
  let codeIdx = 0, o = 1, code = 1;
  for (const b of raw) {
    if (b === 0) { out[codeIdx] = code; codeIdx = o++; code = 1; }
    else { out[o++] = b; code++; }
  }
  out[codeIdx] = code;
  out[o++] = 0;
  return out.subarray(0, o);
}

export function cobsDecode(enc: Uint8Array): Uint8Array | null {   // enc excludes the delimiter
  const out = new Uint8Array(enc.length);
  let i = 0, o = 0;
  while (i < enc.length) {
    const code = enc[i++];
    if (code === 0 || i + code - 1 > enc.length) return null;
    for (let k = 1; k < code; k++) out[o++] = enc[i++];
    if (code !== 0xFF && i < enc.length) out[o++] = 0;
  }
  return out.subarray(0, o);
}

export function crc16(bytes: Uint8Array): number {
  let crc = 0xFFFF;
  for (const b of bytes) {
    crc ^= b << 8;
    for (let k = 0; k < 8; k++)
      crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) & 0xFFFF : (crc << 1) & 0xFFFF;
  }
  return crc;
}

export interface RemotePkt {
  consoleMs: number; type: number; player: number; seq: number; remoteMs: number;
  peakDps: number; durationMs: number; pitchDeg: number; rollDeg: number;
}

export function decodeRemotePkt(dv: DataView): RemotePkt {
  const p = 2;   // payload starts after version and type
  return {
    consoleMs:  dv.getUint32(p + 0, true),
    type:       dv.getUint8(p + 5),
    player:     dv.getUint8(p + 6),
    seq:        dv.getUint8(p + 7),
    remoteMs:   dv.getUint32(p + 8, true),
    peakDps:    dv.getInt16(p + 12, true),
    durationMs: dv.getUint16(p + 14, true),
    pitchDeg:   dv.getInt16(p + 16, true) / 100,
    rollDeg:    dv.getInt16(p + 18, true) / 100,
  };
}
```

## Console firmware (implemented)

`firmware/console/console.c`. Everything runs on core 0, and core 1 is not
started.

- **Access point.** From the pico-examples `access_point` demo: `cyw43_arch_init()`,
  `cyw43_arch_enable_ap_mode()`, and the DHCP server. At boot it prints
  `cyw43_wifi_ap_get_max_stas()` on the UART.
- **Remote link.**
    - `remote_udp_recv()` runs in the lwIP background IRQ and copies packets into
      `remote_rx_ring` (16 entries; single producer, single consumer).
    - `protothread_remote_rx` forwards each packet, records the remote's address for
      haptics, and logs swings and button presses to the UART.
    - `remote_send_haptic()` sends `PKT_HAPTIC`.
- **Page link.** `protothread_page_link` runs `tud_task()`, notices the page
  connecting and disconnecting (and sends a `LOG` hello on connect), and reads
  incoming bytes. `page_send()` and `page_log()` frame outgoing messages.
- **USB.** TinyUSB is used directly, not `pico_stdio_usb`.
    - `firmware/console/tusb_config.h` defines one CDC interface with 256-byte FIFOs.
    - `firmware/console/usb_descriptors.c` is adapted from the SDK's
      `stdio_usb_descriptors.c`. It uses VID `0x2E8A`, PID `0x000A` (the SDK's RP2040
      CDC default), and the product string "Pico Tennis Console", so the console is
      easy to spot in Chrome's port chooser.
    - stdio stays on the UART: `pico_enable_stdio_usb(… 0)`,
      `pico_enable_stdio_uart(… 1)`.
- **TinyUSB isn't thread-safe.** `tud_task()`, `tud_cdc_write()`, and
  `tud_cdc_read()` are only called from the two core 0 protothreads, which are
  cooperative and never interrupt each other.
- **DTR.** `tud_cdc_connected()` is true only while the host asserts DTR, which
  Chrome and pyserial do when they open the port. The console sends nothing until
  then.
- **Flashing.** Without USB stdio, `picotool` can't reboot the board into BOOTSEL.
  Double-tap reset (`pico_bootsel_via_double_reset`) instead.
- **Size.** About 334 KB of flash and 53 KB of RAM (`arm-none-eabi-size`), most of
  it the CYW43 firmware and lwIP.

## Repo changes (checklist)

**Build**

- [x] Moved into its own repo, `pico-tennis`: root `CMakeLists.txt` (SDK bootstrap,
  `PICO_BOARD` `pico_w`) and `firmware/CMakeLists.txt` (targets; fails fast on a
  non-W board). `build/` is the only build tree.
- [x] `firmware/CMakeLists.txt`: the VGA PIO headers and sources are gone.
  The console builds `console.c`, `usb_descriptors.c`, `dhcpserver.c`, and
  `firmware/common/cobs.c`, and links `tinyusb_device` and `pico_unique_id` with stdio on the
  UART.
- [x] "Pico 2 W" → "Pico W" and Cortex-M33 → Cortex-M0+ in the header comments.

**Console**

- [x] Removed the VGA driver, `sound.c/.h`, the game logic, and core 1 from the console.
- [x] Added `firmware/common/web_proto.h`, `firmware/common/cobs.c/.h`,
  `firmware/console/tusb_config.h`, `firmware/console/usb_descriptors.c`, and the
  remote and page link threads.
- [x] Added `tools/serial_dump.py` for testing without the page.
- [ ] Flash the console and test it with `serial_dump.py`: hello `LOG`, `PONG`
  round trip, and forwarded heartbeats, swings, and button presses from both
  remotes.
- [ ] With `--haptic-on-swing`, check that the haptic motor buzzes.

**Remotes**

- [ ] Flash both. `WRAPVAL 6000` and `CLKDIV 25` assume 150 MHz, which `remote.c`
  sets, and that is within the RP2040's supported range (200 MHz max).
- [ ] Measure the IMU ISR on GPIO 2. It now runs `atan2f` and `sqrtf` in software at
  1 kHz, on top of about 0.4 ms of blocking I2C reads per sample. If the ISR takes
  more than about half of the 1 ms period, move the angle math out of the ISR or to
  fix15, as in Lab 3.
- [ ] Consider sending the swing at its start or peak instead of its end (see
  [Caveats](#caveats)).

**Web app (`web/`)**

- [x] Project set up in `web/` (Node via fnm; Vite 8,
  TypeScript 7, Three.js 0.187, Vitest 5, `@types/w3c-web-serial`).
- [x] Use the module layout in [Web app](#web-app-typescript--threejs--vite). The
  baseline merges the scene files into `scene/actors.ts` and skips `audio.ts`,
  `score.ts`, crowd and effects for now.
  `src/protocol.ts` mirrors `web_proto.h` and `tennis_net.h`: copy their message
  tables into a comment at the top, and change them in the same commit.
- [x] `vite.config.ts` with `base: '/pico-tennis/'` (build only) and a GitHub
  Actions workflow (`.github/workflows/deploy.yml`, runs in `web/`) that deploys to Pages.
- [ ] Create the GitHub repository `pico-tennis`, push, and turn on Pages.
- [ ] Connect to a flashed console and check remote status, round-trip time, swings,
  and the haptic buzz on hits.

## Web app (TypeScript + Three.js + Vite)

The web app is a static site in `web/`, published from this repository (`pico-tennis`) to
GitHub Pages. It reads the console over Web Serial, runs the game, draws it with
Three.js, and plays sound with Web Audio. It has no UI framework: the HUD and buttons
are plain HTML over the canvas.

| Piece | Choice | Why |
|---|---|---|
| Language | TypeScript | The binary decoding is all `DataView` offsets, and types catch slips there. `@types/w3c-web-serial` covers `navigator.serial` |
| Rendering | Three.js (WebGL 2) | A real 3D scene: perspective, depth, shadows, lighting, in world coordinates in meters |
| Sound | Web Audio API | Synthesized effects, like the old DDS table, with no audio files needed |
| Build and dev server | Vite | The dev server runs on `localhost`, where Web Serial is allowed. `vite build` bundles Three.js into the site, so nothing loads from a CDN |
| Tests | Vitest | Protocol test vectors and game-logic tests without a browser |
| Hosting | GitHub Pages via GitHub Actions | HTTPS, which Web Serial requires; deploys on every push |

### Module layout

```
web/
  index.html                  canvas + HUD markup + Connect / Forget / Fullscreen buttons
  src/main.ts                 wires UI, serial, game, scene, audio; starts the loop
  src/protocol.ts             constants mirrored from web_proto.h / tennis_net.h, COBS, CRC-16,
                              parseEnvelope(), decodeRemotePkt(), encodePing(), encodeHaptic()
  src/serial.ts               Web Serial: connect, forget, reconnect, read loop (split on 0x00), writer
  src/input.ts                queue of remote events (swing, button) + per-remote connection status
  src/game/constants.ts       court, physics, hit-window, and camera constants (from the old console.c)
  src/game/sim.ts             fixed-step game simulation: ball physics, hit window, serve, points
  src/game/score.ts           tennis scoring (15/30/40, deuce, games), servers
  src/scene/index.ts          renderer, camera, lights
  src/scene/court.ts          court surface, lines, surroundings
  src/scene/net.ts            posts, mesh, tape
  src/scene/ball.ts           ball, blob shadow, trail
  src/scene/player.ts         primitive-built character + procedural swing / run animation
  src/scene/crowd.ts          InstancedMesh billboards with a sprite-sheet texture
  src/scene/effects.ts        hit flash, bounce dust, "POINT" banner
  src/audio.ts                Web Audio sound effects (port of the old sound.c table)
  src/hud.ts                  score, remote status, RTT, fps, error banners
  test/protocol.test.ts       the test vectors above, round trips
  test/sim.test.ts            serve lands in the box, net and double-bounce points, hit-window timing
  vite.config.ts              base: '/pico-tennis/'
  .github/workflows/deploy.yml  npm ci, vitest, vite build, deploy to Pages
```

Dependencies point one way: `serial` → `protocol` → `input` → `game` → `scene`,
`audio`, and `hud`. Only `protocol.ts` knows the byte layout, only `scene/` knows
Three.js, and `game/` has no DOM code, so it can be tested in Vitest.

### Data flow inside the page

1. **`serial.ts`.** The read loop receives chunks, splits them on `0x00`, and passes
   each encoded message to `protocol.parseEnvelope()`. That function runs COBS
   decode, the CRC check, and the version check, and returns `{ type, dv }` or an
   error.
2. **`input.ts`.** For `REMOTE_PKT`:
   - Update that remote's last-heard time. A remote counts as connected if it was
     heard from within `REMOTE_TIMEOUT_MS` (2000).
   - Push swings and button presses onto the input queue with the page's
     `performance.now()`.
   - Watch for gaps in `seq`.
   
   `PONG` updates the round-trip time, and `LOG` goes to the browser console.
3. **`game/sim.ts`.** A fixed 60 Hz step, `DT = 1/60` as in the C code. The main loop
   runs `requestAnimationFrame` and steps the simulation as many times as the elapsed
   time requires (an accumulator), so the physics doesn't depend on the display's
   refresh rate. Each step:
   - drains the input queue (`onSwing()`, `onButton()`);
   - runs `physicsStep()`;
   - emits game events: hit, bounce, net, point, serve, swing.
4. **Events → outputs.**
   - `scene/` starts animations and effects.
   - `audio.ts` plays the matching sound.
   - On a hit, `main.ts` sends `HAPTIC` (about 60 ms) to the hitter's remote.
5. **Render.** After stepping, `scene/` interpolates between the last two simulation
   states, so motion is smooth at 120 Hz too, and renders. `hud.ts` updates the DOM
   only when a value changes.

### Porting the game logic

Ported from the `Hunter-Adams-RP2040-Demos` repo's `git show a593de2:Labs/Final_Tennis/console/console.c` into `web/src/game/`:

- `physics_step()`, `on_swing()`, `hit_ball()`, `hit_toward_opponent()`, `serve()`,
  `point_to()`, and `ball_past_line()`, nearly line for line.
- The constants: `COURT_L`, `NET_Y`, `HALF_W_*`, `SERVICE_D`, `NET_H_*`, `G`,
  `BOUNCE_*`, `NET_DAMPING`, `PLAYER_SPEED`, `HIT_ZONE_M`, `AIM_SPREAD_M`,
  `SWING_*_DPS`, `FLIGHT_*_S`, `POINT_PAUSE_MS`, and `AUTO_SERVE_MS`.
- The placeholder auto-player for a player whose remote isn't connected, so one
  remote, or none, still gives a playable rally.
- Then add what the C code left as TODOs: tennis scoring, service boxes, and
  alternating servers.

### Sound (`src/audio.ts`)

- Create one `AudioContext({ latencyHint: 'interactive' })` inside the **Connect**
  click handler. Browsers only start audio from a user gesture, so one click unlocks
  both serial and sound.
- Port the old `sound.c` effect table, which needs no audio files:
    - hit 1200 → 500 Hz over 60 ms
    - bounce 350 → 200 Hz over 50 ms
    - net 160 → 90 Hz over 500 ms
    - cheer: noise, 1.8 s
  
  Each effect is an `OscillatorNode` (or an `AudioBufferSourceNode` playing noise)
  through a `GainNode` with a linear attack and decay. Schedule it with
  `start(ctx.currentTime)`.
- Recorded sound effects are a later option (CC0 or our own recordings, as
  `AudioBuffer`s).

### Rendering

**Axes.** The game uses x across the court, y along it from the near baseline, and z
up. Three.js uses y up. Convert every position the same way:

```ts
// Game (x, y, z) -> Three.js (x, z, -y). The far baseline ends up at Three.js z = -23.77.
export const toThree = (x: number, y: number, z: number) => new THREE.Vector3(x, z, -y);
```

**Camera.** To match the old VGA view (`CAM_Y = -6`, `CAM_Z = 7`, `CAM_TILT = 35°`,
`FOCAL = 500` px on 480 rows), the vertical field of view is 2·atan(240 / 500) ≈ 51.3°:

```ts
const camera = new THREE.PerspectiveCamera(2 * Math.atan(240 / 500) * 180 / Math.PI, w / h, 0.1, 100);
camera.position.copy(toThree(0, -6, 7));          // (0, 7, 6)
camera.rotation.x = -35 * Math.PI / 180;
```

**Renderer.** Use `new THREE.WebGLRenderer({ antialias: true })` and
`setPixelRatio(Math.min(devicePixelRatio, 2))`, and resize with the window.

**The Wii-like look** comes from bright, simple, softly lit shapes, not detail:

- **Lighting.** A `HemisphereLight` plus one `DirectionalLight`. Use
  `MeshLambertMaterial` or `MeshToonMaterial` with saturated colors.
- **Court.** One plane the size of the doubles court (10.97 × 23.77 m), plus a margin.
  Paint its lines once onto a `CanvasTexture`.
- **Net.** Cylinder posts, a plane with an alpha-mapped mesh texture, and a thin box
  for the tape.
- **Ball.** Draw it larger than life (about 8 cm instead of the real 3.3 cm radius) so
  it's visible at the far baseline. Add a short trail.
- **Shadows.** Use blob shadows: a dark, semi-transparent disc just above the court
  under the ball and under each player. They show the ball's height at a glance and
  cost almost nothing.
- **Players.** Each is built from primitives, with no rigging: a sphere head, a capsule
  body, two floating sphere hands, and a racket.
    - The racket hand hangs from a pivot `Group`. A swing animates that pivot along an
      arc over about 0.3 s, mirrored for forehand or backhand (the sign of `peakDps`),
      and faster for a larger `|peakDps|`.
    - Every swing event starts it, hit or miss.
    - Players also bob while idle and lean in the direction they're moving.
- **Crowd.** An `InstancedMesh` of camera-facing quads sharing one sprite-sheet
  texture. It bounces on point events, in a single draw call.
- **Effects.** A `Sprite` flash on a hit, `Points` dust on a bounce, a net shake, and
  an HTML "POINT" banner.
- **Later, if there's time.** CC0 glTF characters (Kenney or Quaternius) with
  `AnimationMixer`, and post-processing with `EffectComposer`.
- **Assets must be original or CC0.** Don't use Mii models, textures, or sounds taken
  from Nintendo games.

### Serial connection UX

- **Browser check.** If `'serial' in navigator` is false, show "Open this page in
  Chrome or Edge" and stop.
- **Connect.**
    - A **Connect** button calls
      `navigator.serial.requestPort({ filters: [{ usbVendorId: 0x2E8A }] })`. Browsers
      only allow this from a click. The same click creates the `AudioContext`.
    - On later visits, `navigator.serial.getPorts()` lists the ports this site was
      already allowed, so the page can reconnect without a prompt. A **Forget** button
      calls `port.forget()`.
    - Then `await port.open({ baudRate: 115200 })`. The rate is ignored for USB serial,
      but it's required.
- **Wrong device.** The console sends a `LOG` hello on connect and forwards heartbeats
  every 500 ms. If no valid message arrives within about 2 seconds, show "no tennis
  console on this port".
- **Disconnects.** On `navigator.serial` `disconnect` and `connect` events, show
  "reconnect" and reopen the port when it returns. If `port.open()` throws, another
  program has the port.
- **Version mismatch.** Show "firmware and page don't match (firmware vN, page vM)".
- **Fullscreen.** A fullscreen button for the demo.

### Develop, test, deploy

- **Develop.** Run `npm run dev` and open the `http://localhost:5173` URL it prints.
  Vite reloads modules on save. A full reload drops the serial connection, so
  reconnect with **Connect** or let `getPorts()` reconnect automatically.
- **Without hardware.** A keyboard fallback in `input.ts` (for example, F for a
  forehand, J for a backhand, and Space to serve) lets the game run without the
  console.
- **Test.** `npx vitest` runs `test/protocol.test.ts` (the test vectors above, COBS
  round trips of 0–254 bytes) and `test/sim.test.ts`.
- **Deploy.**
    - Set `base: '/pico-tennis/'` in `vite.config.ts`.
    - In the repository's Settings → Pages, set Source to **GitHub Actions**.
    - The workflow runs `npm ci`, `npx vitest run`, and `npm run build`, then uploads
      `dist/` with `actions/upload-pages-artifact` and publishes it with
      `actions/deploy-pages`.
- **Performance target.** A steady 60 fps on the demo laptop's integrated GPU. Watch
  the HUD's fps counter whenever you add effects.

## Resource budget (console Pico W)

| Resource | Limit | Use | Notes |
|---|---|---|---|
| SRAM | 264 KB | About 53 KB (lwIP, CYW43, TinyUSB, rings) | Plenty of headroom |
| Flash | 2 MB | About 334 KB, mostly the CYW43 firmware blob | — |
| CPU | Cortex-M0+, 125 MHz (SDK default) | Forwarding about 10 packets/s; COBS + CRC on 24 bytes each | Negligible. Core 1 is unused |
| USB | Full speed, 12 Mbit/s, 64-byte bulk packets | 26 B per forwarded packet | — |
| PIO / DMA | 2 PIOs × 4 SMs, 12 DMA channels | CYW43 takes 1 SM and its DMA; USB is a built-in peripheral | Everything else is free |
| Radio | CYW43439, 2.4 GHz | 2 remotes | The laptop doesn't join the console's network |

## Caveats

1. **Latency.** The path from a swing to the screen:
   - the swing packet over WiFi (a few ms)
   - forwarding plus USB (about 1–2 ms)
   - waiting for the next simulation step (0–17 ms)
   - rendering and display (about 1–2 frames)

   Sound adds the audio device's output latency, typically 10–40 ms. Measure
   `ctx.outputLatency` on the demo laptop.
2. **Swing packets are sent when a swing ends.** `detect_swing()` sends once the rate
   drops below `SWING_END_DPS`, so the swing's whole duration adds to input latency,
   likely more than everything above combined. The on-screen swing animation also
   starts late. Consider sending at the start or peak instead.
3. **Course fit.** This is the biggest risk. The console is now only a bridge, and
   all the game logic, graphics, and sound run on the laptop. The embedded work is
   the remotes (IMU, filtering, swing detection, haptics, battery), the WiFi access
   point, and the USB protocol. Confirm with Hunter before going further. If he
   wants more on the microcontrollers, the old DAC sound code (`sound.c`, in git
   history) could return to the console, driven by events from the page.
4. **Chrome, Edge, or Opera on a desktop only.** There's no Web Serial in Safari or
   Firefox.
5. **One program per port.** The page, `serial_dump.py`, and any serial monitor
   exclude each other.
6. **Clicks needed.** The port chooser (once per site and device) and the audio unlock
   both need a click, and the Connect button handles both.
7. **Background tabs pause the game.** Browsers throttle `requestAnimationFrame` in
   tabs that aren't visible, and the simulation runs from it. Keep the game tab in
   front, or pause the game automatically on `visibilitychange`.
8. **Firmware and page versions.** The `version` byte catches a mismatch. Bump
   `WEB_PROTO_VERSION` whenever any struct changes, in the same commit as the page
   change.
9. **Cabling.** The console must be cabled to the laptop. USB also powers it.
10. **The proposal doc** still describes VGA and DAC sound on Pico 2 W boards. Update
    its description, parts list (the MCP4822 DAC and speaker are no longer needed),
    and block diagram.

## Order of work

The remotes and the network come first, as the proposal says.

1. **Flash and test the bridge.** Flash the console and both remotes. Run
   `serial_dump.py --haptic-on-swing` and check the hello `LOG`, `PONG` round trips,
   heartbeats and swings from both remotes, and the haptic buzz. Measure the remote
   IMU ISR on GPIO 2.
2. **Web app scaffold.** Set up Vite, `protocol.ts`, and the Vitest test vectors.
3. **Serial page.** Build `serial.ts`, `input.ts`, and `hud.ts`: Connect, remote
   status, the round-trip time, and a text log of swings.
4. **Game logic.** Port `src/game/` from the old `console.c` and test it in Vitest.
   With the keyboard fallback, a text or 2D debug view shows rallies working.
5. **Basic 3D scene.** Add the court, net, ball with its blob shadow, and box players,
   with the camera matched to the old VGA view.
6. **Sound.** Port the effect table to `audio.ts`, then send `HAPTIC` on hits.
7. **Publish** to GitHub Pages and test on the demo laptop.
8. **The Wii-like look.** Add primitive-built players with procedural swings, the
   crowd, effects, and lighting.
9. **Game features.** Tennis scoring, service boxes, alternating servers, and tuning
   the hit window with real swings.

## Open questions

- Does Hunter accept a console that only bridges, with the game, graphics, and sound
  in the browser?
- Is the demo laptop running Chrome or Edge, and do we need a projector?
- Is publishing the project's code allowed by the course policy? On a free GitHub
  account, Pages only publishes from public repositories, so publishing the web app
  this way makes the whole `pico-tennis` repo (firmware included) public. The
  alternative is a private repo with the page run locally (`npm run dev`).
