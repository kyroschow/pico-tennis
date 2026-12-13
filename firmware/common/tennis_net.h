/**
 * ECE 5730 Final Project: motion-controlled tennis on two Pico W remotes and
 * a Pico 2 W console.
 *
 * Shared by the console and both remotes: the Bluetooth LE link (names,
 * connection settings) and the packet format sent over it.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-10-31 while setting up the project skeleton. On 2026-11-19 Claude Code
grew the packet to 20 bytes (aim_dps, peak_mg) for the accelerometer swing
detector, and added the AP channel, the faster heartbeat, event resends and
the heartbeat's diagnostic fields, and PKT_POSE. On 2026-12-04 Claude Code
moved the link from WiFi/UDP to Bluetooth LE (the heartbeat became a 1 Hz
status, resends went away).
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef TENNIS_NET_H
#define TENNIS_NET_H

#include <stdint.h>

// ---- Bluetooth LE link ----
// Each remote is a peripheral and GATT server (common/tennis.gatt) that
// advertises as TENNIS_BLE_NAME_P1 or _P2; the console is a central that
// connects to both by name. Change the prefix before demo day if another
// group runs this code nearby.
#define TENNIS_BLE_NAME_PREFIX "PicoTennis P"
#define TENNIS_BLE_NAME_P1     "PicoTennis P1"
#define TENNIS_BLE_NAME_P2     "PicoTennis P2"

// Connection settings the console asks for. Units: interval 1.25 ms,
// supervision timeout 10 ms.
#define TENNIS_CONN_INTERVAL     6    // 7.5 ms, the BLE minimum
#define TENNIS_CONN_LATENCY      0    // the remote answers every connection event
#define TENNIS_CONN_SUPERVISION  100  // 1 s without hearing the remote = disconnected
// A remote advertises this often while it isn't connected (units 0.625 ms):
// 48 = 30 ms, so the console finds it quickly after a drop
#define TENNIS_ADV_INTERVAL      48

// Every packet starts with this byte so stray traffic on the port is ignored
#define TENNIS_MAGIC 0x7E

enum tennis_pkt_type {
    // remote -> console
    PKT_STATUS    = 1, // once a second: the remote's diagnostics (layout below)
    PKT_SWING     = 2, // a swing was detected; see the swing fields below
    PKT_BUTTON    = 3, // serve button pressed and let go within SERVE_PRESS_MAX_MS: serve
    PKT_ALIGN     = 5, // serve button held ALIGN_PRESS_MS: the racket's head is
                       // pointed at the screen (console: racket_track_align)
    PKT_POSE      = 4, // the remote's orientation, POSE_HZ times a second (layout below)
    // console -> remote
    PKT_HAPTIC    = 10 // buzz the motor for duration_ms
};

// The serve button (remote.c): a press let go within SERVE_PRESS_MAX_MS
// serves (PKT_BUTTON, on release); one held ALIGN_PRESS_MS aligns (PKT_ALIGN,
// sent at that moment, with a short buzz to say "let go"). A hold in between
// does nothing.
#define SERVE_PRESS_MAX_MS 1000
#define ALIGN_PRESS_MS     5000

// A remote sends its status this often. Whether it's connected is the BLE
// link's business: it's disconnected TENNIS_CONN_SUPERVISION after the last
// packet the console's controller heard from it, and that player goes to the
// auto-player.
#define STATUS_MS 1000

// No resends: the BLE link layer acknowledges every packet and sends it again
// until it gets through (or the link times out), in order. seq still counts
// up per packet, so a gap at the console is a bug, not radio loss.

// Fixed 20-byte packet. Both ends are the same little-endian Cortex-M0+ built
// by the same compiler, so the struct is sent as raw bytes. Every field sits at
// its natural alignment, so packing adds no unaligned accesses.
// It's also exactly what one BLE notification carries with the default ATT MTU
// (23 - 3 bytes), so don't grow it.
typedef struct __attribute__((packed)) {
    uint8_t  magic;        // TENNIS_MAGIC
    uint8_t  type;         // enum tennis_pkt_type
    uint8_t  player;       // 1 or 2
    uint8_t  seq;          // increments per packet, to spot drops
    uint32_t remote_ms;    // sender's clock (ms since boot) when the event happened
    int16_t  peak_dps;     // SWING: strength, the peak |accel| mapped onto 300..1500 deg/s
                           // (swing_detect.c), the scale the game expects
    uint16_t duration_ms;  // SWING: time from the start threshold until it was sent (the peak is over). HAPTIC: buzz length
    int16_t  pitch_cdeg;   // per type: SWING_AGE_MS for a SWING; the POSE quaternion (below)
    int16_t  roll_cdeg;
    int16_t  aim_dps;      // SWING: gyro X at the peak |accel|, deg/s; + = left, - = right
    uint16_t peak_mg;      // SWING: peak |accel|, milli-g
} tennis_pkt_t;

_Static_assert(sizeof(tennis_pkt_t) == 20, "tennis_pkt_t must stay 20 bytes");

// A STATUS doesn't use the swing fields, so it carries the remote's
// diagnostics in them, for the console's log (a remote on battery has no
// serial port to read):
//   duration_ms why the remote last started: TENNIS_RESET_* bits
//   aim_dps     the MPU6050's WHO_AM_I, or -1 if it isn't answering
//   peak_dps    longest IMU interrupt in the last second, us (budget 1000)
//   peak_mg     packets the remote dropped because its send queue was full (wraps)
#define STATUS_RESET(pkt)      ((pkt)->duration_ms)
#define STATUS_WHO_AM_I(pkt)   ((pkt)->aim_dps)
#define STATUS_ISR_US(pkt)     ((pkt)->peak_dps)
#define STATUS_TX_DROPPED(pkt) ((pkt)->peak_mg)

// A SWING carries in pitch_cdeg, instead of the pitch, the ms from the
// swing's peak |accel| (remote_ms) to the packet being handed to the radio.
// The console subtracts it from the arrival time to judge the swing against
// where the ball was at the peak (sim_on_swing). The swing is sent once the
// peak is over, usually a few tens of ms after it (at most SWING_MAX_MS).
#define SWING_AGE_MS(pkt)   ((pkt)->pitch_cdeg)

#define TENNIS_RESET_POWER    0x01  // power-on, or a brownout (the supply dipped)
#define TENNIS_RESET_RUN      0x02  // the RUN pin / reset button
#define TENNIS_RESET_DEBUG    0x04  // debugger or picotool reset
#define TENNIS_RESET_WATCHDOG 0x08  // watchdog (also how picotool -x starts a new image)
#define TENNIS_RESET_BROWNOUT 0x10  // brownout detector (RP2350 only; RP2040 reports it as POWER)

// A POSE carries the remote's orientation from its Mahony filter
// (remote/imu_filter.c) in the same 20 bytes:
//   remote_ms   the remote's clock at the IMU sample the pose is from
//   peak_dps    qw  \
//   duration_ms qx   | unit quaternion, board -> world (z up, heading
//   pitch_cdeg  qy   | arbitrary), each times 16384 (Q14)
//   roll_cdeg   qz  /
//   aim_dps     largest |gyro| since the previous pose, deg/s (the console
//               judges a return from these: game/sim.c, racket_judge)
//   peak_mg     POSE_* flags (below)
// POSE flags
#define POSE_BIAS_VALID   0x01  // the gyro bias has been measured (a still second)
#define POSE_STILL        0x02  // |gyro| under 20 deg/s for the last 0.5 s
#define POSE_SWING_ACTIVE 0x04  // the swing detector is inside a swing
#define POSE_GYRO_CLIPPED 0x08  // a gyro axis hit full scale since the last pose
#define POSE_ACCEL_GATED  0x10  // most samples since the last pose had no gravity correction
#define POSE_IMU_DOWN     0x20  // the IMU isn't being read (power cycle, not answering)
#define POSE_HZ          100
#define POSE_TIMEOUT_MS  250   // the console falls back to the auto stroke after this long without one
#define POSE_Q14         16384.0f

static inline void pose_pack(tennis_pkt_t *pkt, float qw, float qx, float qy, float qz,
                             float max_gyro_dps, uint16_t flags)
{
    pkt->peak_dps = (int16_t)(qw * POSE_Q14);
    pkt->duration_ms = (uint16_t)(int16_t)(qx * POSE_Q14);
    pkt->pitch_cdeg = (int16_t)(qy * POSE_Q14);
    pkt->roll_cdeg = (int16_t)(qz * POSE_Q14);
    pkt->aim_dps = (int16_t)(max_gyro_dps > 32767 ? 32767 : max_gyro_dps);
    pkt->peak_mg = flags;
}

static inline void pose_unpack(const tennis_pkt_t *pkt, float q[4], float *max_gyro_dps, uint16_t *flags)
{
    q[0] = pkt->peak_dps / POSE_Q14;
    q[1] = (int16_t)pkt->duration_ms / POSE_Q14;
    q[2] = pkt->pitch_cdeg / POSE_Q14;
    q[3] = pkt->roll_cdeg / POSE_Q14;
    *max_gyro_dps = pkt->aim_dps;
    *flags = pkt->peak_mg;
}

#endif
// ################### END AI-GENERATED CODE ###################
