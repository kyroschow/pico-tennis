# Firmware

Three Pico W (RP2040) boards. The two handheld **remotes** (MPU6050 + serve
button + haptic motor) send swings over WiFi (UDP) to the **console**. The
console is a WiFi-to-USB bridge: it forwards every remote packet over USB serial
to the web page (`../web`) and relays the page's haptic commands back.

## Targets

| Target | Flash to | Source |
|---|---|---|
| `tennis_console` | the console Pico W, plugged into the laptop by USB | `console/` |
| `tennis_remote_p1` | player 1's remote (near side) | `remote/`, `PLAYER_ID=1` |
| `tennis_remote_p2` | player 2's remote (far side) | `remote/`, `PLAYER_ID=2` |

Build from the repo root: `cmake -B build -G Ninja && cmake --build build`. The
images are `build/firmware/<target>.uf2`. In VS Code, pick the target in the CMake
status bar, press **F7**, and run the **Run Project** task.

## Layout and where the code came from

```
common/   tennis_net.h          SSID/password, UDP port, the 16-byte remote packet
          web_proto.h           console <-> page messages (mirrored by web/src/protocol.ts)
          cobs.c/.h             COBS framing + CRC-16 for the USB link
          lwipopts*.h           lwIP options, from the WiFi/UDP demo
          pt_cornell_rp2040_v1_4.h  protothreads (Bruce Land)
console/  console.c             access point, UDP from remotes, USB link to the page
          tusb_config.h         TinyUSB: one CDC (USB serial) interface
          usb_descriptors.c     adapted from the SDK's stdio_usb descriptors
          dhcpserver/           pico-examples access_point (tag sdk-2.3.0), unchanged
remote/   remote.c              IMU, complementary filter, swing detection, UDP send
          mpu6050.c/.h          Sensors/MPU6050_IMU_Demo, ranges raised to 2000 deg/s, 16 g
          connect.h             WiFi/UDP join helper, retries and disables power save
```

Demo paths such as `Sensors/MPU6050_IMU_Demo` refer to Hunter Adams' RP2040
demos repo, where this project started. AI-generated code is marked with
`BEGIN/END AI-GENERATED CODE` banners, and each file's header says what is copied
and what is new.

## Pins

**Console:** the USB cable to the laptop is the only required connection. Debug
output is on UART0 TX GP0 (and RX GP1) at 115200 baud: connect GP0 to the Debug
Probe's UART RX, plus GND.

**Remote**

| Function | GPIO |
|---|---|
| MPU6050 SDA / SCL (I2C0) | 8 / 9 |
| MPU6050 VCC / GND | 3V3 (OUT) / GND |
| Serve button to GND (internal pull-up) | 15 |
| Haptic motor driver input | 14 |
| IMU ISR timing (scope) | 2 |
| UART0 TX / RX | 0 / 1 |

## How it fits together

- **Remotes → console (WiFi, UDP).** The console is the access point
  (`TENNIS_SSID`, address `TENNIS_AP_IP` in `CMakeLists.txt`) and runs a DHCP
  server. Remotes join as stations and send to their gateway. A remote sends a
  packet for each swing and each button press, plus a heartbeat every 500 ms.
- **Console → page (USB).** Each remote packet is forwarded as soon as it arrives,
  with the console's arrival time. Messages are COBS-framed binary structs with a
  version byte and a CRC (`common/web_proto.h`). The console sends only while a
  page has the port open, which it detects through DTR.
- **Page → console → remote.** `HAPTIC` commands are relayed to that remote as
  `PKT_HAPTIC`. `PING` is answered with `PONG`, which the page uses for the
  round-trip time.
- **Console threads.** Everything runs on core 0:
  - The lwIP background IRQ copies UDP packets into a ring.
  - `protothread_remote_rx` forwards them.
  - `protothread_page_link` runs `tud_task()` and handles the page's messages.

  TinyUSB isn't thread-safe, so all USB calls stay in these protothreads.
- **Remote.** Core 1 reads the IMU at 1 kHz (PWM-wrap interrupt, as in the IMU
  demo) and runs the filter and the swing detector. Between interrupts it serves
  the IMU dashboard (below). Core 0 runs WiFi. Swings cross between the cores
  through a `queue_t`. Core 1 starts before the WiFi join, so the IMU and the
  dashboard work with no console running.

## Watch the IMU during a swing

Plug a remote into the laptop, run the web app (`cd web && npm run dev`), and
open `http://localhost:5173/imu.html`. Click **Connect** and pick the remote's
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
  ←/→ to step through, **Save CSV** to keep it, and Space to resume. Yellow
  lines mark where the firmware's swing detector fired. The side panel names the
  gyro axis and sign with the largest rotation, to compare with `SWING_AXIS` and
  `SWING_SIGN`.
- **Wire format** (`remote.c`, "IMU dashboard"; `web/src/imu/lines.ts`):
  `$I,tick,ax,ay,az,gx,gy,gz` with accel in mg and gyro in 0.1 °/s, `$S` swing
  marks, and a `$C` settings line every second. Lines without a `$` are the
  remote's usual `printf` output, and the page shows them as a log. The data
  lines go to the USB driver only, since the UART at 115200 baud can't carry
  them.

`web/imu.html?demo` plays synthetic swings, for working on the page without a
remote.

## Test without the web page

```
python3 -m pip install pyserial
python3 tools/serial_dump.py /dev/cu.usbmodemXXXX --haptic-on-swing
```

Run this from the repo root. It prints every remote packet, the round-trip time
once a second, and the console's hello log. With `--haptic-on-swing`, each swing
buzzes the remote that made it. Close the web page and any serial monitor first.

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
   - `IMU NOT RESPONDING` means check SDA (GP8), SCL (GP9), 3V3, and GND.
     WiFi and heartbeats still work without the IMU.
3. **What does the console say?** Each change in the access point's station list
   is printed on the UART and sent to the page as a `LOG`. The page shows it as
   `console: N station(s) on PicoTennis <MACs>`.
   - **Station joined, but the page shows the player as `auto`:** the remote's
     packets aren't arriving or aren't forwarded. Check the page's message
     counter, or run `tools/serial_dump.py`.
   - **No station:** go back to step 2.

## First things to tune

- `remote.c`: `SWING_AXIS`/`SWING_SIGN` once the board is in the handle, and the
  `SWING_*_DPS` thresholds. Use the IMU dashboard (above) while swinging.
- `remote.c`: measure the IMU ISR on GPIO 2. The RP2040 has no FPU, so its
  floats run in software.
- `tennis_net.h`: the SSID and password, so you don't collide with other groups.

## Gotchas

- Only one program can hold the console's USB serial port: the page, the dump
  tool, or a serial monitor.
- The swing packet is sent when a swing *ends* (`detect_swing()`), which adds
  the swing's duration to input latency. See `docs/PLAN.md`, Caveats.
- With USB stdio disabled, picotool can't reboot the console into BOOTSEL by
  itself. Double-tap reset instead.
- A `.uf2` built for the wrong chip copies "100%" and then the board stays in
  BOOTSEL. Check that you're flashing from `build/` (`pico_w`).
