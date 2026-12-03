# Final project: Pico W remotes and a Pico 2 W console with VGA

Decided 2026-11-19. The **console is a Pico 2 W (RP2350)** and the two
**remotes are Pico W (RP2040)**. The console runs the whole game natively again;
the web UI is not used for now.

- **Remotes (Pico W).** Detect swings with an MPU6050 (Patrick's |accel| detector,
  gyro X for the direction) and send them over WiFi (UDP), with the serve button and
  heartbeats. A hit buzzes the haptic motor. Unchanged by this switch.
- **Console (Pico 2 W).**
  - **Network:** runs the WiFi access point and DHCP, and receives the remotes'
    20-byte UDP packets.
  - **Game:** runs the game at 60 Hz. `firmware/game/` is a line-for-line C port
    of the web app's `src/game/` and `src/pose.ts`: movement, contact planning,
    volleys, and the racket stroke.
  - **Graphics:** draws it on **VGA** (640×480, 16 colours, Hunter Adams'
    double-buffered `vga16_graphics_v3`). The view, two-sphere players, racket and
    HUD follow the web app's Three.js scene.
  - **Sound and haptics:** plays DAC sound effects (Lab 1 DDS), and buzzes the
    hitter's remote.
- **Web app (`web/`).** On hold. It still builds and its tests still pass, and
  `web/imu.html` (the IMU dashboard, over a remote's own USB) is still the tool for
  tuning the swing detector.

**Why the switch:** we now have a Pico 2 W for the console.
- **Memory:** its 520 KB of SRAM fits VGA double-buffered (2 × 153.6 KB), which the
  RP2040 couldn't, so the old "Why not VGA" reason is gone.
- **FPU:** its Cortex-M33 FPU runs the ported float game without changes (see
  [Native console](#native-console-pico-2-w)).
- **Course fit:** the embedded work is back on the boards: VGA, sound, the game and
  WiFi on the console, and the IMU on the remotes.

The browser design below (2026-11-12) is kept as the record of how the game was
developed, and as a fallback.

## Native console (Pico 2 W)

```
 Remotes 1 and 2 (Pico W)          Console (Pico 2 W)
+-------------------------+      +-----------------------------------------------+
| core 1: IMU 1 kHz ISR,  | UDP  | core 0: CYW43 AP + DHCP + lwIP (background)   |
|   swing detector        | ---> |   protothread_net: rx ring -> input queue,    |
| core 0: WiFi station,   |      |     haptic queue -> PKT_HAPTIC                |
|   serve button,         | <--- |   protothread_status: once-a-second log       |
|   haptic motor          | UDP  |   sound: DDS alarm ISR -> MCP4822 DAC         |
+-------------------------+      | core 1: once per VGA frame (protothread_frame)|
                                 |   input queue -> sim_on_swing / sim_on_button |
                                 |   sim_step() per 1/60 s elapsed (fixed DT)    |
                                 |   events -> sound_play, haptic queue          |
                                 |   render_frame() into the back buffer         |
                                 +-----------------------------------------------+
```

- **Code:**
  - `firmware/game/` (pure C, no SDK: physics, movement, sim, pose)
  - `firmware/console/console.c` (network, threads, main)
  - `render.c` (camera, court, net, players, racket, ball, HUD)
  - `sound.c`, and `VGA/` (copied unchanged from the earlier Pico 2 W console)
- **Why the game runs on core 1:** it steps on the same core that draws, once per
  VGA frame, so drawing needs no lock and no interpolation. Remote input arrives
  through a `queue_t` from core 0, and lwIP calls (haptics) go back through another,
  so lwIP stays on core 0.
- **Stepping:** the step count follows elapsed time (an accumulator, at most 4
  steps a frame), so a slow frame doesn't slow the game.
- **Init order:** `initVGA()` before `cyw43_arch_init()`. VGA claims PIO0 SMs 0–2
  by number, and the WiFi driver takes the next free one. Sound uses timer alarm 0;
  the SDK's alarm pool (and so the WiFi background context) uses alarm 3.
- **Drawing:** back to front.
  1. Clear to green.
  2. The court quad and lines.
  3. Shadows.
  4. Everything beyond the net, farthest first.
  5. The net.
  6. Everything in front of it.
  7. The HUD.

  The driver's `drawHLine`/`fillTri` don't clip negative coordinates, so every fill
  goes through `fill_convex()`/`fill_circle()` in render.c, which clip.
- **Camera:** tilt is 30° (the web view used 35°), which centres the court on 480
  rows. It still follows the near player back and tilts for the far player's head.
- **Float, not fix15:** the RP2350's Cortex-M33 has a single-precision FPU, so a
  float multiply or add is a single instruction, and `sqrtf`/`atan2f` are fast.
  - Fixed point would make the port slower, not faster.
  - It would also make it riskier: squared distances (v²/2a, hypot) overflow 16.16
    near 180 m², and every line would differ from the tested TypeScript.
  - Only the time fields are `double` (a few operations a step), so the clock
    doesn't lose milliseconds after hours.
  - The remotes (RP2040, no FPU) keep fix15 where it matters, in the IMU ISR.

### Build: two boards, one build

The SDK allows one `PICO_BOARD` per build directory.
- **Main build:** `build/` (`pico_w`, what VS Code configures) builds the remotes.
- **Nested build:** `firmware/CMakeLists.txt` builds the console in
  `build/console-pico2w/` (`pico2_w`) through `ExternalProject`, and copies its
  images to `build/firmware/`. So `cmake --build build` builds all three.
- **VS Code:** one flow for all three. Every image lands in
  `build/firmware/<target>.elf`, and **Run Project**, **Flash** and the debug config
  are keyed on the build target picked in the status bar (`tools/load.sh` maps it to
  its chip). The build writes per-target OpenOCD and SVD files for the debugger.
- **Editor:** a merged compile database (`build/merged/`, used by
  `.vscode/c_cpp_properties.json` and `.clangd`) covers both builds.
- **Flashing:** the console now uses SDK USB stdio, which includes the reset
  interface, so `picotool load -fx` reboots it into BOOTSEL itself (the USB-bridge
  console couldn't).

### Testing without the boards

- **`firmware/test/run.sh`:** builds the C game on the laptop and runs
  `game_test.c`.
  - These are the `sim.test.ts` cases (serve lands in the box, auto rally, missed
    swing loses the point, swing returns, gyro-X aim, a far swing ignored, button
    serve), plus shot clearance, the racket geometry, and four seeded one-minute
    rallies.
  - The rallies check that players stay in their zones.
- **Port check:** `run.sh trace` against `tools/sim_trace.ts` (the TypeScript sim)
  plays the same seeded 30 s auto rally.
  - All 36 hits, bounces and points come out on the same frames at the same
    positions to 3 decimals (2026-11-19).
  - Rerun it after changing either sim.
- **Pictures:** `run.sh preview <dir>` draws real console frames, using render.c and
  the unchanged VGA driver built against stand-in SDK headers (`test/host_vga/`).
  It writes them as images.

### Status (2026-11-19)

| Piece | State |
|---|---|
| Console (`tennis_console`, Pico 2 W) | Written and builds; the game and the drawing are checked on the laptop (above). **Not yet run on hardware.** Check first: VGA picture, `fps`/frame-time and `overruns` in the once-a-second log, sound, both remotes joining |
| Remotes (`tennis_remote_p1/p2`, Pico W) | Builds; Patrick's swing logic integrated. The serve button power-cycles the IMU (VCC on GP10) |
| Web app | On hold; still builds and tests |

### Next

1. **Bring up the console:** check the VGA picture, sound, both remotes joining, and
   the frame time on GPIO 3. The frame time must stay under 16.7 ms, and
   `overruns` in the log must stay at 0.
2. **Tune with real swings:** `ACCEL_*_G` on the remotes; `AIM_DEADBAND_DPS`,
   `HIT_ZONE_M` and the movement constants in `firmware/game/game_const.h`.
3. **Racket tracking** ([Racket tracking](#racket-tracking-the-on-screen-racket-follows-the-remote-planned-rp2350-console)).
4. **Tennis scoring and alternating servers** (still a TODO in `sim.c`'s `point_to()`).

## Repository layout

```
pico-tennis/
  CMakeLists.txt, pico_sdk_import.cmake   firmware CMake project (Pico SDK 2.3.0; build/ is pico_w,
                        the console builds nested in build/console-pico2w/ as pico2_w)
  firmware/common/      tennis_net.h (UDP packet), lwIP opts, protothreads; web_proto.h + cobs.c (USB bridge, unused now)
  firmware/game/        the game in plain C: physics, movement, sim, pose (C port of web/src/game, web/src/pose.ts)
  firmware/console/     tennis_console (Pico 2 W): access point, game loop, render.c (VGA), sound.c, VGA/
  firmware/remote/      tennis_remote_p1/p2 (Pico W): IMU, swing detection, serve button, haptics
  firmware/test/        laptop tests of the C game, the TS-vs-C trace, frame previews
  web/                  the web app (TypeScript, Three.js, Vite, Vitest), on hold; imu.html dashboard in use
  tools/                serial_dump.py (USB bridge, unused now), sim_trace.ts (TS sim trace)
  docs/PLAN.md          this file
  .vscode/              Pico extension + CMake Tools setup, flash/debug/web tasks
  .github/workflows/    deploy web/ to GitHub Pages
```

# Browser version (2026-11-12, on hold)

All three boards were **Pico W (RP2040)**.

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

The bridge firmware (`console.c` with TinyUSB, `usb_descriptors.c`) was replaced
on 2026-11-19 and is in git history before then; `web_proto.h`, `cobs.c` and
`tools/serial_dump.py` stay for when a bridge comes back.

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

## Status of the browser version (2026-11-12)

| Piece | State |
|---|---|
| Console bridge firmware (`firmware/console/`) | Written and builds for `pico_w`; **not yet run on hardware** |
| Protocol (`firmware/common/web_proto.h`, `firmware/common/cobs.c`) | Written; COBS, CRC, and both message directions tested on the laptop against `tools/serial_dump.py` |
| `tools/serial_dump.py` | Written; tested on the laptop, not yet against a board |
| Remotes | Unchanged code, comments updated; builds for `pico_w`; ISR timing not yet measured |
| Web app (`web/`) | Baseline written: Web Serial link, protocol, game logic ported from `console.c`, Three.js view matching the old VGA picture. 16 Vitest tests pass; type check and build pass; a headless Chrome run shows auto-rallies. **Not yet tested against a console**, not a git repo yet, no sound |

## What changed for the browser version (2026-11-12)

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

## Browser architecture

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
| `0x01 REMOTE_PKT` | console → page | `web_remote_pkt_t`, 24 B | One remote packet (swing, button, heartbeat), forwarded as soon as it arrives |
| `0x02 PONG` | console → page | `web_pong_t`, 8 B | Reply to `PING`, for measuring round-trip time |
| `0x03 LOG` | console → page | text, 0–200 B | Debug text. The console sends one when a page connects |
| `0x81 PING` | page → console | `web_ping_t`, 4 B | Sent every second with the page's clock |
| `0x82 HAPTIC` | page → console | `web_haptic_t`, 4 B | Buzz one remote's motor; the console relays it as `PKT_HAPTIC` |

Types `0x80` and up go from the page to the console, so a message's direction is
obvious from its type in a dump.

### Payloads

`web_remote_pkt_t` is the remote's 20-byte `tennis_pkt_t`, unchanged, after the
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
| 12 | i16 | `peak_dps`: swing only, the swing's strength: peak \|accel\| mapped onto 300–1500 °/s, the scale the game expects |
| 14 | u16 | `duration_ms`: swing only, time above the start threshold |
| 16 | i16 | `pitch_cdeg`: orientation at the event, hundredths of a degree |
| 18 | i16 | `roll_cdeg` |
| 20 | i16 | `aim_dps`: swing only, gyro X at the peak \|accel\|, °/s; + = left, − = right |
| 22 | u16 | `peak_mg`: swing only, the peak \|accel\|, milli-g |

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

1. **Remote.** The remote's swing detector sends a 20-byte `tennis_pkt_t` over UDP
   (`remote.c`).
2. **Copy out of lwIP.** In the lwIP background interrupt, `remote_udp_recv()` checks
   the length, magic, and player, then copies the packet and the arrival time into
   `remote_rx_ring`.
3. **Fill the struct.** `protothread_remote_rx` builds a `web_remote_pkt_t`
   (`console_ms` + the packet).
4. **Serialize.** `page_send()` writes `[version][type]`, then `memcpy`s the payload
   in, then appends the CRC, for a 28-byte envelope. It uses `memcpy`, never a cast:
   `&env[2]` isn't word-aligned, and the M0+ faults on unaligned word access.
5. **COBS encode.** This gives 29 bytes with no zeros. Adding the `0x00` makes 30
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
  envelope   02 81 | 00 01 00 00 | e1 3a
  wire       03 02 81 02 01 01 03 e1 3a 00

HAPTIC       player 1, 80 ms
  wire       04 02 82 01 02 50 03 08 9b 00

REMOTE_PKT   console_ms 123456, swing, player 2, seq 7, remote_ms 99999,
             peak_dps 1234, duration 0, pitch -1.50°, roll 45.00°,
             aim_dps -420, peak_mg 3100
  envelope   02 01 | 40 e2 01 00 | 7e 02 02 07 | 9f 86 01 00 | d2 04 | 00 00 | 6a ff | 94 11
             | 5c fe | 1c 0c | 70 b1
  wire       06 02 01 40 e2 01 08 7e 02 02 07 9f 86 01 03 d2 04 01 0b 6a ff 94 11 5c fe 1c 0c 70 b1 00
```

To decode COBS, read a code byte `c`, copy the next `c − 1` bytes, then output a
`0x00` unless `c` was `0xFF` or the input has ended. For the PING: `03` → `02 81` +
`00`, `02` → `01` + `00`, `01` → `00`, `03` → `e1 3a`, end.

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

## Bridge console firmware (replaced 2026-11-19)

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

**2. Remote: follow the IMU.** *Superseded (2026-11-19) by
[Racket tracking](#racket-tracking-the-on-screen-racket-follows-the-remote-planned-rp2350-console),
written for the native console.*

*New data.* The page only gets the remote's pitch and roll twice a second, in
heartbeats, and once per swing. That's far too slow to animate a swing. Add a
pose packet:

- **`PKT_POSE = 4`** in `tennis_net.h`. It's the same 20 bytes, with the
  first four int16 fields after `remote_ms` reinterpreted as a unit quaternion
  (qw, qx, qy, qz) scaled by 16384.
  - Give it its own named struct, or a union in `tennis_pkt_t`, and add
    `_Static_assert`s for the offsets.
  - Remotes send it at `POSE_HZ` (60 Hz) from `protothread_send` on core 0.
- **Bump `WEB_PROTO_VERSION` to 3,** in `web_proto.h` and `protocol.ts` in the
  same commit, as the protocol rule requires. Add a `POSE` test vector to
  `protocol.test.ts`, and teach `serial_dump.py` to print poses (throttled).
- **Bandwidth:** 60 Hz × 2 remotes = 120 UDP packets/s. Forwarded over USB as
  `REMOTE_PKT` messages (about 31 bytes framed), that's about 3.7 KB/s, well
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
  Find it with the IMU dashboard in the same session as checking the sign of
  gyro X, which aims the shot. Later, the dashboard could also show the
  quaternion.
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
2. `PKT_POSE`, protocol v3, and the decoding, plus `serial_dump.py`, with
   the remote sending its current pitch and roll as a quaternion (no yaw) to
   test the path end to end.
3. The Mahony filter on the remote, measured on GPIO 2.
4. The mount rotation (with the IMU dashboard), yaw handling, and smoothing.

### Racket tracking: the on-screen racket follows the remote (planned, RP2350 console)

Planned 2026-11-19. This section replaces "2. Remote: follow the IMU" under
[Racket orientation: two modes, per player](#racket-orientation-two-modes-per-player)
for the new single-board console: a **Pico 2 W** that runs the AP, the 60 Hz sim,
VGA (640×480, 16 colours, `vga16_graphics_v3`, core 1 draws), and DAC sound. The
earlier version assumed the browser drew the racket; here the console does.
Anything not measured or confirmed in a source is marked *(to check)*. Cycle counts
marked *(est.)* are estimates, not measurements.

**Decisions in one place**

| Question | Decision | Main reason |
|---|---|---|
| Who computes orientation | The **remote**, in software: a 6-axis **Mahony** filter in float, at 1 kHz in the existing IMU ISR | It sees every 1 kHz sample. The DMP would force a 200 Hz sample rate and ±2 g, which breaks the swing detector |
| MPU6050 DMP | **Not used** | See [DMP](#the-mpu6050-dmp-rejected) |
| Packet | **`PKT_POSE = 4`**, the same 20 bytes: a Q14 quaternion, peak gyro, and flags | It fits the v2 layout with no new fields |
| Pose rate | **`POSE_HZ` = 100** per remote, a `#define` | Every 59.5 Hz VGA frame gets a fresh pose. About 4% of airtime *(est.)* |
| Mount (board → racket) | A constant per player on the console, found once with a two-pose gravity calibration (`tools/mount_cal.py`) | It only needs gravity, so yaw drift can't affect it |
| Yaw (no magnetometer) | Console side: **"point at the screen and press serve" snaps heading to 0**, plus a **slow leak toward 0 while the remote is still**. Swings use the full gyro yaw | Drift is slow and swings are short, so short-term gyro yaw is accurate |
| What the racket means for gameplay | **Cosmetic.** Hits stay decided by `PKT_SWING` and the hit window | As now |
| Blending | Stage 1: show the IMU pose as it is. Stage 2 (optional): a contact assist that pulls the face onto the ball around a hit | Ship the honest version first and judge it on real play |
| Remote lost | After 250 ms with no pose, blend to the auto stroke over 200 ms | Same rule as the old plan |

#### The MPU6050 DMP (rejected)

What it offers:

- The on-chip DMP fuses gyro and accel into a quaternion and writes it to the FIFO,
  so the remote would run no filter.
- **i2cdevlib's `MPU6050_6Axis_MotionApps20`** uploads a 1929-byte DMP image
  (plus a 192-byte config and 47-byte updates). It writes a 42-byte FIFO packet
  (quaternion as 4 × int32, gyro, accel) and sets 200 Hz, DLPF 42 Hz, ±2000 °/s.
  The quaternion is read as int16 / 16384.
- **`MotionApps612`** (Motion Driver 6.12 image) uploads 3062 bytes and writes a
  28-byte packet. It sets **accel ±2 g**, DLPF 188 Hz, and `SMPLRT_DIV` = 4.
  It also runs a gyro calibration after about 0.5 s without motion. Its FIFO rate
  divisor is fixed inside the image (default 1, so likely 100 Hz output, *to check*).
- Ports: i2cdevlib and Electronic Cats' fork (Arduino C++, MIT) are the usual
  source, and there's a Rust crate (`mpu6050-dmp`). There's **no known Pico SDK C
  port of the DMP loader**. The Pico C libraries found only read raw data
  *(to check)*. A port means rewriting the I2Cdev layer, roughly 400 lines.

Why not:

1. **It takes over the sample rate.** The register map says "the sensor register
   output, FIFO output, DMP sampling and Motion detection are all based on the
   Sample Rate". With the DMP at 200 Hz, the raw registers also update at 200 Hz
   (and are low-passed at 42 or 188 Hz). The swing detector needs 1 kHz with the
   DLPF off (`DLPF_CFG` 0: 260 Hz accel bandwidth, as now).
2. **It assumes ±2 g.** Both images set or assume ±2 g (+1 g = 16384). The swing
   detector's thresholds are 2–4 g at ±16 g. Changing `ACCEL_CONFIG` under the DMP
   would mis-scale its gravity reference *(to check; not pursued)*.
3. **The serve-button power cycle** would have to re-upload and verify 2–3 KB
   (about 0.15 s at 400 kHz *(est.)*) on every press, on top of the current 0.4 s.
4. **Clones.** Many GY-521 boards carry non-InvenSense chips (WHO_AM_I 0x70,
   0x72, or 0x98), and there are reports of DMP load or verify failures on them.
   `remote.c` already accepts any WHO_AM_I because "clones vary".
5. **Licence.** The i2cdevlib wrapper is MIT, but the DMP image is InvenSense's
   binary, and its terms are unclear *(to check)*.
6. **It gains nothing on yaw.** Its 6-axis output drifts in yaw like any
   gyro + accel filter.

#### Mahony on the RP2040 (soft float)

- **Operation count.** A 6-axis Mahony update with an accel gate and a PI bias
  term, compiled with arm-none-eabi-gcc 15.2 at `-O2` for `cortex-m0plus` in a
  scratch file, makes **44 fmul, 33 fadd/fsub, 2 fdiv, 2 sqrtf, and 2 fcmp** calls
  (880 bytes of code). Madgwick's IMU update is about 109 scalar ops, so it's no
  cheaper.
- **Cost per op.** On RP2040, `pico_float` uses the bootrom's hand-coded float
  routines (`pico/float.h`, SDK 2.3.0). Qfplib-M0 by the same author, measured on
  a Cortex-M0, takes about fadd 76, fmul 62, fdiv 83, and fsqrt 67 cycles,
  including call overhead. The RP2040 bootrom is assumed to be similar *(to check
  with the SDK's `float_benchmark.c`)*.
- **Estimate:** 44×62 + 33×77 + 2×83 + 2×67 + about 500 of loads and calls ≈
  **6,000 cycles ≈ 40 µs at 150 MHz** *(est.; budget 35–60 µs)*.
- **Fixed point (Q2.30)** needs 32×32→64-bit products, which the M0+ doesn't have
  in hardware (each is an `__aeabi_lmul` call, as a scratch compile confirms).
  That's about 44 × 25 cycles plus two integer square roots ≈ 1,500–2,000 cycles
  ≈ **10–13 µs** *(est.)*. fix15 (Q16) is too coarse: at 1 kHz, 1 °/s is 0.57 LSB
  of the half-angle step, so slow rotations vanish. Only go to Q30 if the float
  version doesn't fit.
- **The ISR budget at 1 kHz** (`on_pwm_wrap`, measured on GPIO 2):

  | Part | Now | Planned |
  |---|---|---|
  | I2C: two 6-byte reads at 400 kHz (≈ 84 bit times each) | ≈ 420 µs *(est.)* | One **14-byte burst** 0x3B–0x48 (≈ 156 bit times) ≈ 390 µs *(est.)*. It's also coherent: the register map says a burst read is from one sampling instant, and today's two reads can straddle an update |
  | Complementary filter (2 atan2f, 2 sqrtf) | ≈ 15–25 µs *(est.)* | Removed |
  | Mahony | — | ≈ 40 µs *(est.)*; it also gives \|a\| for the swing detector |
  | Swing detector, dashboard low-pass | a few µs | Same |
  | **Total** | ≈ 450 µs | **≈ 440–480 µs, under 50% of core 1** *(est.)* |

- **Decision: Mahony in float in the ISR at 1 kHz.**
  - If GPIO 2 shows more than 600 µs, run the filter in core 1's loop on a queue of
    raw samples (as the dashboard does), or average two gyro samples and update at
    500 Hz.
  - Only after that, go to Q30.
  - Mark the ISR `__not_in_flash_func` if GPIO 2 shows jitter from XIP cache misses
    while core 0 runs WiFi *(to check)*.
- **The I2C timeout must grow.** `mpu6050_read_raw()` uses 250 µs timeouts. A
  14-byte read takes about 340 µs *(est.)*, so set about 1000 µs.

**Filter details** (`firmware/remote/imu_filter.c/.h`, no SDK headers, so it builds on the host):

- `q` maps board vectors to the remote's world frame (z up, heading arbitrary).
  It's initialised from the first accelerometer sample (tilt from gravity, yaw 0),
  so there's no 1 s settling at boot.
- Gains:
  - Kp = 1 rad/s per unit error, so tilt converges with τ ≈ 1 s, like Lab 3's 0.999
    at 1 kHz.
  - Ki = 0.02, which learns the x/y gyro bias, the part gravity can see.
- **Accel gate:** skip the correction unless 0.9 g < |a| < 1.1 g *and* |ω| < 300 °/s.
  During a swing, centripetal acceleration (r·ω² ≈ 0.1 m × (20 rad/s)² ≈ 4 g) would
  tip "down" the wrong way.
- **Gyro bias:**
  - **At boot:** wait for 1 s of stillness (|ω − b| < 5 °/s and ||a| − 1| < 0.05 g),
    average the gyro over it, set `BIAS_VALID`, and give a short haptic buzz.
    "Power the remote on lying on the table" goes in the README.
  - **After that:** refine the bias in every 1 s still window with a small gain.
    That covers the z axis, which Ki can't see.
  - Keep the bias in software, not the MPU's offset registers, because the
    serve-button power cycle resets those registers.
  - The MPU6050's initial gyro zero-rate offset is up to ±20 °/s, and its scale
    tolerance is ±3%, from the product spec *(to check against PS-MPU-6000A)*. A 3%
    scale error turns a 180° swing into 5° of heading error, which the yaw leak
    then removes.
- **Saturation:** at ±2000 °/s, count samples at or above 1990 °/s per swing and
  set `GYRO_CLIPPED`.
  - Whether real swings clip is *to check* on the IMU dashboard. No published
    figure was found.
  - Clipping shows up as heading error after the swing. Tilt recovers through the
    accel correction within about 1 s.
- **Pitch and roll** for heartbeats and swing packets are computed from `q` on
  core 0 when the packet is sent (2 atan2f, a few times a second), so there's one
  estimate.
- **Hand-off to core 0:** a sequence-counter double buffer (seqlock) of
  `{q, sample_ms, max_abs_gyro, flags}` with `__dmb()`. Core 0 retries if the count
  is odd or changed.
- **IMU power cycle:** while the IMU is down, keep `q` and set `IMU_DOWN`. When it's
  back, resume integrating, keeping the bias and `q`.
  - **Recommendation:** power-cycle only when the IMU has stopped answering
    (WHO_AM_I fails, or 50 identical samples in a row), not on every serve press.
    Every press now blanks the IMU for 0.4 s, exactly while the server is swinging
    on screen.
  - That changes Patrick's design, so agree it with him first.

#### Yaw with no magnetometer

Options considered:

| Strategy | Good | Bad |
|---|---|---|
| Pitch/roll only, azimuth from the auto stroke | No drift at all | A forehand is mostly rotation about the vertical. The swing you see wouldn't be yours |
| Re-centre on the serve button | Exact, and the player chooses when | Only the server presses. The receiver can go a whole game without pressing |
| Re-centre when still | Automatic | A player holding the racket out to the side gets pulled forward |
| Anchor to the player's facing with a slow leak, plus a snap on the button | Bounds the drift for both players and keeps swings fully gyro-driven | Holding the racket off-centre creeps back slowly (cosmetic) |

**Decision: the last row, all on the console** (`racket_track.c`):

- **Heading convention.** The racket's long axis pointing at the screen (the net)
  is heading 0. Each player's frame is x = their right, y = toward the net, z up.
- **Snap.** On `PKT_BUTTON` from player p, rotate p's yaw offset so the current
  heading becomes 0. Skip it if the long axis is within 35° of vertical
  (|dir.z| > 0.82), where heading is ill-defined.
  - The HUD says "point at the screen and press serve to re-centre", as in Wii
    Sports Resort.
  - Any press re-centres, even one the game ignores.
- **Leak.** While the pose has `STILL` set (the remote saw |ω| < 20 °/s for 0.5 s)
  and |dir.z| < 0.82, pull the heading toward 0 with τ = 3 s.
  - It's off whenever `SWING_ACTIVE` is set, or the last pose's `max_abs_gyro` is
    over 60 °/s.
  - Tuning option: a dead zone, so only error beyond ±40° leaks. That keeps
    deliberate off-centre holds.
- **Expected drift.** With the bias calibrated, the residual drift is a few
  degrees per minute *(est.)*. Most of the heading error will come from clipped
  swings and the 3% scale error, and the leak removes both within seconds.

#### Mount calibration (board → racket)

- **Racket frame:** x_r is across the face, y_r is the long axis from grip to head,
  and z_r is the string normal on the **front** face. Mark the front with tape. A
  forehand hits with the front and a backhand with the back.
- **Procedure.** `tools/mount_cal.py` reads the remote's USB dashboard stream
  (`imu 1`, `$I` lines with low-passed accel in mg), so it needs no console UI:
  1. "Stand the racket on its butt cap, head up, still." Average the accel for 1 s.
     That's **y_r in board coordinates** (accel reads +1 g up).
  2. "Lay it flat, front face up." Average for 1 s. That's **z_r**.
  3. Reject the result if the two directions aren't 90° ± 10° apart. Otherwise
     z_r ← normalise(z_r − (z_r·y_r) y_r), and x_r = y_r × z_r.
  4. Print `M` (columns x_r, y_r, z_r, racket → board) as a quaternion initialiser
     for `firmware/console/racket_mount.h`, one per player (the remotes are built
     per player, `PLAYER_ID`).
- **Redo it** whenever a board is re-mounted. Two poses are enough, because
  gravity fixes two axes and orthogonality fixes the third.
- **The world pose:** q_racket = Q_FACING(p) · Q_yaw(p) · q_remote · M.
  - Q_FACING turns player 2 by 180° about z.
  - Q_yaw is the snap/leak state.

#### The pose packet

`PKT_POSE = 4`, the same 20 bytes, with a union in `tennis_pkt_t`:

| Offset | v2 field (swing) | `PKT_POSE` field | Encoding |
|---|---|---|---|
| 0–3 | magic, type, player, seq | same | `seq` shared with every packet type, so gaps show losses |
| 4 | `remote_ms` | `sample_ms` | ms since boot **of the IMU sample** in `q`, not the send time |
| 8 | `peak_dps` | `qw` | int16, ×16384 (Q14). The filter keeps \|q\| = 1, so it never overflows |
| 10 | `duration_ms` | `qx` | int16 (the union makes the slot signed) |
| 12 | `pitch_cdeg` | `qy` | int16 |
| 14 | `roll_cdeg` | `qz` | int16 |
| 16 | `aim_dps` | `max_gyro_dps` | int16: max \|ω\| on any axis since the last pose |
| 18 | `peak_mg` | `flags` | uint16, below |

- **`flags`:**
  - bit 0 `BIAS_VALID`
  - bit 1 `STILL`
  - bit 2 `SWING_ACTIVE` (detector state, known at swing *start*, about 100–200 ms
    before `PKT_SWING`)
  - bit 3 `GYRO_CLIPPED` (since the last pose)
  - bit 4 `ACCEL_GATED` (no gravity correction for more than half the samples since
    the last pose)
  - bit 5 `IMU_DOWN`
  - bits 8–15: `imu_power_cycles` & 0xFF
- **Asserts:** `_Static_assert`s on `sizeof` (20) and on `offsetof` each pose field.
- **Resolution:** Q14 resolves about 0.007°, far below a pixel.
- **Sending:** `protothread_send` sends at `POSE_HZ` while WiFi is up. Heartbeats
  stay at 2 Hz (simplest; the console counts any packet as alive).
- **Versioning:** the web page is out of the loop, so nothing to bump now. If the
  page comes back through a USB bridge, bump `WEB_PROTO_VERSION` to 3 then.

#### Latency, bandwidth, loss

- **Air:** a 20-byte payload + 8 UDP + 20 IP + 8 LLC + 24 MAC + 4 FCS + 16 CCMP
  ≈ 100 B per frame. 2 remotes × 100 Hz = 200 frames/s ≈ 20 KB/s.
  - Airtime, counting preamble, ACK, and backoff (≈ 0.2 ms each), is about 4%
    *(est.)*.
  - On the remote, `udp_sendto` costs about 0.1–0.3 ms of core 0 per packet
    *(to check)*.
- **Loss:** 802.11 retries unicast frames at the MAC level, so app-level loss
  should be rare *(to check with `seq` gaps while VGA runs)*. A lost pose just
  widens one interpolation span.
- **Latency budget at 100 Hz:**

  | Stage | Delay |
  |---|---|
  | Sensor (DLPF 0: about 1 ms) + waiting for the next 1 kHz sample | 1–2 ms |
  | Waiting for the next pose send | 0–10 ms (5 average) |
  | WiFi | 1–5 ms typical, tens of ms on retries *(to check)* |
  | Console interpolation delay `D` | 12 ms (tunable, 0 = newest pose) |
  | Snapshot → drawn → shown (double buffer) | 17–34 ms |
  | **Total** | **about 40–60 ms** *(est.)* |

  The display pipeline dominates. At 60 Hz the old figure (15–25 ms) left out
  display.
- **Console timing** (per player, in the UDP receive callback on core 0):
  - Push `{sample_ms, q, flags, max_gyro, arrival_us}` into an 8-entry ring.
  - **Clock offset:** offset = arrival_ms − sample_ms. Track the **minimum** over a
    2 s window: it follows the least-delayed packet and tracks crystal drift
    (±30 ppm is 0.06 ms/s).
  - **Render time:** in the remote's clock, t = now − offset − `D`. Nlerp between
    the two poses that bracket t; the poses are close, so nlerp ≈ slerp.
  - **If no newer pose:** extrapolate with the angular velocity from the last two
    poses for up to 40 ms, then hold.
  - **After `POSE_TIMEOUT_MS` (250 ms) without a pose:** lost (see blending).
- **Where it runs.** Core 0 computes each player's `RacketPose {grip, dir,
  normal, mode, front_visible}` into the view snapshot after each sim step. Core 1
  only projects and draws.
- **Counters for the debug HUD:** pose rate, `seq` gaps, latest age, clipped and
  gated counts per player.

#### Drawing on the RP2350 VGA

- **Quaternion → axes.** q_racket gives a 3×3 matrix (≈ 30 flops).
  dir = R·(0,1,0), normal = R·(0,0,1), across = R·(1,0,0).
- **Position from the spoke,** as in `pose.ts`: grip = body_centre + dir ×
  `GRIP_FROM_CENTER_M`. The IMU gives orientation only, and the spoke turns it into
  a position, so pointing forward puts the racket in front of the body.
  - Clamp the elevation to `ELEVATION_RANGE` (−50°…70°) by rotating the whole frame
    about the horizontal axis ⟂ dir. Otherwise a racket pointing down would put the
    head through the court.
- **Points** (×`RACKET_DRAW_SCALE` 1.6):
  - handle: grip → throat, grip + dir·`HANDLE_L`
  - head centre: c = throat + dir·`HEAD_L`/2
  - **N = 16 oval points:** c + cos θ·(`HEAD_L`/2)·dir + sin θ·(`HEAD_W`/2)·across
  - Project each with the existing `project()` (`CAM_Y` −6, `CAM_Z` 7, 35°,
    `FOCAL` 500).
- **Fill:** a new `fill_convex_poly(pts, n, color)`: a scanline edge walk with
  clipping to 0–639 and 0–479, using `drawHLine` only for clipped spans.
  - **`drawHLine` and `fillTri` don't clip x < 0 or y < 0.** A negative y writes
    before the frame buffer, which corrupts memory.
  - A near player behind the baseline can put the racket below row 479 (y = −3 m
    projects to about row 500 *(est.)*), so clipping is required.
- **Which side shows:** front_visible = normal · (camera − c) > 0.
  - Front: solid **WHITE**. Back: solid **CYAN**. Rim: a **BLACK** outline (the
    court is BLUE). Handle: **DARK_ORANGE**, 2 px.
  - Alternative: the back as 3 + 3 white string lines with no fill, so the court
    shows through.
  - Pick on the monitor. Yes, the 16 colours are enough.
  - **Edge-on** (|n̂·v̂| < 0.15): draw only the rim polyline, since the fill would be
    a sliver.
- **Draw order:** if the head centre is closer to the camera than the body
  centre, draw the racket after the body; otherwise before.
- **Size and cost:**
  - The near head is about 33 × 26 px at a depth of about 8.2 m. The far head is
    about 10 × 8 px.
  - Cost per racket: 19 projections (≈ 1k cycles with the FPU's VDIV) + fill
    (≈ 30 spans ≈ 3k) + rim (≈ 100 px of Bresenham ≈ 2k) + handle (≈ 1.5k)
    ≈ **8–10k cycles ≈ 60 µs**.
  - Two rackets take about 0.1 ms of the 16.8 ms frame (under 1%) *(est.;
    check on GPIO 22)*.

#### Gameplay: what the racket shows

- **Modes per player:**
  - **AUTO** (the existing stroke) when there's no remote, the pose is lost, or
    `BIAS_VALID` is clear.
  - **IMU** otherwise.
  - Switching either way slerps over 200 ms instead of jumping.
- **Stage 1: trust the IMU.** The racket is the remote, always.
  - The ball leaves on `PKT_SWING` arrival, which is at the *end* of the swing
    (|a| back under 1.3 g), so on screen the racket is usually in its
    follow-through when the ball goes.
  - That's honest, and it's the first thing to try on real players.
- **Stage 2 (optional): contact assist.** Use it if stage 1 looks disconnected.
  - **Contact pose:** `racketPose()` at `anglesTo(ball)`, so the strings are on the
    ball and face the net.
  - **Weight w toward it:**
    - Rises with τ = 40 ms while `SWING_ACTIVE` is set, the player has a plan, and
      the ball is within the hit zone plus 1 m. The pose packet carries
      `SWING_ACTIVE` from swing start, so the console sees it before the swing
      packet.
    - On the hit event, w = 1 for 50 ms, then decays with τ = 80 ms.
    - With no hit, w decays as soon as `SWING_ACTIVE` clears.
    - The serve uses the same rule, with the ball at the toss.
  - **Effect:** the swing still comes from the hand, but at contact the face is on
    the ball. It also hides the least reliable IMU moments (accel gated, gyro
    clipped).
  - **Rejected:** snapping to the auto stroke for the whole ±0.25 s around the
    planned contact. That shows a perfect swing even when the player swung early or
    late, and hides real misses.
- **Remote lost:** blend to AUTO over 200 ms, and the HUD shows "P1 auto". Blend
  back over 300 ms when poses return.
- **Not changed:** `on_swing()`, the hit window, aim from gyro X, and strength
  from peak |a|. Using the tracked racket for aim or contact is a later idea.

#### Order of work, with checks

Remote:

1. **One 14-byte burst read**, with the timeout raised to 1000 µs.
   - *Check:* the GPIO 2 high time before and after (scope). The dashboard traces
     are unchanged.
2. **`imu_filter.c` (Mahony + bias + still detector), host-tested,** replacing
   the complementary filter. Pitch and roll now come from `q`.
   - *Host tests:*
     - A still board with a wrong start converges to gravity within 3τ.
     - 90 °/s about z for 1 s gives 90° ± 1° of yaw.
     - A 3 g centripetal burst moves tilt by less than 2°.
     - Ki learns an x bias of 2 °/s.
     - `BIAS_VALID` sets only after 1 s still.
   - *Board checks:*
     - Slow tilts agree with atan2 of the accel within 2°.
     - The ISR is under 600 µs on GPIO 2.
     - Clip counts during hard swings, read on the dashboard.
3. **`PKT_POSE`** with the union and `_Static_assert`s, the seqlock, and sending at
   `POSE_HZ`. Make the IMU power cycle conditional, if Patrick agrees.
   - *Checks:*
     - The UART log prints q at 2 Hz, and |q| = 1.
     - Packets/s on the console ≈ 100 per remote.

Console:

4. **Decode and timing:** per-player ring, clock offset, interpolation/extrapolation,
   timeout, and HUD counters. Pure C (`racket_track.c`), host-tested.
   - *Host tests:*
     - A known packet decodes to the expected normalised q.
     - Nlerp hits its endpoints.
     - Extrapolation stops at 40 ms.
     - 250 ms of silence gives AUTO.
     - The offset tracks the minimum.
   - *Board check:* `seq` gaps per minute with VGA on.
5. **Frame chain:** facing, yaw snap and leak, and the mount (identity first).
   - *Host tests:*
     - An identity mount leaves the pose unchanged.
     - The snap gives heading 0 and is skipped near vertical.
     - The leak converges when `STILL` and doesn't act with `SWING_ACTIVE`.
     - Player 2 is mirrored.
6. **`tools/mount_cal.py` and `racket_mount.h`.**
   - *Test:* synthetic gravity pairs give a known M, and a non-perpendicular pair
     is rejected.
   - *Board check:* with the racket held at known poses (head up, pointing at the
     screen, front face up), the drawn racket matches.
7. **Drawing:** projection, `fill_convex()` (render.c, already clipped), front/back colours,
   edge-on, and draw order.
   - *Host test:* the filler on a fake 640×480 buffer with guard bytes. Polygons
     fully or partly off-screen never touch the guards.
   - *Board check:* GPIO 3 frame time with both rackets.
8. **Modes and blending** (AUTO ⇄ IMU and lost).
   - *Board check:* unplug a remote mid-rally and see a smooth switch to auto.
9. **Measure:**
   - End-to-end latency: film the hand and the monitor with a 240 fps phone and
     count frames between real and drawn motion.
   - Tune `D` (0 vs 12 ms) and the leak τ by eye.
10. **Stage 2 contact assist**, only if stage 1 looks wrong in play. Tune τ and
    the zone with real swings.

#### Risks and open points

- **The ISR budget** is an estimate. If I2C plus float goes past about 60% of core
  1, use the 500 Hz loop fallback.
- **Gyro clipping at ±2000 °/s** in hard swings would corrupt heading for a few
  seconds after each swing *(to check on the dashboard)*. The leak and the snap
  contain it. The MPU6050 has no wider range.
- **The serve-press IMU power cycle** blanks tracking for 0.4 s at each serve.
  The fix needs Patrick's agreement.
- **The yaw convention** depends on players actually pointing at the screen when
  they press serve. Teach it on the HUD.
- **WiFi jitter** with the Pico 2 W doing AP, VGA, and sound on one board *(to
  check: `seq` gaps and age histogram)*.
- **Clipping bugs** in the VGA library's `drawHLine`/`fillTri` (no x < 0 or y < 0
  check) can corrupt RAM. Route every racket span through the clipped filler.
- **The mount** changes if the board shifts in the handle, so re-run
  `mount_cal.py`.
- **The racket and the ball disagree** on screen in stage 1 (by design). Players
  may read it as a missed hit.

#### Sources

- MPU-6000/6050 Register Map rev 4.2 (RM-MPU-6000A-00): Sample Rate drives
  registers, FIFO, and DMP; the DLPF table; burst-read coherence.
  https://cdn.sparkfun.com/datasheets/Sensors/Accelerometers/RM-MPU-6000A.pdf
- MPU-6000/6050 Product Specification (PS-MPU-6000A), for the ZRO tolerance and
  scale factor (not fetched; numbers *to check*).
  https://invensense.tdk.com/wp-content/uploads/2015/02/MPU-6000-Datasheet1.pdf
- i2cdevlib MotionApps 2.0 (image size, packet, 200 Hz, DLPF 42 Hz, Q14 quaternion, MIT).
  https://github.com/jrowberg/i2cdevlib/blob/master/Arduino/MPU6050/MPU6050_6Axis_MotionApps20.cpp
- i2cdevlib MotionApps 6.12 (3062-byte image, 28-byte packet, ±2 g, run-time gyro calibration).
  https://github.com/jrowberg/i2cdevlib/blob/master/Arduino/MPU6050/MPU6050_6Axis_MotionApps612.cpp
- Electronic Cats MPU6050 library (i2cdevlib fork; 2.0, 6.12, and 4.1 classes). https://github.com/ElectronicCats/mpu6050
- Rust `mpu6050-dmp` crate (bare-metal DMP reference). https://docs.rs/mpu6050-dmp
- Pico SDK MPU6050 C library (raw reads; DMP support *to check*). https://github.com/HumansAreWeak/rpi-pico-mpu6050
- Clone reports: WHO_AM_I 0x98 (https://forum.arduino.cc/t/mpu-6050-a-module-problems-who-am-i-reports-0x98-not-0x68-as-it-should-fake-mpu-6050/861956),
  DMP connection failure (https://forum.arduino.cc/t/mpu6050-connection-failure-with-dmp/925131),
  i2cdevlib issue on DMP verification failing (https://github.com/jrowberg/i2cdevlib/issues/371; seen only in a search summary, not opened).
- Qfplib-M0 cycle counts (fadd 76, fmul 62, fdiv 83, fsqrt 67, fatan2 673). https://github.com/mysterywolf/Qfplib-M0-full/blob/master/README.md
- Pico SDK float benchmark (to measure the bootrom routines). https://github.com/raspberrypi/pico-sdk/blob/master/test/pico_float_test/float_benchmark.c
- Pico SDK 2.3.0 `pico/float.h` (RP2040 uses the bootrom's hand-coded float), local: `~/.pico-sdk/sdk/2.3.0/src/rp2_common/pico_float/include/pico/float.h`
- Cornell ECE 4760, RP2040 floating point vs fixed point. https://people.ece.cornell.edu/land/courses/ece4760/RP2040/C_SDK_floating_point/index_floating_point.html
- RP2040/RP2350 float benchmark. https://github.com/tana/pico_float_bench
- Madgwick internal report (IMU update ≈ 109 scalar ops). https://courses.cs.washington.edu/courses/cse466/14au/labs/l4/madgwick_internal_report.pdf
- Mahony filter reference. https://ahrs.readthedocs.io/en/latest/filters/mahony.html. Original paper: Mahony, Hamel, Pflimlin, "Nonlinear Complementary Filters on the Special Orthogonal Group", IEEE TAC 53(5), 2008, doi:10.1109/TAC.2008.923738
- Hunter Adams' `vga16_graphics_v3.c` (`drawHLine`/`fillTri` without negative-coordinate clipping) and the `final-tennis-rp2350-standalone` camera (`project()`), local: `Hunter-Adams-RP2040-Demos`, `Labs/Final_Tennis/`
- Repo: `firmware/remote/remote.c`, `mpu6050.c/.h`, `firmware/common/tennis_net.h`, `web/src/pose.ts`, `web/src/game/sim.ts` (`onSwing`, `HIT_ZONE_M`)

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

## Resource budget (bridge console, Pico W)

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
    Following the IMU needs `PKT_POSE` (protocol v3) and a Mahony filter on the
    remotes, so it comes after the bridge and remotes are tested (step 1).
12. **Volleys** ([Stage 3: volleys](#stage-3-volleys)). Done (2026-11-14); tune the
    volley hit window and `NET_PLAYER_M` with real swings after step 9.
13. **Native console** ([Native console](#native-console-pico-2-w)). Written
    (2026-11-19): the game ported to C, VGA drawing, sound, the Pico 2 W build.
    Next: bring it up on the board.
14. **Racket tracking** ([Racket tracking](#racket-tracking-the-on-screen-racket-follows-the-remote-planned-rp2350-console)).
    Planned (2026-11-19), after step 13 runs on hardware.
## Open questions

- Are both players right-handed? The racket side (forehand = right) and the
  shot's direction (gyro X: + is the player's left) assume so. A left-handed
  player needs a per-player handedness setting that mirrors both.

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
