# pico-tennis

ECE 5730 final project: two-player motion-controlled tennis.

- **Remotes** (Pico W + MPU6050 + serve button + haptic motor) detect swings
  and send them over WiFi.
- The **console** (Pico 2 W) runs the access point the remotes join, plays the
  game, draws it on a VGA monitor, plays sound through a DAC, and buzzes the
  remote that hits the ball.

```
remotes (Pico W) --WiFi/UDP: swings, serve, heartbeats--> console (Pico 2 W) --> VGA + speaker
                 <--------------- haptic buzz -----------
```

| Directory | What's there |
|---|---|
| [`firmware/`](firmware/README.md) | `tennis_console` (Pico 2 W), `tennis_remote_p1` / `tennis_remote_p2` (Pico W), the game in C (`game/`) and its laptop tests (`test/`) |
| [`web/`](web/README.md) | The web version of the game (on hold), and the IMU dashboard (`imu.html`) for tuning the remotes |
| `tools/` | `serial_dump.py` (the old USB-bridge console), `sim_trace.ts` (checks the C game against the TypeScript one) |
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

**Web app** (on hold; Node via fnm). The IMU dashboard, `imu.html`, is still
how the remotes' swing detector gets tuned:

```
cd web
npm install
npm run dev        # http://localhost:5173, then Connect -> "Pico Tennis Console"
npm test
```

Or run the **Web: dev server** and **Web: test** tasks.


## Conventions

- AI-generated code is labelled as the course requires: an "AI-GENERATED CODE
  LABELLING" block in each file's header, and `BEGIN/END AI-GENERATED CODE` banners
  around generated regions. Code copied from Hunter Adams', Bruce Land's, or
  pico-examples demos stays outside the banners, with its origin in the header.
- The game is defined twice: `web/src/game/` (TypeScript) and `firmware/game/`
  (its C port, which the console runs). Change both together, and rerun
  `firmware/test/run.sh trace` against `tools/sim_trace.ts` (see `docs/PLAN.md`,
  "Testing without the boards").
- The USB protocol (for the web version) is defined twice: `firmware/common/web_proto.h` (C) and
  `web/src/protocol.ts` (TypeScript). Change both in one commit, and bump
  `WEB_PROTO_VERSION` / `PROTO_VERSION` when a layout changes. Shared test vectors
  are in `docs/PLAN.md` and `web/test/protocol.test.ts`.
- This project started in the `Hunter-Adams-RP2040-Demos` repo
  (`Labs/Final_Tennis`, branch `final-tennis`). The console's `VGA/` driver and
  `sound.c` come from there. Its `final-tennis-rp2350-standalone` branch has
  Patrick's single-board Pico 2 test build.
