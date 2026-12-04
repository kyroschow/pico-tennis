# Firmware

Two handheld **remotes** (Pico W, RP2040: MPU6050 + serve button + haptic motor)
send swings over WiFi (UDP) to the **console** (Pico 2 W, RP2350). The console
is the access point, runs the game (`game/`),
draws it on VGA, plays sound through a DAC, and buzzes the hitter's remote.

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
common/   tennis_net.h          SSID/password, UDP port, the 20-byte remote packet
          lwipopts*.h           lwIP options, from the WiFi/UDP demo
          pt_cornell_rp2040_v1_4.h  protothreads (Bruce Land)
game/     physics, movement, sim, pose   the game in plain C (no SDK, so it also builds on the laptop)
console/  console.c             access point, UDP from remotes, game loop (core 1), haptics
          render.c              VGA drawing: camera, court, net, players, rackets, ball, HUD
          sound.c/.h            DDS sound effects, from the Lab 1 DDS + MCP4822 code
          VGA/                  VGA_Graphics driver (vga16_graphics_v3, RP2350 double-buffered), unchanged
          dhcpserver/           pico-examples access_point (tag sdk-2.3.0), unchanged
test/     game_test.c, run.sh   laptop tests of game/; render_preview.c draws frames; host_vga/ stand-in SDK headers
cmake/    merge_compile_commands.cmake  one compile database for both builds, for the editor
remote/   remote.c              IMU, complementary filter, swing detection, IMU power cycle, UDP send
          mpu6050.c/.h          Sensors/MPU6050_IMU_Demo, ranges raised to 2000 deg/s, 16 g
          connect.h             WiFi/UDP join helper, retries and disables power save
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
- the stations on the access point;
- each player's input (remote or auto);
- packet sequence gaps and drops;
- frames per second, the slowest frame in µs, and `overruns` (frames over 16.7 ms).

**Remote**

| Function | GPIO |
|---|---|
| MPU6050 SDA / SCL (I2C0) | 8 / 9 |
| MPU6050 VCC / GND | 10 / GND (GP10 powers the IMU, so the serve button can power-cycle it) |
| Serve button to GND (internal pull-up) | 15 |
| Haptic motor driver input | 14 |
| IMU ISR timing (scope) | 2 |
| UART0 TX / RX | 0 / 1 |

## How it fits together

- **Remotes → console (WiFi, UDP).** The console is the access point
  (`TENNIS_SSID`, address `TENNIS_AP_IP` in `CMakeLists.txt`) and runs a DHCP
  server. Remotes join as stations and send to their gateway. A remote sends a
  packet for each swing and each button press, plus a heartbeat every 500 ms.
- **Console, core 0.** WiFi and lwIP (the background IRQ copies UDP packets into
  a ring). `protothread_net` turns swings and button presses into a queue for core
  1, and sends `PKT_HAPTIC` when core 1 asks. The DAC sound ISR (timer alarm 0)
  also runs here.
- **Console, core 1.** Once per VGA frame (`protothread_frame`):
  1. Apply the queued input.
  2. Step the game (`game/sim.c`) by the time that passed, in fixed 1/60 s steps.
  3. Turn game events into sounds and haptic requests.
  4. Draw the frame (`render.c`).

  A player whose remote hasn't been heard from for `REMOTE_TIMEOUT_MS` (2 s) is
  played by the auto-player.
- **Remote.** Core 1 reads the IMU at 1 kHz (PWM-wrap interrupt, as in the IMU
  demo) and runs the filter and the swing detector. Between interrupts it serves
  the IMU dashboard (below). Core 0 runs WiFi. Swings cross between the cores
  through a `queue_t`. Core 1 starts before the WiFi join, so the IMU and the
  dashboard work with no console running.

## The racket follows the remote

Each remote works out its orientation (`remote/imu_filter.c`, a Mahony filter at
1 kHz) and sends it 100 times a second (`PKT_POSE`). The console draws that
player's racket pointing the same way (`console/racket_track.c`).

1. **Mount the board.** Run `python3 tools/mount_cal.py /dev/cu.usbmodemXXXX` with
   the remote plugged in, and paste the line it prints into
   `console/racket_mount.h`. The default assumes the board's y runs along the
   handle toward the head and its z points out of the front face. Redo it if the
   board moves.
2. **Hold the remote still for a second** after it starts. That measures the
   gyro's offset, and a short buzz says tracking is ready. Until then, and
   whenever its poses stop, the racket plays the auto stroke.
3. **Point at the screen and press serve** to re-centre the heading. The MPU6050
   has no compass, so heading drifts. It also re-centres slowly by itself while
   the remote is held still.

The log lines to check:
- **Remote:** `IMU ISR max N us`, the filter's cost. It must stay well under
  1000 µs.
- **Console:**
  - packets/s per remote: about 110, which is 100 poses plus 10 heartbeats;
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

Work from the WiFi link inward:

1. **Is the remote running?** Its onboard LED is driven by the WiFi chip:
   - **off for good:** firmware not running. It's in BOOTSEL, or it was flashed
     with an image for the wrong chip (a Pico 2 image "copies 100%" and then
     does nothing).
   - **on for up to 10 s, then off for 1 s, repeating:** trying to join
     `PicoTennis` and failing.
   - **solid on:** joined.
2. **What does the remote say?** Plug it into the laptop and open its USB serial
   port at 115200, for example with the VS Code Serial Monitor. Once a second it
   prints `P1 WiFi <up | network not found | bad password | ...>, IP ..., IMU <ready | NOT RESPONDING>`.
   - `network not found` means the console's access point isn't up or the SSIDs
     differ. Both boards must be built from the same `tennis_net.h`.
   - `bad password` means the passwords differ.
   - `IMU NOT RESPONDING` means check SDA (GP8), SCL (GP9), VCC (GP10), and GND.
     WiFi and heartbeats still work without the IMU. Pressing the serve button
     power-cycles the IMU and tries again (`IMU power-cycled: ready`).
3. **What does the console say?** Open its USB serial port. Each change in the
   access point's station list is logged as `AP stations: N <MACs>`, and every
   dropout to `auto` is logged with its cause (see "Remotes dropping to auto").
   - **Station joined, but the player shows as `auto`:** the remote's packets
     aren't arriving. The console's log says whether they're lost on the air,
     the remote isn't sending, or it rebooted.
   - **No station:** go back to step 2.

## Remotes dropping to auto

A player is `auto` (played by the game) whenever the console has heard nothing
from their remote for `REMOTE_TIMEOUT_MS` (2 s). The station count only says a
device joined the access point; it stays listed even when that remote can't
send, so it can say "1 station" while a player is `auto`.

The console logs each dropout (`P1 -> auto: nothing for 2000 ms`). When the
remote is heard again, one line says why:

| Log line | Cause |
|---|---|
| `P1 REBOOTED … reset cause: power-on/brownout` | The remote restarted; on battery, usually the supply dipping (haptic motor) |
| `P1 silent N ms: K packets lost on the air (RSSI …)` | Radio loss: try another `TENNIS_AP_CHANNEL`, or move closer |
| `P1 silent N ms with no packets missing` + `P1 says its heartbeat was N ms late` | The remote stopped sending (its core 0 was held up) |
| `P1 says K of its sends failed` | The remote's WiFi dropped or it lost its IP address |
| `console core 0 held up N ms` | The console itself stalled |

The remote reports its RSSI, reset cause, heartbeat spacing and failed sends
in every heartbeat, so this works for a remote on battery with no USB cable.

## First things to tune

- `remote.c`: the swing detector's `ACCEL_START_G`, `ACCEL_END_G` and
  `ACCEL_FAST_G` (full power), from Patrick's tests. In the game,
  `AIM_DEADBAND_DPS` and `HIT_ANGLE_DEG` (`game/game_const.h`). Check that
  a twist to the player's left reads positive gx once the board is in the
  handle. Use the IMU dashboard (above) while swinging.
- `remote.c`: measure the IMU ISR on GPIO 2. The RP2040 has no FPU, so its
  floats run in software.
- `tennis_net.h`: the SSID and password, so you don't collide with other groups.

## Gotchas

- Only one program can hold a board's USB serial port: the IMU dashboard, a
  serial monitor, or `tools/mount_cal.py`.
- The swing packet is sent when a swing *ends* (`detect_swing()`), which adds
  the swing's duration to input latency. See `docs/PLAN.md`, Caveats.
- A `.uf2` built for the wrong chip copies "100%" and then the board stays in
  BOOTSEL. `tools/load.sh` (Run Project) picks the right image for each board.
