/**
 * ECE 5730 Final Project: motion-controlled tennis on three Pico W boards.
 *
 * Shared by the console and both remotes: the WiFi network the console
 * creates, the UDP port, and the packet format sent over it.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-10-31 while setting up the project skeleton. On 2026-11-19 Claude Code
grew the packet to 20 bytes (aim_dps, peak_mg) for the accelerometer swing
detector, and added the AP channel, the faster heartbeat, event resends and
the heartbeat's diagnostic fields, and PKT_POSE.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef TENNIS_NET_H
#define TENNIS_NET_H

#include <stdint.h>

// The console runs this access point and every remote joins it. Change both
// before demo day so you don't collide with another group's network.
// WPA2 needs a password of at least 8 characters.
#define TENNIS_SSID     "PicoTennis"
#define TENNIS_PASSWORD "ece5730tennis"

// One port for everything. The console listens on it for remote packets, and
// each remote listens on it for packets from the console (haptic feedback).
#define TENNIS_UDP_PORT 4760

// The access point's WiFi channel. The driver's default is 3, which overlaps
// both 1 and 6, where campus WiFi and every other group's Pico (also on 3)
// sit; a partly overlapping channel interferes worst, since radios on it
// can't take turns. Use 1, 6 or 11, whichever is quietest in the room.
#define TENNIS_AP_CHANNEL 11

// Every packet starts with this byte so stray traffic on the port is ignored
#define TENNIS_MAGIC 0x7E

enum tennis_pkt_type {
    // remote -> console
    PKT_HEARTBEAT = 1, // sent every HEARTBEAT_MS so the console knows the remote is alive
    PKT_SWING     = 2, // a swing was detected; see the swing fields below
    PKT_BUTTON    = 3, // serve button pressed
    PKT_POSE      = 4, // the remote's orientation, POSE_HZ times a second (layout below)
    // console -> remote
    PKT_HAPTIC    = 10 // buzz the motor for duration_ms
};

// Remotes send a heartbeat this often; the console marks a remote disconnected
// (auto-player) if it hears nothing for REMOTE_TIMEOUT_MS. WiFi loses packets
// in bursts, so heartbeats are frequent: the timeout takes 20 in a row lost.
#define HEARTBEAT_MS      100
#define REMOTE_TIMEOUT_MS 2000

// Swing and button packets are sent EVENT_SENDS times, EVENT_RESEND_MS apart,
// with the same seq; the console acts on the first copy and drops the rest.
// One lost packet would otherwise be a swing that never happened.
#define EVENT_SENDS       3
#define EVENT_RESEND_MS   15

// Fixed 20-byte packet. Both ends are the same little-endian Cortex-M0+ built
// by the same compiler, so the struct is sent as raw bytes. Every field sits at
// its natural alignment, so packing adds no unaligned accesses.
typedef struct __attribute__((packed)) {
    uint8_t  magic;        // TENNIS_MAGIC
    uint8_t  type;         // enum tennis_pkt_type
    uint8_t  player;       // 1 or 2
    uint8_t  seq;          // increments per packet, to spot drops
    uint32_t remote_ms;    // sender's clock (ms since boot) when the event happened
    int16_t  peak_dps;     // SWING: strength, the peak |accel| mapped onto 300..1500 deg/s
                           // (remote.c, detect_swing), the scale the game expects
    uint16_t duration_ms;  // SWING: time above the start threshold. HAPTIC: buzz length
    int16_t  pitch_cdeg;   // orientation at the event, hundredths of a degree
    int16_t  roll_cdeg;
    int16_t  aim_dps;      // SWING: gyro X at the peak |accel|, deg/s; + = left, - = right
    uint16_t peak_mg;      // SWING: peak |accel|, milli-g
} tennis_pkt_t;

_Static_assert(sizeof(tennis_pkt_t) == 20, "tennis_pkt_t must stay 20 bytes");

// A HEARTBEAT doesn't use the swing fields, so it carries the remote's link
// diagnostics in them, for the console's log (a remote on battery has no
// serial port to read):
//   peak_dps    RSSI of the remote's link, dBm (0 = not known yet)
//   duration_ms why the remote last started: TENNIS_RESET_* bits
//   aim_dps     ms since the previous heartbeat (HEARTBEAT_MS unless the
//               remote's core 0 was held up)
//   peak_mg     sends that failed since boot (wraps)
// A SWING carries in pitch_cdeg, instead of the pitch, the ms from the
// swing's peak |accel| (remote_ms) to this copy being sent; each resend
// updates it. The console subtracts it from the arrival time to judge the
// swing against where the ball was at the peak (sim_on_swing). The swing is
// only sent when it ends, up to ~200 ms after the peak.
#define SWING_AGE_MS(pkt)   ((pkt)->pitch_cdeg)

#define HB_RSSI(pkt)        ((pkt)->peak_dps)
#define HB_RESET(pkt)       ((pkt)->duration_ms)
#define HB_GAP_MS(pkt)      ((pkt)->aim_dps)
#define HB_SEND_FAILS(pkt)  ((pkt)->peak_mg)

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
//   aim_dps     largest |gyro| since the previous pose, deg/s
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
