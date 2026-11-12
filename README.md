# pico-tennis

ECE 5730 final project: two-player motion-controlled tennis.

- **Remotes** (Pico W + MPU6050 + serve button + haptic motor) detect swings
  and send them over WiFi.
- The **console** (Pico W) runs the access point the remotes join and forwards
  their packets over USB serial.
- A **web page** (Chrome or Edge, Web Serial) runs the game, renders it with
  Three.js, and sends haptic buzzes back.

```
remotes --WiFi/UDP--> console --USB serial (COBS + CRC)--> web page (game, Three.js)
        <--haptics---         <--HAPTIC / PING-----------
```

| Directory | What's there |
|---|---|
| [`firmware/`](firmware/README.md) | Pico W firmware: `tennis_console`, `tennis_remote_p1`, `tennis_remote_p2` |
| [`web/`](web/README.md) | The web app: Web Serial link, game simulation, Three.js scene |
| `tools/serial_dump.py` | Talks to the console over USB without the web app |
| [`docs/PLAN.md`](docs/PLAN.md) | Design, protocol spec, status, and the plan |

## Quick start

**Firmware** (VS Code with the Raspberry Pi Pico extension, SDK 2.3.0 under `~/.pico-sdk`):

1. Open this folder. CMake Tools configures `build/` for `PICO_BOARD=pico_w`.
2. Pick a target in the CMake status bar (`tennis_console`, `tennis_remote_p1`, or
   `tennis_remote_p2`) and press **F7** to build.
3. Put the board in BOOTSEL (double-tap reset) and run the **Run Project** task, which
   loads the image with picotool. With the Debug Probe, use **Flash** or debug with F5.

From a terminal:

```
cmake -B build -G Ninja && cmake --build build
picotool load -x build/firmware/tennis_console.uf2
```

Every board is a **Pico W (RP2040)**. A Pico 2 image copied onto a Pico W reports
100% and then sits in BOOTSEL, because the RP2040 ignores it.

**Web app** (Node via fnm):

```
cd web
npm install
npm run dev        # http://localhost:5173, then Connect -> "Pico Tennis Console"
npm test
```

Or run the **Web: dev server** and **Web: test** tasks.

**Without the web app:** `python3 tools/serial_dump.py /dev/cu.usbmodemXXXX --haptic-on-swing`
(needs `pip install pyserial`) prints every remote packet and pings the console.

## Conventions

- AI-generated code is labelled as the course requires: an "AI-GENERATED CODE
  LABELLING" block in each file's header, and `BEGIN/END AI-GENERATED CODE` banners
  around generated regions. Code copied from Hunter Adams', Bruce Land's, or
  pico-examples demos stays outside the banners, with its origin in the header.
- The USB protocol is defined twice: `firmware/common/web_proto.h` (C) and
  `web/src/protocol.ts` (TypeScript). Change both in one commit, and bump
  `WEB_PROTO_VERSION` / `PROTO_VERSION` when a layout changes. Shared test vectors
  are in `docs/PLAN.md` and `web/test/protocol.test.ts`.
- This project started in the `Hunter-Adams-RP2040-Demos` repo
  (`Labs/Final_Tennis`, branch `final-tennis`). That repo's history has the original
  VGA console, and its `final-tennis-rp2350-standalone` branch has a single-board
  Pico 2 test build. Neither is part of this repo.
