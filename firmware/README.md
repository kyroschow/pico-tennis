# Firmware

Two handheld **remotes** (Pico W, RP2040: MPU6050 + serve button) send swings over Bluetooth LE to the **console** (Pico 2 W, RP2350). The
console connects to both remotes, runs the game (`game/`), draws it on VGA,
and plays sound through a DAC. We planned a vibration motor in the remotes but
did not install it; the firmware's haptic output on GP14 drives nothing.

## Targets

| Target | Flash to | Source |
|---|---|---|
| `tennis_console` | the console **Pico 2 W** (VGA, DAC) | `console/`, `game/` |
| `tennis_remote_p1` | player 1's remote (near side) | `remote/`, `PLAYER_ID=1` |
| `tennis_remote_p2` | player 2's remote (far side) | `remote/`, `PLAYER_ID=2` |

Build from the repo root: `cmake -B build -G Ninja && cmake --build build`. That
builds all three. The images are `build/firmware/<target>.uf2/.elf`.

**One build, two boards.** The SDK sets the board per build directory.
- `build/` is `pico_w`, for the remotes.
- The console builds in a nested `pico2_w` build, `build/console-pico2w/`, started
  by the `tennis_console` target through `ExternalProject`. Its images are copied
  next to the remotes'.

In VS Code, every image ends up at `build/firmware/<target>.elf`, so all three
work the same way:
1. Pick the target in the CMake status bar.
2. Press **F7** to build it.
3. Run **Run Project** (USB) or **Flash** (Debug Probe), or press **F5** to debug.

`tools/load.sh <target> [usb|swd]` does the loading and knows each target's chip.
The build writes each target's OpenOCD chip file and register map next to its
image, for the debugger.

**Tests on the laptop:** `test/run.sh`.
- With no arguments it runs the game tests.
- `test/run.sh preview <dir>` writes console frames as images, drawn by the real
  `render.c` and VGA driver.
- `test/run.sh trace` checks the C game against the TypeScript one; see
  `docs/PLAN.md`, "Testing without the boards".

## Layout and where the code came from

```
common/   tennis_net.h          BLE names and connection settings, the 20-byte remote packet
          tennis.gatt           the remotes' GATT database (both sides build their handles from it)
          tennis_ble.h          the tennis service's attribute handles
          btstack_config.h      BTstack settings, after the course's GATT demos
          pt_cornell_rp2040_v1_4.h  protothreads (Bruce Land)
game/     physics, movement, sim, pose   the game in plain C (no SDK, so it also builds on the laptop)
console/  console.c             BLE central (connects to both remotes), game loop (core 1), haptics
          render.c              VGA drawing: camera, court, net, players, rackets, ball, HUD;
                                split screen, each player's view from behind them (SPLIT_VIEW)
          sound.c/.h            DDS sound effects, from the Lab 1 DDS + MCP4822 code
          VGA/                  VGA_Graphics driver (vga16_graphics_v3, RP2350 double-buffered), unchanged
test/     game_test.c, run.sh   laptop tests of game/; render_preview.c draws frames; host_vga/ stand-in SDK headers
cmake/    merge_compile_commands.cmake  one compile database for both builds, for the editor
remote/   remote.c              IMU, Mahony filter, swing detection, IMU power cycle, BLE peripheral (GATT server)
          mpu6050.c/.h          Sensors/MPU6050_IMU_Demo, ranges raised to 2000 deg/s, 16 g
```

Demo paths such as `Sensors/MPU6050_IMU_Demo` refer to Hunter Adams' RP2040
demos repo, where this project started. AI-generated code is marked with
`BEGIN/END AI-GENERATED CODE` banners, and each file's header says what is copied
and what is new.

## Pins

**Console (Pico 2 W)**

| Function | GPIO |
|---|---|
| VGA Hsync / Vsync | 16 / 17 |
| VGA Green lo (470 Ω) / Green hi (330 Ω) / Blue (330 Ω) / Red (330 Ω) | 18 / 19 / 20 / 21 |
| DAC (MCP4822) CS / SCK / SDI on SPI0 (GP4 is SPI0 RX, claimed but unused) | 5 / 6 / 7 |
| Sound ISR timing (scope) | 2 |
| Frame timing (scope): high while the game steps and draws a frame | 3 |
| UART0 TX / RX, 115200 baud (debug printout, also on USB) | 0 / 1 |

Once a second, the console prints:
- each remote's link (`up` with its connection interval, or `searching`,
  `connecting`), packets per second, sequence gaps and RSSI;
- frames per second, the slowest frame in µs, and `overruns` (frames over 16.7 ms).

**Remote**

| Function | GPIO |
|---|---|
| MPU6050 SDA / SCL (I2C0) | 8 / 9 |
| MPU6050 VCC / GND | 10 / GND (GP10 powers the IMU, so the serve button can power-cycle it) |
| Serve button to GND (internal pull-up) | 15 |
| Haptic output (nothing connected) | 14 |
| IMU ISR timing (scope) | 2 |
| UART0 TX / RX | 0 / 1 |

## How it fits together

- **Remotes → console (Bluetooth LE).** Each remote is a peripheral and GATT
  server (`common/tennis.gatt`) advertising as `PicoTennis P1` or `P2`. The
  console is the central: it scans, connects to each by name, and turns on
  notifications of the remote's TX characteristic. Every packet (swing, button,
  pose at 100 Hz, status once a second) is one 20-byte notification. The
  console buzzes a remote by writing a `PKT_HAPTIC` to its RX characteristic.
  - The BLE link layer acknowledges and resends every packet, so there are no
    resends or heartbeats in our code. A remote the console's radio hasn't
    heard for 1 s (`TENNIS_CONN_SUPERVISION`) is disconnected, and the console
    scans for it again.
  - The connection interval is 7.5 ms (`TENNIS_CONN_INTERVAL`), so a packet
    waits at most that long for its turn on the air.
- **Console, core 0.** BTstack runs in the CYW43 driver's background interrupt
  and copies notifications into a ring. `protothread_net` turns swings and
  button presses into a queue for core 1, and sends `PKT_HAPTIC` when core 1
  asks. The DAC sound ISR (timer alarm 0) also runs here.
- **Console, core 1.** Once per VGA frame (`protothread_frame`):
  1. Apply the queued input.
  2. Step the game (`game/sim.c`) by the time that passed, in fixed 1/60 s steps.
  3. Turn game events into sounds and haptic requests.
  4. Draw the frame (`render.c`).

  A player whose remote isn't connected is played by the auto-player.
- **Remote.** Core 1 reads the IMU at 1 kHz (PWM-wrap interrupt, as in the IMU
  demo) and runs the filter and the swing detector. Between interrupts it serves
  the IMU dashboard (below). Core 0 runs Bluetooth. Swings cross between the
  cores through a `queue_t`. The IMU and the dashboard work with no console
  connected.

## The racket follows the remote

Each remote works out its orientation (`remote/imu_filter.c`, a Mahony filter at
1 kHz) and sends it 100 times a second (`PKT_POSE`). The console draws that
player's racket pointing the same way (`console/racket_track.c`).

1. **The board's mount** is in `console/racket_mount.h`. Both remotes are set
   for the boards as mounted: +x along the handle toward the head, +z out of the
   face (that face is the front), +y across the face (the player's right with
   the racket upright, front face to the screen). If a board is remounted another way, run
   `python3 tools/mount_cal.py /dev/cu.usbmodemXXXX` with the remote plugged in
   and paste the line it prints there.
2. **Hold the remote still for a second** after it starts. That measures the
   gyro's offset, and a short buzz says tracking is ready. Until then, and
   whenever its poses stop, the racket plays the auto stroke.
3. **Align: point the racket's head at the screen and hold the serve button
   5 s**, still (within 45° of level). A short buzz at 5 s says let go; a long
   one after it says it aligned (the HUD and log say why if not). The MPU6050
   has no compass, so heading drifts: align again when aim feels off, and
   after the log says "IMU STOPPED RESPONDING". The hold also power-cycles the IMU (2 s in), which recovers one that
   has stopped answering (the only way to: a short press doesn't).

A short press of the serve button (let go within 1 s) serves; only the button
serves, not a swing.

The log lines to check:
- **Remote:** `IMU ISR max N us`, the filter's cost. It must stay well under
  1000 µs.
- **Console:**
  - packets/s per remote: about 101, which is 100 poses plus 1 status;
  - `racket P1 100% +5 deg`: how much of the racket follows the remote, and its
    heading (0 = toward the net).

## Watch the IMU during a swing

Plug a remote into the laptop, start the dashboard (`cd web && npm install && npm run dev`,
or the **IMU dashboard (dev server)** task), and open `http://localhost:5173` in
Chrome or Edge (Web Serial). Click **Connect** and pick the remote's
port. Close any serial monitor on that port first. The page asks the remote to
stream (`imu 1`), and the remote sends its low-passed accel and gyro readings at
500 Hz as text lines on its USB serial port. The page plots them like the Lab 3
VGA plots: gyro on top, accel below, x/y/z in white/red/green.

- **Low-pass.** It's Lab 3's `x += (raw - x) >> k`, run in the ISR on every
  1 kHz sample. Pick `k` on the page (`lpf k`). The default is 3 (time constant
  ~7.5 ms). Lab 3's accelerometer used 5 (~32 ms), which blurs a 100 ms swing.
  Use 0 to see the raw readings.
- **Catching a swing.** With **Freeze on swing** on, the plot stops shortly
  after any gyro axis passes the threshold, with the swing in view. Then use
  ←/→ to step through, **Save CSV** to keep it, and Space to resume.
- **What the swing detector sees.** The accel plot adds the total acceleration
  |a| in pink, with the detector's start and end thresholds (`ACCEL_START_G`,
  `ACCEL_END_G`). The gyro plot marks the game's aim deadband on gx (±100 °/s).
  Yellow lines mark where the detector fired. Each one is labelled with the peak
  |a|, the strength sent to the game, gx at the peak, and the direction the game
  will hit (left, straight or right). The side panel repeats this for the newest
  swing in view.
- **Wire format** (`remote.c`, "IMU dashboard"; `web/src/imu/lines.ts`):
  `$I,tick,ax,ay,az,gx,gy,gz` with accel in mg and gyro in 0.1 °/s,
  `$S,tick,strength,duration,peak_mg,gyro_x` swing marks, and a `$C` settings
  line every second. Lines without a `$` are the
  remote's usual `printf` output, and the page shows them as a log. The data
  lines go to the USB driver only, since the UART at 115200 baud can't carry
  them.

`http://localhost:5173/?demo` plays synthetic swings, for working on the page
without a remote.

## When the console doesn't see a remote

Work from the radio inward:

1. **Is the remote running?** Its onboard LED (on the radio chip):
   - **off for good:** firmware not running. It's in BOOTSEL, or it was flashed
     with an image for the wrong chip (a Pico 2 image "copies 100%" and then
     does nothing).
   - **blinking (2 Hz):** advertising, waiting for the console.
   - **solid on:** connected, and the console has subscribed to its packets.

   The console's LED is solid while both remotes are connected, and blinks
   while one or both are missing.
2. **What does the remote say?** Plug it into the laptop and open its USB serial
   port at 115200, for example with the VS Code Serial Monitor.
   - At start: `BLE: on, advertising as 'PicoTennis P1'`.
   - Then `BLE: CONNECTED to <console> ...: interval 7.50 ms` and
     `BLE: console turned notifications ON: sending`.
   - Once a second: `P1 BLE <connected, sending | advertising (no console)>,
     interval ..., sent N (refused, dropped), IMU <ready | NOT RESPONDING>`.
   - `IMU NOT RESPONDING` means check SDA (GP8), SCL (GP9), VCC (GP10) and GND;
     the `IMU check` line under it narrows it down. Bluetooth still works
     without the IMU. Pressing serve power-cycles the IMU and tries again.
3. **What does the console say?** Open its USB serial port. It logs every step
   of each link: `BLE: scanning for ...`, `found P1 at <addr> (-50 dBm);
   connecting`, `P1 CONNECTED ... interval 7.50 ms`, `P1 subscribed`, and
   `P1 DISCONNECTED after N ms, reason ... ; P1 -> auto`.
   - **Never `found`:** the console can't hear the remote advertising. Check
     the remote's LED and log, and that both run firmware from the same
     `tennis_net.h` (the names must match).
   - **`found` but never `CONNECTED`** (`didn't answer the connection request`):
     the remote may already be connected to something else, such as a phone app.

## Debug logs (temporary)

While the Bluetooth link is new, the console prints a line per packet received
to its **USB** port (not the UART), from `log_packet()` in `console.c`:

```
[  12345] RX P1 # 42 +  8 ms POSE (every 10) q +0.998 ... flags 0x03
[  12350] RX P1 # 43 + 10 ms STATUS up 5123 ms, reset: power-on/brownout, IMU ok 0x68, ISR max 790 us, remote dropped 0
[  12400] RX P1 # 44 +  7 ms SWING 1200 dps (3100 mg), gyro X -150, peak 140 ms ago
```

`#` is the remote's sequence number; `+N ms` is the time since the previous
packet from that remote. Only every 10th pose is printed (`POSE_LOG_EVERY`).
A `seq ... packets missing` line should never appear: BLE delivers every
packet. Set `LOG_PACKETS` to 0 in `console.c` to turn the per-packet lines off.

## Remotes dropping to auto

A player is `auto` (played by the game) whenever their remote isn't connected.
The console logs each disconnect with the Bluetooth reason:

| Log line | Cause |
|---|---|
| `reason 0x08 (supervision timeout: lost the remote)` | Nothing heard from it for 1 s: out of range, a body in the way, or the remote reset or lost power |
| `reason 0x13 (the remote hung up)` | The remote closed the link |
| `reason 0x3e (never established)` | The connection failed to start; the console scans again |
| `P1 status: up N ms, reset cause: power-on/brownout` right after reconnecting | The remote restarted; on battery, usually the LiPo's supply dipping |
| `console core 0 held up N ms` | The console itself stalled |

The remote's status (once a second) carries its reset cause, IMU state, IMU
ISR time and dropped packets, so this works for a remote on battery with no
USB cable.

## Emulator: the whole system on the laptop

```
firmware/test/run.sh emu build/emu/normal duration=20
open build/emu/normal/index.html
```

`test/emu.c` runs the real code: P1's racket follows a motion model (one swing
per ball, timed against the planned contact) through the remotes' mount into
IMU samples; the remote's filter and swing detector; a Bluetooth link model;
and the console's frame loop with the game, racket tracking and VGA drawing.
The page plays back the actual frames with time-aligned charts (turn rate,
face, |a|, racket-to-ball distance) and a table of every swing judgment. The
parameters (swing timing, speed, face, noise, drift, a stuck IMU, link
retries, the racket stream off) are listed at the top of `test/emu.c`, e.g.
`timing=-80,0,60 face=10 stuck_at=6 stuck_for=6 stuck_kind=1`.

Sweeps of the return's direction, forehands and backhands, on one page:

```
firmware/test/run.sh emu build/emu/sweep_timing duration=100 aim_alt=1 per_side=1 timing=-140,-100,-70,-40,-20,0,20,40,70,100 face=0
firmware/test/run.sh emu build/emu/sweep_face duration=100 aim_alt=1 per_side=1 timing=0 face=-40,-30,-20,-10,0,10,20,30,40
python3 tools/emu_sweep.py build/emu/sweeps.html build/emu/sweep_timing build/emu/sweep_face
```

Every angle from -18 to +18 degrees and the timing each needs (`tools/emu_angles.py`):
a fine timing sweep with `frames=0` (quick, trace only), then one run per stroke
with `aim_side=1` (forehands) or `aim_side=2` (backhands), `per_side=1` and the
inverted timings in target order; `frame_every=2` keeps long runs light.

To try game constants without changing the firmware, set `EMU_CFLAGS` (the
constant must be `#ifndef`-guarded in `game/game_const.h`, as `FACE_AIM_GAIN`,
`FACE_MAX_DEG` and `FACE_CURVE_K` are; this one is the old straight mapping):

```
EMU_CFLAGS="-DFACE_AIM_GAIN=0.5f -DFACE_MAX_DEG=40.0f -DFACE_CURVE_K=1.0f" firmware/test/run.sh emu build/emu/try ...
```

`tools/emu_compare.py` puts up to three such settings side by side (curves,
where the returns land, a rally with the same swings, and the numbers):
`python3 tools/emu_compare.py build/emu/compare.html "<label>|<map_dir>|<rally_dir>" ...`.

Each run's `trace.json` names its columns (the `*_COLS` lists in `emu.c`), and
the page tools read them by name through `tools/emu_common.py` (with the
shared colours). Traces from before the names were added need a fresh run.

The final report (`site/report/`, published to GitHub Pages from the `gh-pages`
branch) takes its charts and screens from these runs: `python3 tools/site_figures.py`.
Its schematics come from `python3 tools/schematics.py`, and its code appendix
(`site/report/listings.html`) from `python3 tools/report_listings.py`.

## First things to tune

Returns are judged from the racket stream (`game/game_const.h`, "The racket
stream"; `docs/PLAN.md`). In order:

0. **Accelerometer** (`remote/accel_cal.h`): run `tools/accel_cal.py` for each
   remote once (six still poses, each board axis up and down). P1 is done; P2
   isn't. An uncorrected MPU6050 can be ~0.15 g off on an axis.
1. **Mount** (`console/racket_mount.h`): set for both remotes as mounted (+x
   toward the head, +z out of the front face, +y across). Rerun
   `tools/mount_cal.py` only if a board is remounted. The face direction, and
   the alignment, are only as good as this. Then, before each game, align
   (head pointed at the screen, hold serve 5 s).
2. **`HIT_MIN_DPS`** (400): the turn rate that counts as swinging. Watch the
   log's `turning N deg/s` lines: well under a gentle real swing, well over
   waggling the racket while waiting.
3. **`RACKET_FAST_DPS`** (1500): about your hardest swings' turn rate, so power
   spans soft to hard. The gyro reads up to 2000 deg/s.
4. **`HIT_WINDOW_CENTER_MS`** (0): the average of the `ms from the planned
   contact` on swings that felt on time.
5. **`FACE_AIM_GAIN`** (0.24), **`FACE_MAX_DEG`** (75) and **`FACE_CURVE_K`**
   (0.35, an S-curve: flat near a square face): if returns go wide at random,
   or always to one side, lower `FACE_CURVE_K` (more forgiving near straight)
   or the gain (0 turns face aim off; then `RACKET_TIMING_ANGLE_DEG` alone
   steers, so raise it to ~15). Faster real swings narrow the timing for each
   angle; check the log's `face` at each hit.
6. **`HIT_WINDOW_MS`** (±150): narrower makes timing matter more.

For the swing packets (serving, and returns when the stream is down):

- `remote.c`: the swing detector's `ACCEL_START_G`, `ACCEL_END_G` and
  `ACCEL_FAST_G` (full power: set it to about your hardest swings' peak g,
  which the HUD shows after each swing). In the game (`game/game_const.h`):
  `AIM_DEADBAND_DPS` and `HIT_ANGLE_DEG` (the twist), `TIMING_ANGLE_DEG`
  (how much early/late steers), and `HIT_WINDOW_MS` / `HIT_WINDOW_CENTER_MS`
  (set the center to the average timing the HUD and log show). Check that a
  twist to the player's left reads positive gx once the board is in the
  handle. Use the IMU dashboard (above) while swinging.
- `remote.c`: measure the IMU ISR on GPIO 2. The RP2040 has no FPU, so its
  floats run in software.
- `tennis_net.h`: the advertised names (`TENNIS_BLE_NAME_*`), so you don't
  collide with another group running this code.

## Gotchas

- Only one program can hold a board's USB serial port: the IMU dashboard, a
  serial monitor, or `tools/mount_cal.py`.
- The swing packet is sent when a swing *ends* (`detect_swing()`), which adds
  the swing's duration to input latency. See `docs/PLAN.md`, Caveats.
- A `.uf2` built for the wrong chip copies "100%" and then the board stays in
  BOOTSEL. `tools/load.sh` (Run Project) picks the right image for each board.
