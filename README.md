# pico-tennis

ECE 5730 final project: two-player motion-controlled tennis.

- **Remotes** (Pico W + MPU6050 + serve button) detect swings and send them
  over Bluetooth LE.
- The **console** (Pico 2 W) connects to both remotes, plays the game, draws it
  on a split-screen VGA monitor, and plays sound through a DAC. It also sends a
  haptic buzz to the remote that hits the ball, but no vibration motor is fitted
  (the part we bought was wrong), so GP14 on the remotes drives nothing.

```
remotes (Pico W) --BLE notifications: swings, serve, poses--> console (Pico 2 W) --> VGA + speaker
                 <--------------- haptic buzz -----------
```

| Directory | What's there |
|---|---|
| [`firmware/`](firmware/README.md) | `tennis_console` (Pico 2 W), `tennis_remote_p1` / `tennis_remote_p2` (Pico W), the game in C (`game/`) and its laptop tests (`test/`) |
| [`web/`](web/README.md) | The IMU dashboard: plots a remote's accel and gyro over USB, for tuning the swing detector |
| `tools/` | `load.sh` (loads a target onto its board), `mount_cal.py` (measures how a board sits in its racket) |
| [`docs/PLAN.md`](docs/PLAN.md) | Design, status, and the plan |

## Quick start

**Firmware** (VS Code with the Raspberry Pi Pico extension, SDK 2.3.0 under `~/.pico-sdk`):

1. Open this folder. CMake Tools configures `build/` for `PICO_BOARD=pico_w` (the
   remotes). The console builds inside it, in `build/console-pico2w/`, for
   `pico2_w`.
2. Pick the target in the CMake status bar: `tennis_console`, `tennis_remote_p1` or
   `tennis_remote_p2`. Then, the same for all three:
   - **F7** builds it.
   - **Run Project** loads it over USB.
   - **Flash** loads it with the Debug Probe.
   - **F5** debugs it.

   `tools/load.sh` knows which chip each target is. A board already running our
   firmware is rebooted into BOOTSEL by picotool; otherwise hold BOOTSEL while
   plugging it in.

From a terminal:

```
cmake -B build -G Ninja && cmake --build build     # all three
tools/load.sh tennis_console        # or tennis_remote_p1 / _p2; add "swd" for the Debug Probe
firmware/test/run.sh                               # the game's tests, on the laptop
```

The remotes are **Pico W (RP2040)** and the console is a **Pico 2 W (RP2350)**.
An image for the wrong chip copies to 100% and then sits in BOOTSEL.

**IMU dashboard** (Node via fnm; Chrome or Edge), for tuning the remotes' swing
detector:

```
cd web
npm install
npm run dev        # http://localhost:5173, then Connect -> a remote plugged in by USB
```

Or run the **IMU dashboard (dev server)** task.


## Conventions

- AI-generated code is labelled as the course requires: an "AI-GENERATED CODE
  LABELLING" block in each file's header, and `BEGIN/END AI-GENERATED CODE` banners
  around generated regions. Code copied from Hunter Adams', Bruce Land's, or
  pico-examples demos stays outside the banners, with its origin in the header.
- The game (`firmware/game/`) is plain C with laptop tests: run
  `firmware/test/run.sh` after changing it. The game started as a TypeScript web
  app (Three.js, Web Serial through a USB-bridge console), removed on 2026-12-03
  when the console became a Pico 2 W; it's in git history before then.
- The remotes' packet (`firmware/common/tennis_net.h`) is shared by both boards:
  rebuild and reflash all three after changing it.
- This project started in the `Hunter-Adams-RP2040-Demos` repo
  (`Labs/Final_Tennis`, branch `final-tennis`). The console's `VGA/` driver and
  `sound.c` come from there. Its `final-tennis-rp2350-standalone` branch has
  Patrick's single-board Pico 2 test build.
