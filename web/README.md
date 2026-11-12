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

Without hardware, use the keyboard:

| | Forehand | Backhand | Serve |
|---|---|---|---|
| P1 (near) | F | D | Space |
| P2 (far) | J | K | Enter |

A player with no remote and no recent key presses is played by the placeholder
auto-player, so the page always shows a running rally.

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
src/input.ts            remote packets + keyboard fallback -> input queue; who's controlled
src/game/constants.ts   court, physics, hit-window and camera constants (from console.c)
src/game/sim.ts         fixed 60 Hz simulation: ball physics, hit window, serve, points
src/scene/              Three.js: renderer + VGA-matched camera, court, net, ball, players
src/hud.ts              score box, link status, RTT / message / fps stats
src/main.ts             wiring and the main loop (fixed-step sim, interpolated rendering)
test/                   protocol.test.ts, sim.test.ts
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
