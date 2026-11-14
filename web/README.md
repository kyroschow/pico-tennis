# Pico Tennis (web app)

The browser half of the ECE 5730 motion-controlled tennis project. The Pico W
**console** forwards swing packets from the two IMU **remotes** over USB serial;
this page reads them with Web Serial, runs the game, and draws it with Three.js.
The firmware is in `../firmware`, and the full plan is in `../docs/PLAN.md`.

Status: baseline. It has the serial link, the game logic (ported from the old
console firmware), and a Three.js view matching the old VGA picture. Sound and
the Wii-style visuals come next.

## Run it

Needs Node.js (LTS or newer) and Chrome or Edge on a desktop, since Web Serial
isn't available in Safari or Firefox.

```
npm install
npm run dev          # http://localhost:5173 (localhost counts as secure, so Web Serial works)
```

1. Flash `tennis_console` to the console Pico W and plug it into the laptop. Close
   any serial monitor that has its port open.
2. Click **Connect** and pick **Pico Tennis Console**. Next time the page
   reconnects by itself.
3. Turn on the remotes. Each player's HUD label changes from `auto` to `remote`
   once that remote's heartbeats arrive.

A player whose remote isn't connected is played by the placeholder auto-player.
The remotes are the only human control.

### IMU dashboard

`imu.html` (`http://localhost:5173/imu.html`) plots one remote's low-passed
accel and gyro readings in the style of the Lab 3 plots. Plug the **remote** (not
the console) into the laptop and click **Connect**. The page can freeze on a
swing, step through it, and save it as CSV; see `../firmware/README.md`, "Watch
the IMU during a swing". `imu.html?demo` runs it on synthetic data.

## Scripts

| Command | What it does |
|---|---|
| `npm run dev` | Dev server with hot reload |
| `npm test` | Vitest: protocol test vectors (shared with the firmware) and game-logic tests |
| `npm run typecheck` | `tsc --noEmit` |
| `npm run build` | Type-check, then build to `dist/` with base `/pico-tennis/` |
| `npm run preview` | Serve the production build locally |

## Layout

```
index.html              canvas, HUD panels, Connect / Forget / Fullscreen
src/protocol.ts         message layouts mirrored from web_proto.h / tennis_net.h, COBS, CRC-16
src/serial.ts           Web Serial: choose/reconnect/forget, read loop, writes, PING every second
src/input.ts            remote packets -> input queue; which players have a remote
src/game/constants.ts   court, physics, hit-window and camera constants (from console.c)
src/game/sim.ts         fixed 60 Hz simulation: ball flight, hit window, serve, points, player movement
src/game/physics.ts     one step of ball flight (gravity, net, bounce), shared with the prediction
src/game/movement.ts    shot depth and angle, path prediction, where the receiver meets the ball, running
src/scene/              Three.js: renderer + VGA-matched camera (follows the near player back), court, net, ball
src/scene/player.ts     two-sphere player (body + head) and their racket
src/scene/racket.ts     racket: handle rectangle + oval head
src/pose.ts             racket pose (pure math): a spoke out from the body, the stroke keyed to contact
src/hud.ts              score box, link status, RTT / message / fps stats
src/main.ts             wiring and the main loop (fixed-step sim, interpolated rendering)
imu.html                IMU dashboard page (a remote over USB, not the console)
src/imu/lines.ts        the remote's text stream: $I/$S/$C lines, line splitting
src/imu/link.ts         Web Serial to a remote: imu 1 / lpf N, reconnect on replug
src/imu/trace.ts        sample ring buffer, CSV export
src/imu/chart.ts        canvas strip chart (Lab 3 VGA look)
src/imu/main.ts         dashboard wiring: freeze on swing, readouts, demo mode
test/                   protocol.test.ts, sim.test.ts, movement.test.ts, pose.test.ts, imu.test.ts
```

Dependencies point one way: `serial` → `protocol`, `input` → `game` → `scene`.
`protocol.ts` and `game/` have no DOM code, so they run under Vitest in Node.

## Protocol

USB messages are COBS-framed envelopes,
`[version][type][payload][CRC-16]` + `0x00`. Types:

- console → page: `REMOTE_PKT` (a forwarded remote packet), `PONG`, and `LOG`
- page → console: `PING` and `HAPTIC`

The page sends `HAPTIC` (60 ms) to a remote when that player hits the ball.
`src/protocol.ts` must change together with `../firmware/common/web_proto.h`. Bump `PROTO_VERSION` on any layout change; the page refuses to play with
firmware that speaks another version.

## Deploy to GitHub Pages

`../.github/workflows/deploy.yml` tests, builds, and publishes `web/` on every push
to `main` that touches it. One-time setup: Settings → Pages → Source: **GitHub
Actions**. The repository must be named `pico-tennis` to match the `base` in
`vite.config.ts`; if you rename it, change both. On a free account, Pages only
publishes from public repositories.
