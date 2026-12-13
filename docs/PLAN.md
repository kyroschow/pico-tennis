# Final project: Pico W remotes and a Pico 2 W console with VGA

Decided 2026-11-19. The **console is a Pico 2 W (RP2350)** and the two
**remotes are Pico W (RP2040)**. The console runs the whole game natively. The
web app that ran the game in a browser was removed on 2026-12-03 (it's in git
history before then). **The link is Bluetooth LE** (2026-12-04, branch
`bluetooth-le`; one remote runs on hardware, 2026-12-05): see
[Bluetooth LE link](#bluetooth-le-link-planned-replaces-wifi). Older sections
below that mention WiFi, UDP or heartbeats describe the WiFi link it replaced.

- **Remotes (Pico W).** Detect swings with an MPU6050 (Patrick's |accel| detector,
  gyro X for the direction) and send them over WiFi (UDP), with the serve button and
  heartbeats. A hit buzzes the haptic motor. Unchanged by this switch.
- **Console (Pico 2 W).**
  - **Network:** runs the WiFi access point and DHCP, and receives the remotes'
    20-byte UDP packets.
  - **Game:** runs the game at 60 Hz in `firmware/game/` (plain C): movement,
    contact planning, volleys, and the racket stroke. It started as a line-for-line
    port of the web app's TypeScript game.
  - **Graphics:** draws it on **VGA** (640×480, 16 colours, Hunter Adams'
    double-buffered `vga16_graphics_v3`). The view, two-sphere players, racket and
    HUD follow the web app's Three.js scene.
  - **Sound and haptics:** plays DAC sound effects (Lab 1 DDS), and buzzes the
    hitter's remote.
- **IMU dashboard (`web/`).** The one browser tool left: it plots a remote's
  accel and gyro over the remote's own USB, for tuning the swing detector.

**Why the switch:** we now have a Pico 2 W for the console.
- **Memory:** its 520 KB of SRAM fits VGA double-buffered (2 × 153.6 KB), which the
  RP2040 couldn't, so the old "Why not VGA" reason is gone.
- **FPU:** its Cortex-M33 FPU runs the ported float game without changes (see
  [Native console](#native-console-pico-2-w)).
- **Course fit:** the embedded work is back on the boards: VGA, sound, the game and
  WiFi on the console, and the IMU on the remotes.

The [game design](#game-design) sections below were written while the game was
a web app. The C port follows them file for file.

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
- **Regression trace:** `run.sh trace` prints a seeded 30 s auto rally's events.
  Save one before changing the game and diff after.
  - When the game was ported (2026-11-19), the trace matched the TypeScript sim
    exactly: the same 36 hits, bounces and points, on the same frames, to 3
    decimals.
- **Pictures:** `run.sh preview <dir>` draws real console frames, using render.c and
  the unchanged VGA driver built against stand-in SDK headers (`test/host_vga/`).
  It writes them as images.

### Status (2026-11-19)

| Piece | State |
|---|---|
| Console (`tennis_console`, Pico 2 W) | Written and builds; the game and the drawing are checked on the laptop (above). **Not yet run on hardware.** Check first: VGA picture, `fps`/frame-time and `overruns` in the once-a-second log, sound, both remotes joining |
| Remotes (`tennis_remote_p1/p2`, Pico W) | Builds; Patrick's swing logic integrated. Holding the serve button 2 s power-cycles the IMU (VCC on GP10) |
| IMU dashboard (`web/`) | In use for tuning the remotes. The web game was removed on 2026-12-03 |

### Next

1. **Bring up the console:** check the VGA picture, sound, both remotes joining, and
   the frame time on GPIO 3. The frame time must stay under 16.7 ms, and
   `overruns` in the log must stay at 0.
2. **Tune with real swings:** `ACCEL_*_G` on the remotes; `AIM_DEADBAND_DPS`,
   `HIT_WINDOW_MS` (the console logs each swing's timing) and the movement constants in `firmware/game/game_const.h`.
3. **Racket tracking** ([Racket tracking](#racket-tracking-the-on-screen-racket-follows-the-remote-planned-rp2350-console)).
4. **Tennis scoring and alternating servers** (still a TODO in `sim.c`'s `point_to()`).

## Bluetooth LE link (planned, replaces WiFi)

Decided 2026-12-04: the remotes and the console talk over **Bluetooth LE**
instead of WiFi. **Implemented the same day** on branch `bluetooth-le`, as
designed below, with the attribute handles fixed at compile time (no
discovery). First hardware run 2026-12-05: the console and P1 connect at a
7.5 ms interval, with P1's poses arriving about 100 a second and no packets
refused or dropped. P2 hasn't run on it yet, so two connections at once (the
skipped phase 0 spike) are still untested. Core 1 on both boards calls
`flash_safe_execute_core_init()` first: BTstack writes its keys to flash, and
without it core 0 fails a Debug-build assert and dies. Temporary per-packet and connection logs are on
(`LOG_PACKETS` in `console.c`; see `firmware/README.md`, "Debug logs").

### Why

What went wrong with WiFi, and how BLE avoids each problem:

| WiFi problem we hit | With BLE |
|---|---|
| Interference: the default AP channel 3 lost packets; the lab's eduroam/RedRover APs sit on channels 1, 6 and 11 at −44 to −75 dBm | BLE hops across 37 data channels and drops bad ones (adaptive frequency hopping) |
| UDP has no delivery guarantee, so swings are sent 3 times and the console dedupes by `seq` | The link layer acknowledges and resends every packet, in order. A bad channel costs latency, not packets |
| A remote "joined, no IP" after the console reflashed (DHCP), and needed a reset | No IP layer: the console reconnects to the remote directly |
| Liveness needs a 100 ms heartbeat and a 2 s timeout | The link reports a disconnect itself (the supervision timeout) |
| Power: WiFi is the remote's biggest drain on battery | BLE uses much less |

Some of the WiFi problems could also have been fixed in software (auto-rejoin on
"no IP"). BLE removes the whole class of them.

### Course starting point

Hunter Adams' two BLE examples (Pico W, BTstack), linked from
[ece4760.github.io](https://ece4760.github.io/):
- **[GATT server](https://vanhunteradams.com/Pico/BLE/GATT_Server.html)**
  ([code](https://github.com/vha3/Hunter-Adams-RP2040-Demos/tree/master/Bluetooth/GATT_Server)):
  - the Pico W is a peripheral that advertises a custom service (16-bit UUID
    0xFF10);
  - characteristics with read, notify and write-without-response;
  - an attribute database from a `.gatt` file, compiled by
    `pico_btstack_make_gatt_header()`;
  - links `pico_btstack_ble`, `pico_btstack_cyw43` and `pico_cyw43_arch_none`;
  - protothreads for the rest of the program.
- **[GATT client](https://vanhunteradams.com/Pico/BLE/GATT_Client.html)**
  ([code](https://github.com/vha3/Hunter-Adams-RP2040-Demos/tree/master/Bluetooth/GATT_Client)):
  - the central: it scans for that UUID, connects and discovers the database;
  - it subscribes to notifications (`gatt_client_listen_for_characteristic_value_updates`);
  - it writes without response.

Both examples use **one connection** (`MAX_NR_HCI_CONNECTIONS 1`) and limit the
controller's ACL buffers (HCI flow control) so the CYW43's shared bus doesn't
overrun. Neither gives a connection interval or latency figures, and neither
runs WiFi.

### Design

```
 Remote P1 (Pico W)                          Console (Pico 2 W)
 GATT server, peripheral                     GATT client, central, 2 connections
 advertises "PicoTennis P1" + service  <---  scans, connects to P1 and P2 by name
 TX char (notify): tennis_pkt_t       ---->  rx ring -> protothread_net (unchanged)
 RX char (write w/o response)         <----  PKT_HAPTIC
 Remote P2: the same
```

- **Roles.**
  - Each remote is a **peripheral and GATT server**, as in the course's server
    example. It advertises its name ("PicoTennis P1" or "P2", set by
    `PLAYER_ID`) and the tennis service UUID.
  - The console is the **central and GATT client**, as in the client example, but
    with **two connections**.
- **One service, two characteristics** (`firmware/common/tennis.gatt`, custom
  128-bit UUIDs):
  - **TX** (`NOTIFY | READ | DYNAMIC`), remote → console. Each notification is one
    `tennis_pkt_t`: swings, button presses, poses and a 1 Hz status.
  - **RX** (`WRITE_WITHOUT_RESPONSE | DYNAMIC`), console → remote: `PKT_HAPTIC`.
- **The packet doesn't change.** BLE's default ATT MTU is 23 bytes, so a
  notification holds exactly 20 bytes of payload. That is `tennis_pkt_t`'s size,
  so `tennis_net.h` and the console's packet handling stay as they are.
  - Don't grow the packet past 20 bytes unless an MTU exchange is added.
- **What goes away:**
  - the access point, DHCP, lwIP and `connect.h`;
  - `EVENT_SENDS` resends and `seq` dedupe. Keep `seq` itself: a gap now means a
    bug, not loss;
  - the 100 ms heartbeat.

  A 1 Hz status notification keeps the diagnostics the heartbeat carried: reset
  cause, IMU state and RSSI (`gap_read_rssi`).
- **Connection parameters** (the console requests them after connecting):
  - interval **7.5 ms** (the BLE minimum), peripheral latency 0;
  - supervision timeout **1 s**: a remote that drops goes to the auto-player
    within 1 s, versus 2 s now;
  - fallback if two links at 7.5 ms aren't stable: 10–15 ms, with poses at 50 Hz.
- **Sending on the remote:** BTstack sends when it's ready, not on demand.
  - Queue the packet, call `att_server_request_can_send_now_event()`, and call
    `att_server_notify()` in the `ATT_EVENT_CAN_SEND_NOW` callback.
  - Swings and button presses go before poses. A pose waiting to be sent is
    replaced by a newer one.
- **Threads and cores:** BTstack runs in the CYW43 async context
  (`threadsafe_background`), on core 0 as lwIP does now.
  - Remote: core 1's IMU ISR doesn't change.
  - Console: the GATT notification callback fills the same rx ring that the UDP
    callback fills now. Haptic writes stay on core 0 through the haptic queue.
- **Init order** stays the same: `initVGA()` before `cyw43_arch_init()`. The BT
  controller sits behind the same CYW43 driver (PIO SPI and DMA).
- **Connecting:**
  - The console scans and connects to each name it's missing. It finds the TX and
    RX handles by UUID (about 100 ms) and enables notifications.
  - Both sides build from the same `.gatt` file, so the handles could also be
    fixed at compile time, skipping discovery.
  - On a disconnect it scans again. The HUD shows "P1 connecting…" until then.
- **Security:** no pairing or bonding, as in the course examples. The console
  only connects to our service UUID and names.

### Limitations

1. **Two connections at once is beyond the course examples.** Both use one
   connection. BTstack supports several (`MAX_NR_HCI_CONNECTIONS 2`,
   `MAX_NR_GATT_CLIENTS 2`), but whether the CYW43439 holds **two central
   links at a 7.5 ms interval**, alongside VGA DMA, is unverified. That's the
   first thing to test (phase 0 below).
2. **The connection interval sets the latency floor.** A packet waits for the
   next connection event: 0–7.5 ms, or more at a longer interval. Each resend
   after a bad channel costs another interval. A good WiFi link was 1–5 ms, so
   BLE is about as fast or a few ms slower. Burst loss becomes added latency
   instead of a dropped swing.
3. **20 bytes per notification.** That's enough for `tennis_pkt_t`. Anything
   bigger needs an MTU exchange or a second notification.
4. **Throughput is small but fine.** We need 2 remotes × ~101 packets/s × 20 B
   ≈ 4 KB/s. That's well within BLE (tens of KB/s per link), but the 100 Hz pose
   only fits in one notification per connection event at 7.5–10 ms.
5. **Reconnecting takes time:** scan, connect and discover take about 0.5–2 s
   *(est.)*. Discovery can be skipped with fixed handles (above).
6. **A remote takes one connection.** If a phone (nRF Connect, LightBlue)
   connects to a remote first, the console can't. That's useful for debugging,
   but close the phone app before playing.
7. **Still 2.4 GHz.** Frequency hopping avoids busy channels, but a crowded room
   and a body between the remote and the console still cost range and latency.
   Indoor range is about 10 m, enough for a demo.
8. **Memory.** BTstack adds flash and RAM *(est. 100–150 KB flash, 20–40 KB RAM
   with two connections)*.
   - Console: about 150 KB of RAM is free now (370 KB used, mostly the VGA
     buffers), and dropping lwIP frees some.
   - Remotes: they use 56 KB of 264 KB.
9. **More involved code than `udp_sendto`.** The packet-handler state machine,
   can-send-now sending, and scanning and reconnecting are more code than a
   socket. Diagnostics move from the WiFi status line to BTstack's HCI events
   and our own logs.
10. **WiFi and BLE together** share one radio by time slicing. The plan drops
    WiFi completely, so this only matters if WiFi is kept as a fallback in the
    same image (don't).
11. **Pico 2 W.** The course examples are for the Pico W. The SDK supports BTstack
    on the Pico 2 W (same CYW43439), but nobody here has run it yet.

### Order of work

0. **Spike, before touching the game:**
   - **Setup:** a console-side central and two Pico W peripherals, each notifying
     a 20-byte counter packet at 100 Hz, with VGA and the DDS sound running on
     the console.
   - **Pass:**
     - both links hold the 7.5 ms interval for 10 minutes;
     - no `seq` gaps, and under 1 s to reconnect after a remote resets;
     - the arrival interval's 99th percentile under 30 ms;
     - frame time and `overruns` unchanged.
   - **If it fails:** try 10–15 ms and 50 Hz poses, then reconsider (keep WiFi
     with auto-rejoin).
1. **Remote:**
   - `tennis.gatt`, advertising, and the TX/RX characteristics;
   - packets through can-send-now;
   - the status notification;
   - `connect.h` replaced by BLE connect/disconnect logs.

   Check with a phone app: notifications arrive at the pose rate.
2. **Console:**
   - the central: scan, connect to P1 and P2, discovery, notifications;
   - the rx ring fed from notifications;
   - haptics through RX writes;
   - the HUD and status line show the BLE state, per-remote RSSI and the
     packet rate.
3. **Clean-up:**
   - remove the AP, DHCP, lwIP, heartbeats, resends and `TENNIS_AP_CHANNEL`;
   - update the READMEs and this plan;
   - CMake: `pico_btstack_ble`, `pico_btstack_cyw43`, `pico_cyw43_arch_none` on
     both chips.
4. **On hardware:**
   - Play 10 minutes with both remotes and compare dropouts with the WiFi build.
   - Check the swing timing judged at the peak (`SWING_AGE_MS`) still lines up.
     Latency may change by a few ms.

## Repository layout

```
pico-tennis/
  CMakeLists.txt, pico_sdk_import.cmake   firmware CMake project (Pico SDK 2.3.0; build/ is pico_w,
                        the console builds nested in build/console-pico2w/ as pico2_w)
  firmware/common/      tennis_net.h (the UDP packet), quat.h, lwIP opts, protothreads
  firmware/game/        the game in plain C: physics, movement, sim, pose
  firmware/console/     tennis_console (Pico 2 W): access point, game loop, render.c (VGA),
                        racket_track.c, sound.c, VGA/
  firmware/remote/      tennis_remote_p1/p2 (Pico W): IMU, imu_filter.c, swing detection,
                        serve button, haptics
  firmware/test/        laptop tests (game, filter, racket tracking), frame previews
  web/                  the IMU dashboard (Vite + TypeScript, Web Serial)
  tools/                load.sh (load a target onto its board), mount_cal.py (racket mount)
  docs/PLAN.md          this file
  .vscode/              Pico extension + CMake Tools setup, run/flash/debug tasks
```

## Game design

These sections were written while the game ran in a browser (TypeScript and
Three.js, 2026-11-12 to 2026-12-03). The C port on the console follows them file
for file:

| Then (web app) | Now (firmware) |
|---|---|
| `src/game/constants.ts` | `game/game_const.h` |
| `src/game/physics.ts` | `game/physics.c` |
| `src/game/movement.ts` | `game/movement.c` |
| `src/game/sim.ts` | `game/sim.c` |
| `src/pose.ts` | `game/pose.c` |
| `src/scene/` (Three.js) | `console/render.c` (VGA) |
| `test/*.test.ts` (Vitest) | `test/game_test.c` |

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

**A swing is judged at its peak, not when it arrives** (2026-12-03). The
remote sends a swing when it ends, 50–250 ms after the peak |a|, and the
window is only about 180 ms long (about 100 ms after the contact point, for a
17 m/s ball). So swings timed right on screen often arrived after the window
had closed. Now:
- The packet carries the ms from the peak to the send (`SWING_AGE_MS`).
- The sim keeps `SIM_HISTORY` steps of snapshots and judges the swing against
  the snapshot at the peak.
- A hit is played from the ball's position at that moment and fast-forwarded
  to now.
- "Let it go by" waits `SWING_LATE_MS` (300 ms) after the ball leaves the
  window, so a late swing can still arrive.

**Swings sent at the peak, a time window, and a smoothed ball** (2026-12-05).
On hardware, late hits made the ball jump several metres: the fast-forward
above moves it in one frame, and the later the swing arrives, the further.
- The remote sends a swing as soon as its peak is over (|a| below
  `PEAK_OVER_FRAC`, 75%, of the highest so far), not when it ends: a few tens
  of ms after the peak instead of up to 200. `SWING_LATE_MS` is now 200 ms.
- The hit window is a time around the receiver's planned contact,
  `HIT_WINDOW_MS` (±150 ms) and `VOLLEY_HIT_WINDOW_MS` (±200 ms), instead of
  a distance. ±1.5 m was ±137 ms on average but only ±67 ms for the fastest
  balls (measured over 600 s of auto rallies), so fast balls were much harder.
- `sim_on_swing` returns, and `EV_SWING` carries, the result (`SWING_HIT`,
  `SWING_EARLY`, `SWING_LATE`, ...) and the peak's time from the planned
  contact. The console logs it and shows it on the HUD (bottom left), for
  tuning the window.
- The drawn ball (`sim_ball_drawn`) glides from where it was drawn onto the
  new path over `BALL_BLEND_MS` (150 ms, smoothstep), after a late hit and
  for the serve toss. The physics ball still jumps, so the game is unchanged.

**No jump, timing steers, real strength** (2026-12-08). The smoothed ball
above still snapped: a hit played from the ball's position at the peak
turns around up to 2–3 m from the player (the window is ±150 ms of a
~17 m/s ball), and the fast-forward adds (incoming + outgoing speed) × the
swing's delay, about 2 m for 60 ms, closed in 150 ms.
- **The return leaves from where the ball is drawn** when the swing arrives.
  Only the judging (hit, early, late, and how far into the window) goes back
  to the peak. The ball turns around a few tens of ms after the real peak,
  which can't be avoided without predicting swings. `BALL_BLEND_MS` is now
  only for the serve toss.
- **Timing steers the shot**, as in real tennis: early pulls a forehand
  cross-court (the hitter's left) and a backhand to their right, late pushes
  the other way: `TIMING_ANGLE_DEG` (15°) at the window's edge, in
  proportion inside it. The twist (gyro X past `AIM_DEADBAND_DPS`) still adds
  `HIT_ANGLE_DEG`; the landing stays within `MAX_AIM_X`.
- **`HIT_WINDOW_CENTER_MS`** (0) moves the window, for players whose swings
  peak consistently early or late of the contact.
- **A groundstroke may peak before the bounce**, inside the window. The bounce
  is a median 200 ms before the planned contact (10th percentile 167, minimum
  67, over 30 min of auto rallies), so the old rule shortened the early side
  of the window for only about 8% of shots, the fastest and flattest.
- **Swings can go out wide** (`MAX_SHOT_X`, doubles sideline + 1.5 m). Shots
  used to be clamped to `MAX_AIM_X`, inside the singles court, so no swing
  ever lost the point. The bounce check already gives the point away for a
  ball out past the singles sideline. Depth is still kept inside the
  baseline. `HIT_ANGLE_DEG` 30 → 10: 30° is ~10 m across, so with no clamp
  every twisted swing would land out. The auto-player still aims inside.
- **`ACCEL_FAST_G` 4 → 8 g**: at 4 g nearly every swing read full strength
  (1500 on the HUD). 8 g is a guess; the HUD now shows each swing's peak g
  to tune it.

**Returns judged from the racket stream** (2026-12-08). One swing packet,
with one gyro sample at the peak |a|, decided hit or miss, power and
direction; and the ball turned around wherever it was when the packet came,
often metres from the racket. Now a remote-controlled receiver's return is
judged from the remote's pose stream (`PKT_POSE`, 100 Hz: orientation and the
fastest turn rate since the last pose), which was already being sent for
the on-screen racket. No change to the remotes.
- **Console:** every pose goes to core 1 (`pose_queue`; before, only the
  latest each frame). Each becomes a racket sample (`racket_sample_t`): its
  time on the game's clock (the remote's clock plus the offset of the
  fastest delivery seen, creeping up 1 ms/s to follow drift), the turn rate,
  and where the strings face (`racket_track_face_deg`: degrees right of the
  net, whichever face is toward it; none if tilted over 60° from vertical).
- **Game (`racket_judge`):** once the samples reach past the planned contact,
  the hit is at the sample nearest it, within the window, turning at least
  `HIT_MIN_DPS`: the last one up to the contact, else the first after it.
  Power is the turn rate then (`RACKET_SLOW_DPS`..`RACKET_FAST_DPS`);
  direction is the face then (capped at `FACE_MAX_DEG`, × `FACE_AIM_GAIN` on
  an S-curve, `FACE_CURVE_K`)
  plus a little timing (`RACKET_TIMING_ANGLE_DEG`). A swing that's over
  before the contact hits from its tail, one that starts late from its
  start: weaker, and the face pulled or pushed, so timing matters on its
  own. No fast sample in the window: if one is just outside it, `EV_SWING`
  says early or late; then the ball goes by.
- The ball turns around about one delivery after the contact (~25 ms,
  ~0.4 m), where the stroke meets it.
- **Swing packets** still serve. In a rally they're ignored while the stream
  is live (a sample in the last `RACKET_LIVE_MS`), and judge as before when
  it isn't.
- **Racket assist (render.c):** within `ASSIST_HOLD_S` of the contact or a hit
  (fading over `ASSIST_FADE_S`), the drawn racket gives way to the stroke
  that meets the ball: fully after a hit, before it as much as the remote is
  swinging. A racket held still stays the remote's, so a ball let go passes it.
- HUD and log show the racket's turn rate, timing and face at each hit.

**Ball meets the racket; serve and align on the button** (2026-12-09).
- **The racket judge decides at the contact.** Waiting for a sample past the
  contact (samples arrive ~10–30 ms late, plus a step) let the ball fly on
  ~1.15 m before it turned around, so the stroke (at the contact) missed it.
  Now, at the contact, if the newest sample is within `RACKET_PREDICT_MS`:
  the last fast sample up to it hits; if that's the newest, its turn rate and
  face are carried on to the contact at their last rates of change. A swing
  that hasn't started waits for its samples, as before.
- **The stroke re-aims at the turnaround** (`sim_t.hit_ball`, render.c) on
  each hit, so a late hit is met where the ball actually turned around.
- Racket head to ball at the turnaround, with the assist (20 serves): 0.02 m
  for swings peaking 100 ms early to 20 ms late; 0.15 m at 50 ms late;
  0.89 m at 100 ms late (the ball is behind the player, out of reach).
- **Only the button serves** (a press let go within 1 s, on release); a
  swing doesn't.
- **Align: hold the button 5 s**, head pointed at the screen (`PKT_ALIGN`,
  `racket_track_align`): the long axis's heading becomes 0. Replaces "point
  at the screen and press serve", whose snap ran on every serve. Refused (HUD
  and log say why) unless the pose is live, still and within 45° of level.
  Buzzes: short at 5 s (let go), long when aligned. (First version, same day:
  racket upright, strings to the screen, either face. Two identical faces
  meant a heading error over 90° aligned the back face, 180° off: common on
  the first alignment after power-on, when the heading is arbitrary. The head
  and the handle can't be confused, so any error is corrected.)
- **The IMU power cycle moved into the hold** (2 s in). It ran on every
  press; the filter stands still while the IMU is out (0.4 s), so any turn
  then became heading error, which the per-serve snap used to hide. A press
  no longer power-cycles at all (2026-12-09): the hold covers an IMU that
  never answered too.

**First play test of the racket stream: it never turned on** (2026-12-09).
All 31 hits were judged from swing packets; `racket P1 0%` throughout. P1's
accelerometer read |a| = 1.175 g lying still (offset −0.15 g on z), so the
gyro bias, which needed |a| within 0.05 g of 1, was never measured, and the
console ignores poses without it. Also from the log: swing packets arrived a
median 41 ms after the peak (max 95), so returns turned around behind the
racket; hits averaged 20 ms early; peaks reached 12.8 g.
- The bias check now takes |a| within 0.25 g of 1: the gyro's 4 deg/s band
  says "still".
- Each remote's accelerometer is corrected per axis (`remote/accel_cal.h`,
  `a = (raw - offset) * scale`), measured with `tools/accel_cal.py` (six still
  poses, a Gauss-Newton fit of offset and scale). P1: offset (+0.061, −0.024,
  −0.155) g, scale (1.003, 1.004, 0.973); earlier still readings of
  0.878–1.175 g come out at 0.994–1.002 g.
- The mount was corrected: board +x along the handle toward the head, +z out
  of the face, +y across.
- P1's IMU dropped out three times while the racket was being turned over
  (identical readings, the ISR over 1 ms, no poses): a loose connection.
  The remote doesn't detect it: `mpu6050_read_raw` ignores I2C errors.

**A laptop emulator, and the heading leak removed** (2026-12-09).
`firmware/test/emu.c` (`run.sh emu <dir>`) runs the remote's filter and swing
detector (now `remote/swing_detect.c`), a BLE link model, and the console's
frame loop (the pose timing now `console/racket_stream.c`) with the game,
tracker and drawing, on a swing motion model; `tools/emu_view.py` makes a page
with the frames, charts and every judgment (`sim_t.judge`).
- **The heading leak corrupted the face.** While still, it turned the heading
  so the racket pointed at the screen. A racket resting at the player's side
  after a follow-through got "corrected" by up to 90°: mean face error 53°
  after alignment, 3.7° without the leak. Removed; the 5 s alignment sets
  the heading.
- With tracking right, the racket meets the ball within 2–6 cm on stream hits.
- A stuck IMU (garbage readings, poses starved) reproduces the "hit way after
  it passes" seen on P1: fake swing packets decided 185–200 ms after their
  peak, the ball 1.7–2.1 m past the contact, the racket 1.2–1.6 m from it.
- Direction is still very timing-sensitive: the face turns ~1°/ms, so 40 ms
  late at `FACE_AIM_GAIN` 0.5 lands out wide. (Since eased: the S-curve below.)

**Returns turn around at the racket** (2026-12-09). In the emulator
(`stream=0`, swing packets judging, as on P1 without a gyro bias), an early
swing's packet turned the ball up to 1.7 m in front of the player (100 ms
before the contact), a late one up to 2.1 m behind: the return left from
wherever the ball was when the packet arrived.
- **A hit decided before the ball reaches the planned contact waits for it**
  (`take_shot`, `sim_t.pending`): its strength and direction are kept, and
  it's played when the ball gets there. The hit sound and buzz come then.
  More swings at the same ball are ignored meanwhile.
- **A hit decided with the ball more than `REACH_PAST_M` (0.4 m) past the
  contact is late**, from swing packets or the racket stream: the ball goes by.
- Timing sweeps (−140 to +140 ms, 90 s each): every return now turns around
  0–34 ms after the contact, 0–0.25 m past it, the drawn racket within
  0.11 m. Swings peaking ~100 ms or more late are late. With swing packets,
  which arrive 30–40 ms after the peak, an on-time swing is usually already
  out of reach: the fallback needs ~30 ms early.

**A forgiving face mapping; strings drawn toward the shot** (2026-12-09).
- **Face term on an S-curve** (`FACE_AIM_GAIN` 0.24, `FACE_MAX_DEG` 75,
  `FACE_CURVE_K` 0.35, was 0.5 / 40 / straight): flat near a square face,
  steeper toward the sides. Compared in the emulator (`tools/emu_compare.py`,
  `build/emu/compare.html`) against the old mapping and a straight 0.24 / 75:
  timing per 2° of return near straight 3.6 → 8.0 → 14.6 ms; returns up to
  about ±16–18°; landing in for human-like timing (10 ms early ± 35 ms)
  72% → 88% → 94%; a 40-swing rally 23/34 → 35/41 → 44/48 in. The cost: the
  ball follows the real strings less (mean 17.6° → 24.2° apart), so players
  steer mostly by timing.
- **Strings toward the shot (render.c, `turn_to_shot`):** just after a hit,
  with the assist's hold and fade, the drawn racket turns about the middle
  of its strings (which stay on the ball) so they face the ball's flight, up
  to `STRINGS_TURN_MAX_DEG` (35). The ball now leaves along the drawn strings'
  normal (0° apart, was 7.2° mean, 26.5° max); the racket stays 4–5 cm from
  the ball. On a big turn the handle end leaves the body by a few pixels for
  a frame or two.

**Split screen** (2026-12-10). Each player sees the court from behind
themselves: player 1 on the left half, player 2 on the right (`render.c`,
`SPLIT_VIEW`; 0 restores the single full-width view from behind player 1).
Player 2's view turns the court 180° about its centre, then uses the same
camera. A half is portrait (320 × 480), so its camera is higher and steeper,
like a broadcast camera (10.8 m up, 46°, focal 330 px), to fit the singles
court from the near baseline to the far player. Lines are clipped to their
half; the score box sits across the divider, and each player's swing and link
are at the bottom of their half. Drawing two views costs about 1.6× one on the
laptop; check `frame max` and `overruns` in the console log on hardware.

The serve now alternates every point (there's no game scoring yet), so P2
gets to serve.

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
| `VOLLEY_HIT_WINDOW_MS` | ±200 ms | Hit window for a volley, around the planned contact (was `VOLLEY_HIT_ZONE_M`, 2.5 m) |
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
| Yaw (no magnetometer) | Console side: **holding serve 5 s with the head pointed at the screen sets heading to 0** (until 2026-12-09: "point at the screen and press serve") (the slow leak toward 0 while still was removed 2026-12-09: it corrupted the face). Swings use the full gyro yaw | Drift is slow and swings are short, so short-term gyro yaw is accurate |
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
  - (Superseded 2026-12-09: now hold serve 5 s, head pointed at the screen.) The HUD says "point at the screen and press serve to re-centre", as in Wii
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

## Caveats

1. **Latency.** A swing reaches the screen after:
   - the swing packet over WiFi, a few ms;
   - waiting for the next frame, 0–17 ms;
   - drawing into the back buffer and showing it, about 1–2 frames.

   Sound adds almost nothing, since the DAC ISR plays it at once.
2. **Swing packets are sent when a swing ends.** `detect_swing()` sends once |a|
   drops back under `ACCEL_END_G`, or after `SWING_MAX_MS` (200 ms). That adds the
   swing's duration to input latency, likely more than everything above combined.
   Consider sending at the peak instead.
3. **The serve button power-cycles the IMU** (Patrick's design), which blanks
   racket tracking for about 0.4 s at every serve. Making it conditional on the IMU
   not answering needs his agreement.
4. **Two board types.** The remotes (RP2040) and the console (RP2350) need
   different images. `tools/load.sh` picks the right one, but a `.uf2` dragged by
   hand onto the wrong chip copies "100%" and does nothing.

## Order of work

Done:
- **Remotes:** swing detection and gyro-X aim (Patrick's), haptics, the IMU
  power cycle, link diagnostics.
- **Game:** movement, volleys, the two-sphere players and the auto stroke.
  Written as a web app (2026-11-14), then ported to C for the console
  (2026-11-19).
- **Native console:** VGA drawing, DAC sound, the WiFi access point, run and
  tested on the Pico 2 W. The link moved to channel 11, with a 100 ms heartbeat
  and resent swings.
- **Racket tracking, stage 1:** written (2026-11-19), not yet tried on hardware.

Next:
0. **Bluetooth LE link** ([Bluetooth LE link](#bluetooth-le-link-planned-replaces-wifi)):
   the two-connection spike first, then the remotes, the console and clean-up.
1. **Racket tracking on hardware**
   ([Racket tracking](#racket-tracking-the-on-screen-racket-follows-the-remote-planned-rp2350-console)):
   - the remote's IMU ISR time;
   - the pose rate;
   - `tools/mount_cal.py` for each remote;
   - align (head pointed at the screen, hold serve 5 s; until 2026-12-09 "point at the screen and press serve"), then check the drawn racket.
2. **Tune with real swings:**
   - `ACCEL_*_G` on the remotes;
   - `AIM_DEADBAND_DPS`, `HIT_ZONE_M`, `VOLLEY_HIT_ZONE_M`, `NET_PLAYER_M` and the
     movement constants in `game/game_const.h`.
3. **Game features:** tennis scoring (15/30/40, deuce, games), service boxes, and
   alternating servers. `point_to()` in `sim.c` still counts raw points.
4. **Stage 2 contact assist** for the tracked racket, only if stage 1 looks
   disconnected in play.

## Open questions

- Are both players right-handed? The racket side (forehand = right) and the
  shot's direction (gyro X: + is the player's left) assume so. A left-handed
  player needs a per-player handedness setting that mirrors both.

- Should a player ever fail to reach the ball? The movement plan always finds a
  reachable contact point, as in Wii Tennis. Letting a very wide, hard shot be a
  clean winner would reward aim, but it takes control away from the person
  holding the remote.

- Will there be a VGA monitor and powered speakers at the demo?
- The repo is public on GitHub. Is that allowed by the course policy? GitHub
  Pages is off now, so the repo can be made private without losing anything.
