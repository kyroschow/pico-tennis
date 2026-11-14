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
| Web app (`web/`) | Baseline written: Web Serial link, protocol, game logic ported from `console.c`, Three.js view matching the old VGA picture. 16 Vitest tests pass; type check and build pass; a headless Chrome run shows auto-rallies. **Not yet tested against a console**, not a git repo yet, no sound |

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
  src/game/physics.ts         one step of ball flight (gravity, net, bounce), shared with the prediction
  src/game/movement.ts        shot shape, path prediction, contact planning, player movement
  src/game/score.ts           tennis scoring (15/30/40, deuce, games), servers
  src/scene/index.ts          renderer, camera, lights
  src/scene/court.ts          court surface, lines, surroundings
  src/scene/net.ts            posts, mesh, tape
  src/scene/ball.ts           ball, blob shadow, trail
  src/scene/player.ts         two-sphere player (body + head) holding the racket
  src/scene/racket.ts         racket: handle rectangle + oval head; plays the stroke or follows the IMU
  src/pose.ts                 racket pose: spoke from the body, auto stroke; later remote mount, yaw drift fix
  src/scene/crowd.ts          InstancedMesh billboards with a sprite-sheet texture
  src/scene/effects.ts        hit flash, bounce dust, "POINT" banner
  src/audio.ts                Web Audio sound effects (port of the old sound.c table)
  src/hud.ts                  score, remote status, RTT, fps, error banners
  test/protocol.test.ts       the test vectors above, round trips
  test/sim.test.ts            serve lands in the box, net and double-bounce points, hit-window timing
  test/movement.test.ts       shot shape, net clearance, contact planning, players in a rally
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

### Player movement

**Implemented 2026-11-14** in `src/game/movement.ts` (pure functions, no DOM),
`src/game/physics.ts` (one step of ball flight, shared by the sim and the
prediction), `src/game/sim.ts`, and `src/scene/index.ts` (camera). Tests are in
`test/movement.test.ts`. Where the code departs from the first version of this
plan, it says so below.

**Before.** Players only moved sideways. Each stood half a meter behind their own
baseline, and every step both moved toward the ball's *current* x at 6 m/s. The
hitter chased their own shot, the receiver drifted with the ball instead of
reading where it would arrive, and nobody reacted, accelerated, or settled.

As in Wii Tennis, the game moves the players and the remote only controls the
swing. The player always reaches the ball, and timing is the skill.

#### Stage 1: natural movement

1. **The receiver runs to the planned contact point.** When a shot is hit
   (`hitBall()`), the sim predicts its path and plans where the receiver meets
   it (stage 2), then adds `BODY_OFFSET_X` (1.2 m, a racket's reach) sideways, so the ball arrives
   at the racket side of the body, not the chest. The receiver plays a forehand
   unless the ball is clearly on their backhand side. The plan is fixed for the
   whole shot, so the target doesn't jitter.
   - **The prediction runs the simulation's own integrator ahead** on a copy of
     the ball (`predictPath()`, using `stepBall()` from `physics.ts`), not
     closed-form ballistics. The sim steps in fixed `DT` (semi-implicit Euler,
     the bounce applied at the step where z < `BALL_R`), so closed form would
     drift by centimeters to tens of centimeters. The copy matches exactly: the
     tests check that the ball is at the planned point to 9 decimal places when
     the auto-player hits it.
2. **Reaction delay.** The receiver holds still for `REACTION_MS` after the
   opponent's hit, then moves.
3. **The hitter recovers at a jog.** After hitting, the hitter heads for the
   center line (x = 0) at the depth they hit from, so a player who came in for
   a short ball stays in. They move at `RECOVER_SPEED` (3 m/s) and
   `RECOVER_ACCEL` (8 m/s²), not at full speed, and they never follow the ball.
   *Changed* (2026-11-14): this first went back to the baseline at full speed,
   shaded toward the side they aimed at, which looked like a sprint after every
   shot.
   - When the opponent hits, the recovering player becomes the receiver: full
     speed again. They may still be jogging, so the plan starts from where
     they'll come to rest (`restPoint()`). They brake at full deceleration
     during the reaction delay, which takes at most 0.12 s.
   - Keeping depth has a cost: a player still deep in the court when a fast
     reply comes occasionally can't reach it, even sprinting. In the test
     rallies that's under 2% of returns, and the player arrives within 0.5 m.
4. **Acceleration and a split step.** `moveToward()` limits speed to
   `PLAYER_SPEED` and to √(2 · `PLAYER_ACCEL` · distance), so players brake into
   the target, and limits each step's velocity change to `PLAYER_ACCEL` · `DT`.
   The recovering player stops `SPLIT_STEP_MS` before the opponent's planned
   contact, and stays still until the opponent's shot plus `REACTION_MS`.
5. **Between points.** In `ServeWait` the server walks to their serving spot
   (`SERVE_X` right of the center mark, `SERVE_DEPTH_M` behind the baseline) and
   the receiver to the return position (`RETURN_DEPTH_M` behind, across from the
   box). Serves aim `SERVE_TARGET_X` across, into the diagonal box. The
   auto-server waits until they're at the spot. After a point, both players pull
   up where they are. The deuce and ad sides come with tennis scoring.

**Speed changed from the first plan:** 8 m/s top speed, 25 m/s², and a 150 ms
reaction, instead of 6 m/s, 15 m/s², and 200 ms. With the slower values, a
receiver on the baseline can't reach a hard, wide shot in time.

#### Stage 2: moving up and down the court

Players work from the baseline inward. How far in they come depends on the
incoming shot's force and angle: a hard, deep ball is met at the baseline, a
softer or shorter one brings them into the court, and they move forward and
across to cut off a wide angle.

**Shot shape (`shotLanding()`).** The swing's force, the 0–1 `speed` from
`|peakDps|`, sets the depth: the landing point goes from `DEPTH_SOFT_M` (7 m)
inside the opponent's baseline for a slow swing to `DEPTH_HARD_M` (1.5 m) for a
fast one. The flight time keeps its mapping (1.4 → 0.8 s), so a hard shot is
deeper and faster, about 100 km/h. The aim x still comes from early or late
timing and forehand or backhand, and a wider aim lands up to `ANGLE_SHORTEN_M`
(2 m) shorter. Landing points are always inside the singles court. The
auto-player picks a random force and aim and goes through the same function.

**Net clearance (`netClearingFlightTime()`).** Shots are hit from wherever the
player stands. Let f = (NET_Y − y₀) / (ty − y₀) be the fraction of the flight at
which the ball crosses the net plane. With the launch `hitBall()` uses, the
height there is

z_net = z₀ + (BALL_R − z₀) · f + ½ · G · T² · (f − f²)

so the shortest flight time that clears the net by `NET_CLEAR_M` (0.3 m) is

T_min = √( 2 · (NET_H_CENTER + NET_CLEAR_M − z₀ − (BALL_R − z₀) · f) / (G · (f − f²)) )

The shot uses max(T, T_min). A hard swing from close to the net becomes a
slightly loopier ball instead of a net error.

**Contact planning (`planContact()`).** From the predicted path, the candidates
are the points after the first bounce, at least `MIN_CONTACT_H` (0.25 m) high,
inside the player's zone: no more than `MAX_BACK_M` (0.5 m) behind the baseline
and no closer than `MIN_NET_DIST_M` (3 m) to the net (`groundZoneY()`).
Closer in, the ball is volleyed (stage 3).

- **Ideal: on the rise,** where the ball first climbs back to `CONTACT_H`
  (0.8 m) after the bounce, or the top of the bounce if it's lower.
  - *Changed twice from the first plan.* The plan said where the ball comes back
    down to waist height. Then, briefly, the top of the bounce.
  - The sim has no air drag, so a ball keeps traveling: by the top of the
    bounce it's 6–10 m past the landing point, and both choices put players
    2–4 m behind the baseline.
  - Taking it on the rise keeps players between the baseline and the net:
    - a hard shot is met at the baseline (up to `MAX_BACK_M` behind it, low, on
      the rise),
    - a medium one about 1–4 m inside the court,
    - and a soft or wide one 5–8 m inside.
- **Reachable:** after `REACTION_MS`, with the speed and acceleration limits and
  `REACH_MARGIN_S` to spare. If the ideal isn't reachable, the planner takes the
  reachable candidate closest to it in time, which for a wide ball is an earlier
  point, so the receiver cuts it off.
- **Sprint.** *Added.* If no candidate is reachable, for example a receiver
  stranded on the far side or a full-pace angle from the corner, the player
  sprints: speed and acceleration go up by the smallest multiple, up to 2×,
  that makes one reachable, for that shot only. Across the test grid (every
  force, aim, hitting position, and receiver x from −3 to 3 m) that's 88 of 1500
  shots. In auto rallies it is rare.

**The hit window follows the contact point.** `ballPastLine(p)` measures from
the receiver's planned contact y instead of the baseline. Early or late timing,
the auto-player's return (`past >= 0`), and "let it go by" (`past > HIT_ZONE_M`)
work around the contact point unchanged. Measuring from the planned point, not
the player's live position, keeps the window still while the player arrives. A
swing only counts after the first bounce.

**Camera (`scene/index.ts`).** The fixed camera's bottom edge meets the ground at
y ≈ −2.1 m, so a near player more than about 1.5 m behind the baseline would
leave the bottom of the view.
- **It follows the near player back:** camera y = min(`CAM_Y`, player y −
  `CAM_FOLLOW_M`), with `CAM_FOLLOW_M` = 4.8 m, once they're more than about
  1.2 m behind the baseline. With `MAX_BACK_M` at 0.5 m that never happens; it
  is kept in case the zone grows.
- **It tilts up slightly when the far player backs up:** at the old 35° tilt,
  the far player's head is already at the top edge at their baseline. The tilt
  is lowered just enough to keep 2.1 m above their feet in view.
- Both are smoothed with a `CAM_FOLLOW_TAU_S` (0.35 s) time constant, from the
  frame time `main.ts` passes in.

**Renderer.** `Snapshot` has `playerY`. `scene/index.ts` interpolates it, and
`actors.ts` places players at (x, y). `STAND_OFFSET_Y` and `FLIGHT_AUTO_S` are
gone. The run lean and later the run animation can use the 2D velocity
(`sim.players[p].vx`, `vy`).

**Tests (`test/movement.test.ts`).**
- Shot shape:
  - A faster swing lands deeper; a wider aim lands shorter.
  - Every landing point is in the singles court.
  - The ball clears the net and lands where aimed from anywhere in the zone, at
    any force and aim.
- Contact planning:
  - A hard ball is met at the baseline, a medium one inside the court, a soft
    one well inside.
  - No player is planned more than `MAX_BACK_M` behind the baseline.
  - Every plan in the test grid is after the bounce, inside the zone, and
    reachable.
  - Under 10% of plans need a sprint.
- Moving: arrival within the planned time, with and without a sprint.
- Rallies:
  - The ball is exactly at the planned point at contact.
  - The hitter jogs toward the center line at the depth they hit from, and
    never above `RECOVER_SPEED`.
  - Reachable plans are met within 0.1 m; unreachable ones are under 2% and
    within 0.5 m.
  - Nobody speeds up during the reaction delay.
  - Players stay in their zones.
  - Auto rallies run 30 s without an error.
- Hit window: measured from the contact point.

Not tested: a swing before the bounce being ignored for a groundstroke plan.
The rule is in `onSwing()`, but no groundstroke's hit window opens before its
bounce, because contact is always well past the bounce. A swing before the
bounce *is* tested for volley plans (stage 3).

**Constants** (`constants.ts`; to tune with real swings):

| Constant | Value | What it does |
|---|---|---|
| `PLAYER_SPEED` / `PLAYER_ACCEL` | 8 m/s / 25 m/s² | Top speed; speeding up and braking |
| `REACTION_MS` | 150 | Receiver's delay after the opponent's hit |
| `SPLIT_STEP_MS` | 120 | Recovering player stops this long before the opponent's contact |
| `REACH_MARGIN_S` | 0.05 s | Planned arrival this much before the ball |
| `BODY_OFFSET_X` | 1.2 m | Ball is met this far to the side: the drawn racket's reach |
| `RECOVER_SPEED` / `RECOVER_ACCEL` | 3 m/s / 8 m/s² | The hitter's jog toward the center line after a hit |
| `SERVE_X` / `SERVE_DEPTH_M` / `SERVE_TARGET_X` | 0.6 / 0.3 / 1.5 m | Serving spot and aim |
| `RETURN_DEPTH_M` | 0.3 m | Receiver's position for a serve, behind the baseline |
| `DEPTH_SOFT_M` / `DEPTH_HARD_M` | 7 / 1.5 m | Landing distance inside the opponent's baseline, slow to fast swing |
| `ANGLE_SHORTEN_M` | 2 m | Extra shortening at the widest aim |
| `NET_CLEAR_M` | 0.3 m | Minimum clearance over the net |
| `CONTACT_H` / `MIN_CONTACT_H` | 0.8 / 0.25 m | Ideal contact height on the rise; lowest contact height |
| `MAX_BACK_M` / `MIN_NET_DIST_M` | 0.5 / 3 m | The player's zone: from just behind the baseline to 3 m from the net |
| `MAX_BOOST` (movement.ts) | 2 | Most a sprint multiplies speed and acceleration |
| `CAM_FOLLOW_M` / `CAM_FOLLOW_TAU_S` | 4.8 m / 0.35 s | Camera distance behind the near player; smoothing |

#### Stage 3: volleys

**Implemented 2026-11-14:**
- `planVolley()`, `planGroundstroke()`, `planContact()`, `sideOffset()`, and
  `zoneY()` / `groundZoneY()` in `movement.ts`;
- `receiverStep()` and the volley rules in `sim.ts`;
- `VOLLEY_STROKE` in `pose.ts`;
- the "volleys" tests in `test/movement.test.ts` and `test/pose.test.ts`.

The changes from the plan below are marked *Changed*.

In 8 seeded 60-second auto rallies, about 40% of returns are volleys (166 of
409), and in about a quarter of hits both players are inside their service
lines. That comes from the auto-player's random shot strength: a third of its
shots are soft and short, which brings the receiver in, and recovery keeps
their depth. Tune with `NET_PLAYER_M` and real swings.

A volley meets the ball **before it bounces**. Before this stage every contact
was after the bounce:
- `planContact()` only considers points with `bounces === 1`,
- `onSwing()` ignores swings before the bounce,
- the auto-player returns at `past >= 0` only once `bounces === 1`,
- and the zone stops `MIN_NET_DIST_M` (3 m) short of the net.

Since recovery keeps the depth a player hit from, someone who came in for a
short ball is still inside the court when the reply comes. Today they wait for
it to bounce. Usually they should cut it off in the air.

**Can the ball be intercepted earlier? The logic.** `predictPath()` already
gives the ball's exact position at every step, before and after the bounce. A
point on it can be intercepted if all of these hold:

1. **It's on the receiver's side of the net, inside their volley zone:** from
   the baseline in to `VOLLEY_NET_DIST_M` (about 1.2 m) from the net, so the
   player doesn't touch the net or reach over it.
2. **It's at a hittable height:** between `MIN_VOLLEY_H` (about 0.4 m, a low
   volley) and `MAX_VOLLEY_H` (about 2.0 m, roughly what the drawn racket
   reaches above the head). Higher is an overhead, which is out of scope; those
   points are skipped.
3. **The player can get there in time.** This is the same test as for
   groundstrokes: `REACTION_MS` + `reachTimeS(distance from their rest point to
   the stand point)` + `REACH_MARGIN_S` ≤ the point's time `t`. A volley is
   often *easier* to reach than the groundstroke. The ball is met sooner, but
   much closer to a player who is already forward.
4. **The rules allow it:** the point is before the first bounce, and the
   incoming shot isn't a serve (a serve must bounce before it's returned).

Every point that passes all four is a volley candidate. Among them, take the
**one the player reaches with the least running**, breaking ties toward the
earlier point. That's where the ball's path passes closest to them, the
natural place to cut it off. Call it V. The groundstroke plan from stage 2 is G.

**Volley or groundstroke.** Volley (use V) if V exists and needs no sprint, and
either:

- **the player is at the net:** their rest point is closer to the net than
  `NET_PLAYER_M` (the service line, 6.4 m). *Changed* from the service line
  plus 1 m, which with the original `VOLLEY_PACE` made 85% of returns
  volleys. Or
- **G is worse:** there's no G, G isn't reachable, G needs a sprint, or G is
  only at the fallback height below `MIN_CONTACT_H`.

Otherwise, play G.

So a baseliner doesn't charge in to volley a deep ball: its volley points are
5–10 m away and rule (a) fails. Someone who came in for a short ball, and is
still standing inside the service line, volleys the reply. The choice is made
once, when the shot is hit, like the rest of the plan, so the target doesn't
flip.

**Changes, by place:**

- `movement.ts`:
  - `planContact()` builds both candidate sets and applies the rule above. The
    plan gains `volley: boolean`.
  - `zoneY()` gains a volley version that reaches to `VOLLEY_NET_DIST_M` from
    the net, used for volley candidates and for moving to them.
  - The groundstroke zone keeps `MIN_NET_DIST_M`.
- `sim.ts`:
  - Pass "this is a serve" into the plan from `serve()`.
  - `onSwing()` accepts a swing before the bounce when the receiver's plan is
    a volley. It keeps the bounce rule for groundstrokes.
  - The auto-player's return fires at `past >= 0` before the bounce for a
    volley.
  - **Missing a volley isn't the end of the point.** The ball still bounces
    in. Only a player with a remote can miss; the auto-player always volleys
    at the planned point.
    - **The chase starts as soon as the ball passes the volley point** with no
      swing (`past >= 0`), not when the window closes, which would waste the
      only time a chase could work. The game plans a groundstroke once, from
      the player's rest point:
      - **no reaction delay:** they're already watching the ball;
      - **no sprint:** a missed volley isn't rescued by superhuman speed.

      If it's reachable, the player starts running to it at once.
    - **A late volley still counts** until the window closes
      (`past > VOLLEY_HIT_ZONE_M`), so the chase doesn't make volleys harder
      to time.
    - **When the window closes,** the reachable chase becomes the plan and
      the point goes on as a groundstroke. If it isn't reachable, there's no
      plan, and the ball goes past: the point is lost when it's
      `HIT_ZONE_M` past the baseline, or at the double bounce.
    - **In practice a missed volley is almost never chaseable.** When the
      ball passes the volley point it's heading for the baseline at about
      15–25 m/s, against the player's 8 m/s. In 39 missed-volley setups with
      today's shot speeds, none was. It matters once slower, higher balls
      (lobs) exist. A test slows the ball to a lob to cover the chase.
  - A volley is a hit before the bounce, so the "first bounce in the
    receiver's half" check doesn't apply to it. A ball volleyed on its way out
    is in play, as in real tennis.
- **Hit window:**
  - Pre-bounce balls are fast (about 15–30 m/s), so ±`HIT_ZONE_M` (1.5 m) is
    only ±50–100 ms of timing.
  - Use `VOLLEY_HIT_ZONE_M` (about 2.5 m) for volley plans, so a remote
    player's timing is about as forgiving as on a groundstroke.
  - Measure early/late the same way, from the planned contact y.
- **Shot shape.** A volley from close to the net already clears it
  (`netClearingFlightTime()`). Volleys are short, blocked strokes, so
  `VOLLEY_PACE` (0.7) scales the swing's pace (its flight time) but not its
  depth. *Changed:* scaling the depth as well made every volley land short.
  That drew the opponent in, and soon both players were at the net volleying.
- **Recovery after a volley:** to the center line at `VOLLEY_READY_M` (about
  3 m) from the net, the classic net position, not the depth they hit from. A
  player who wins a volley stays at the net for the next one.
- **The stroke (`pose.ts`):** a volley is a punch, not a swing. `swingAngles()`
  takes the plan's `volley` flag and uses shorter keyframes:
  - a small take-back (contact + 20°) from 0.3 s before,
  - a short forward motion from 0.1 s before,
  - and a short follow-through (contact − 30°) 0.12 s after,
  - then back to ready.

  The racket meets the ball face-on, as for groundstrokes.
- **High and low balls** *(added)*. The player stands `sideOffset(z)` to the
  side of the ball instead of a fixed `BODY_OFFSET_X`: the racket's reach,
  less for a ball well above or below the body center, and at least
  `MIN_SIDE_OFFSET_M` (0.4 m). Otherwise a 2 m volley would be about 0.5 m
  beyond the drawn racket. This applies to groundstrokes too.
  `BODY_CENTER_H` moved to `constants.ts` for it.
- **Snapshot:** `contact[p]` stays as is. Add `volley: [boolean, boolean]` for
  the stroke.

**Tests:**

- A player standing inside the service line volleys a mid-pace reply. A player
  on the baseline lets the same ball bounce.
- A serve is never volleyed.
- Every volley point is before the bounce, inside the volley zone, at a
  hittable height, and reachable.
- In auto rallies with volleys, the ball is exactly at the planned point at
  contact. Players never come closer than `VOLLEY_NET_DIST_M` to the net or
  cross it.
- A swing before the bounce returns the ball for a volley plan.
  - Still missing: the same swing being ignored for a groundstroke plan, for
    the reason given under stage 2's tests.
- A missed volley:
  - with a ball slowed to a lob, the player switches to a reachable chase,
    which is already their target;
  - with today's fast balls, the point is lost.
- The volley stroke: smaller and quicker than a groundstroke. Strings meeting
  the ball face-on is covered by the rally test, which includes volleys.

**Constants** (starting values to tune):

| Constant | Start | What it does |
|---|---|---|
| `VOLLEY_NET_DIST_M` | 1.2 m | Closest a volleyer gets to the net |
| `MIN_VOLLEY_H` / `MAX_VOLLEY_H` | 0.4 / 2.0 m | Hittable heights before the bounce (higher would be an overhead) |
| `NET_PLAYER_M` | 6.4 m (`SERVICE_D`) | Closer to the net than this, a player volleys when they can |
| `VOLLEY_HIT_ZONE_M` | 2.5 m | Hit window for a volley (the ball is faster before the bounce) |
| `VOLLEY_PACE` | 0.7 | A volley's pace (not depth), as a fraction of the swing's |
| `MIN_SIDE_OFFSET_M` | 0.4 m | A high or low ball is still met at least this far to the side |
| `VOLLEY_READY_M` | 3 m | Recovery position after a volley, from the net |


### Player model and racket (planned)

**Status (2026-11-14):** the two-sphere players and the auto stroke (mode 1)
are implemented: `src/pose.ts`, `src/scene/player.ts`, `src/scene/racket.ts`,
and `test/pose.test.ts`. Following the IMU (mode 2, below) is not built yet, so
every racket plays the auto stroke, including a connected remote's.

Replace the placeholder boxes with a simple two-sphere player holding a visible
racket. With no remote, the racket plays a stroke that meets the ball. With a
remote connected, it follows the remote's real orientation, so a real swing
shows on screen as it happens.

#### The player: two spheres

- **Body and head** are two spheres in the player's color (`MeshLambertMaterial`,
  so the court's lights shade them): a body sphere of radius `BODY_R` (0.45 m)
  centered `BODY_CENTER_H` (0.75 m) up, and a head of radius 0.22 m centered
  1.5 m up.
  - *Changed:* the first version drew camera-facing flat circles. Spheres
    were wanted.
- The blob shadow stays.
- `scene/player.ts` replaces `PlayerActor` in `actors.ts`. The body and head
  don't rotate; only the racket does.

#### The racket: a rectangle and an oval

- **Shapes.** A handle (a thin box, 0.30 × 0.035 × 0.02 m) and a head (a flat
  oval, 0.34 × 0.27 m, from a scaled `CircleGeometry`) with a rim (a scaled
  `RingGeometry`). The string bed is slightly transparent so the ball shows
  through.
  - Drawn larger than life (`RACKET_DRAW_SCALE` = 1.6), like the ball, so it
    reads at the far baseline.
  - The racket is a real 3D object, because it has to turn with the remote.
- **A spoke out from the body.** The racket's long axis runs out from the body
  sphere's center: the handle points into the body, and the grip sits just
  outside the sphere (`GRIP_FROM_CENTER_M`, 0.5 m from center).
  - *Changed:* the first version held the grip beside the body and aimed the
    racket's tip at the ball. That read as an underhand poke, with the ball
    meeting the racket edge-on.
- **Reach.** From the body center to the middle of the strings is
  `RACKET_REACH_M` (about 1.25 m drawn). The sim places the ball that far to the
  side at contact (`BODY_OFFSET_X` = 1.2 m, up from 0.6), so the drawn strings
  are at the ball. A test keeps the two within 0.1 m.
- **Racket side.** The player's right for a forehand and their left for a
  backhand, from the receiver's `ContactPlan.forehand` (`Snapshot.forehand`).
  It slides between sides with a 100 ms time constant instead of jumping.

#### Racket orientation: two modes, per player

The mode comes from `inputs.source(p)`: `auto` → the stroke, `remote` →
follow the IMU. If a remote's poses stop arriving for `POSE_TIMEOUT_MS`
(about 250 ms), that player falls back to the stroke until they resume.

**1. Auto: a stroke that meets the ball** (`swingAngles()`, `racketPose()`).
- **Timing.** The stroke runs on a clock relative to the planned contact,
  `Snapshot.swingTau`: seconds from the receiver's planned contact (negative
  before it), or since the player's last hit, which covers the follow-through
  and serves.
- **Angles.** Azimuth is measured from the player's facing toward their
  racket side, so 90° is straight out to the side and more is behind them.
  Elevation is measured from level at the body center.
- **Keyframes,** eased with smoothstep:
  - `READY` (az 50°, el 15°) until `PREP_S` (0.6 s) before contact.
  - **Take-back:** to `TAKEBACK_EXTRA_AZ` (50°) further back than contact, and
    15° higher, by `FORWARD_S` (0.15 s) before contact.
  - **Forward swing:** to the contact angles at contact. These are the
    direction of the planned contact point from the body center, with azimuth
    kept within 60°–120° so the stroke always passes beside the body.
  - **Follow-through:** to `FINISH` (az −20°, across the front, el 45°, high)
    `FINISH_S` (0.25 s) after.
  - Back to `READY` by `RECOVER_S` (0.65 s).
- **String bed:** upright, facing the way the head travels in the forward
  swing. At contact, out to the side, that is straight at the net, so the
  incoming ball meets the face.
  - It also faces the camera behind the near player, so the oval reads on
    screen; the far player's faces the camera too.
  - *Changed* from the earlier camera-facing face, which was a readability
    workaround for the poke.
- **A miss** runs the same stroke on the plan's clock, then goes back to
  ready. Between points everyone is ready.
- **Smoothing:** the stroke is continuous, so the racket only gets a light
  20 ms slerp to soften jumps, e.g. at a new point.
- **Tests:**
  - At every auto return in seeded rallies, the middle of the strings is within
    0.35 m of the ball and faces the net.
  - The handle is on the spoke into the body.
  - The keyframes hold.
  - The stroke moves less than 5° per 5 ms.
- This is all page-side and needs no firmware change, so it comes first.

**2. Remote: follow the IMU.**

*New data.* The page only gets the remote's pitch and roll twice a second, in
heartbeats, and once per swing. That's far too slow to animate a swing. Add a
pose packet:

- **`PKT_POSE = 4`** in `tennis_net.h`. It's the same 16 bytes, with the four
  int16 fields after `remote_ms` reinterpreted as a unit quaternion
  (qw, qx, qy, qz) scaled by 16384.
  - Give it its own named struct, or a union in `tennis_pkt_t`, and add
    `_Static_assert`s for the offsets.
  - Remotes send it at `POSE_HZ` (60 Hz) from `protothread_send` on core 0.
- **Bump `WEB_PROTO_VERSION` to 2,** in `web_proto.h` and `protocol.ts` in the
  same commit, as the protocol rule requires. Add a `POSE` test vector to
  `protocol.test.ts`, and teach `serial_dump.py` to print poses (throttled).
- **Bandwidth:** 60 Hz × 2 remotes = 120 UDP packets/s. Forwarded over USB as
  `REMOTE_PKT` messages (about 27 bytes framed), that's about 3.2 KB/s, well
  within the console's 16-entry ring and USB. The remotes already keep WiFi
  power save off.

*Orientation on the remote.*
- Replace the pitch/roll complementary filter with a **6-axis Mahony filter**:
  - integrate the gyro as a quaternion,
  - correct toward gravity from the accelerometer, with a small proportional
    gain and an integral term that also learns the gyro bias,
  - at 1 kHz in the IMU ISR on core 1.
- Heartbeat and swing pitch/roll come from the quaternion, so there's one
  estimate.
- **Cross-core hand-off:** the ISR publishes the latest quaternion through a
  sequence-counter double buffer, because four int16 writes aren't atomic.
  Core 0 copies it for each pose packet.
- **ISR budget:** soft-float on the Cortex-M0+ makes the Mahony update roughly
  40–80 µs (an estimate). Measure the ISR on GPIO 2, already a checklist item.
  If it's too slow:
  - run the filter in core 1's loop at 500 Hz, with the ISR queueing raw
    samples, as the IMU dashboard does, or
  - write it in fix15.

*Turning the remote's pose into the racket's.*
- **Mounting:** the board's axes in the handle differ from the racket's. A
  fixed rotation `REMOTE_TO_RACKET` (a page constant) maps one to the other.
  Find it with the IMU dashboard in the same session as `SWING_AXIS` /
  `SWING_SIGN`. Later, the dashboard could also show the quaternion.
- **Heading (yaw) drifts,** because there's no magnetometer. Handle it on the
  page:
  - When the remote is nearly still (|gyro| below about 20 °/s for 0.5 s),
    slowly pull yaw toward the player's facing direction, with a time constant
    of about 2 s.
  - Pressing the serve button while in `ServeWait` also snaps yaw to
    "facing the net".
- **World pose:**

  q_racket = Q_FACING(p) · q_yaw_fix · q_remote · REMOTE_TO_RACKET

  Q_FACING(p) turns player 2's frame 180° about the vertical.
- **Smoothing:** keep the last two poses with their arrival times and slerp
  between them about one packet behind, so 60 Hz poses look smooth at
  120 fps. That adds about 17 ms of delay; skip it if a swing feels late.
- **Latency:** sampling up to 1 ms + waiting for the next 60 Hz send (8 ms on
  average) + WiFi (a few ms) + USB (1–2 ms) puts the racket roughly 15–25 ms
  behind the hand. That's fine for display.

*What it doesn't change.* Hits are still decided by swing packets and the hit
window. The sim doesn't change, so the drawn racket can visibly miss the ball
while the swing still counts, or the reverse. Using the racket pose for aim or
contact is a possible later step.

#### Code layout

```
src/pose.ts            racket pose (pure, tested): spoke from the body, auto stroke keyed to contact,
                       mount transform, yaw leak, slerp-by-time, pose staleness
src/scene/player.ts    two-sphere player (body + head) holding the racket
src/scene/racket.ts    handle box + oval head + rim; setTarget(q) with RACKET_TAU_S smoothing
src/input.ts           PKT.POSE → latest two poses per player, with arrival times
src/protocol.ts        POSE decoding (quaternion / 16384), PROTO_VERSION 2
firmware/remote/       Mahony filter in the ISR, pose double buffer, PKT_POSE at POSE_HZ
firmware/common/       tennis_net.h: PKT_POSE and its layout; web_proto.h: version 2
```

#### Tests

- **Auto stroke** (done; see mode 1):
  - The strings meet the ball, facing the net.
  - The handle points into the body.
  - The keyframes hold.
  - The stroke moves smoothly.
- **Pose:**
  - A `POSE` test vector decodes to the expected quaternion.
  - The decoded quaternion is normalized.
  - An identity mount leaves the pose unchanged.
  - The yaw leak converges to the facing direction while the remote is still,
    and doesn't act during a swing.
  - A pose older than `POSE_TIMEOUT_MS` falls back to auto.
- **Firmware:**
  - `_Static_assert`s on the pose layout.
  - On the board: pitch and roll from the Mahony filter agree with the old
    complementary filter when tilted slowly.
  - The ISR time on GPIO 2 stays under budget.

#### Order

1. Two-sphere players and the auto stroke (page only). *Done.*
2. `PKT_POSE`, protocol v2, and the decoding, plus `serial_dump.py`, with
   the remote sending its current pitch and roll as a quaternion (no yaw) to
   test the path end to end.
3. The Mahony filter on the remote, measured on GPIO 2.
4. The mount rotation (with the IMU dashboard), yaw handling, and smoothing.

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
- **Players.** Two spheres (body and head) and a racket (a rectangle and an
  oval) that plays a stroke to meet the ball, or follows the remote's IMU while
  one is connected. See [Player model and racket](#player-model-and-racket-planned).
  Players can also bob while idle and lean in the direction they're moving
  (`sim.players[p].vx`, `vy`).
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
- **Without hardware.** Players without a connected remote are played by the
  auto-player, so the page always shows a rally. The remotes are the only human control.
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
   The auto-player shows rallies working before any remote is connected.
5. **Basic 3D scene.** Add the court, net, ball with its blob shadow, and box players,
   with the camera matched to the old VGA view.
6. **Sound.** Port the effect table to `audio.ts`, then send `HAPTIC` on hits.
7. **Publish** to GitHub Pages and test on the demo laptop.
8. **The Wii-like look.** Add primitive-built players with procedural swings, the
   crowd, effects, and lighting.
9. **Game features.** Tennis scoring, service boxes, alternating servers, and tuning
   the hit window with real swings.
10. **Player movement** ([Player movement](#player-movement)). Done (2026-11-14);
    tune its constants with real swings after step 9.
11. **Player model and racket** ([Player model and racket](#player-model-and-racket-planned)).
    The two-sphere players and the auto stroke are done (2026-11-14).
    Following the IMU needs `PKT_POSE` (protocol v2) and a Mahony filter on the
    remotes, so it comes after the bridge and remotes are tested (step 1).
12. **Volleys** ([Stage 3: volleys](#stage-3-volleys)). Done (2026-11-14); tune the
    volley hit window and `NET_PLAYER_M` with real swings after step 9.

## Open questions

- Are both players right-handed? The racket side (forehand = right) and
  `SWING_SIGN` assume so. A left-handed player needs a per-player handedness
  setting that mirrors both.

- Should a player ever fail to reach the ball? The movement plan always finds a
  reachable contact point, as in Wii Tennis. Letting a very wide, hard shot be a
  clean winner would reward aim, but it takes control away from the person
  holding the remote.

- Does Hunter accept a console that only bridges, with the game, graphics, and sound
  in the browser?
- Is the demo laptop running Chrome or Edge, and do we need a projector?
- Is publishing the project's code allowed by the course policy? On a free GitHub
  account, Pages only publishes from public repositories, so publishing the web app
  this way makes the whole `pico-tennis` repo (firmware included) public. The
  alternative is a private repo with the page run locally (`npm run dev`).
