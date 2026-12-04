# Remote IMU dashboard

Plots one remote's low-passed accelerometer and gyro readings live, in the
style of the Lab 3 plots, for tuning the swing detector. The remote streams them
over its own USB serial port (`firmware/remote/remote.c`, "IMU dashboard"); this
page reads them with Web Serial. The game itself runs on the console (Pico 2 W,
VGA); see `../firmware`.

## Run it

Needs Node.js (LTS or newer) and Chrome or Edge on a desktop (Web Serial).

```
npm install
npm run dev          # http://localhost:5173
```

Plug a **remote** into the laptop, close any serial monitor on its port, click
**Connect** and pick it. The page can freeze on a swing, step through it, and
save it as CSV; see `../firmware/README.md`, "Watch the IMU during a swing".
`http://localhost:5173/?demo` runs it on synthetic data.

## Scripts

| Command | What it does |
|---|---|
| `npm run dev` | Dev server with hot reload |
| `npm test` | Vitest: the line format, the sample buffer, the aim reading |
| `npm run typecheck` | `tsc --noEmit` |
| `npm run build` | Type-check, then build to `dist/` |

## Layout

```
index.html          the page
src/imu/lines.ts    the remote's text stream: $I/$S/$C lines, line splitting
src/imu/link.ts     Web Serial to a remote: imu 1 / lpf N, reconnect on replug
src/imu/trace.ts    sample ring buffer (plus |a|), CSV export
src/imu/chart.ts    canvas strip chart (Lab 3 VGA look)
src/imu/aim.ts      how the console reads gyro X as a direction (mirrors firmware/game)
src/imu/main.ts     wiring: freeze on swing, readouts, demo mode
test/imu.test.ts
```
