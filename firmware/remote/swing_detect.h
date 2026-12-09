/**
 * ECE 5730 Final Project: the remote's swing detector (Patrick's, from his
 * hardware tests): a swing is a burst of total acceleration |a|. Its strength
 * is the peak |a|, and its direction is gyro X at that peak.
 *
 * Plain C, no SDK: runs in the remote's IMU interrupt (remote.c) and in the
 * laptop emulator (firmware/test/emu.c).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-12-09, moving the detector out of remote.c (also written with Claude
Code, after Patrick's standalone build) unchanged.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef SWING_DETECT_H
#define SWING_DETECT_H

#include <stdbool.h>
#include <stdint.h>

// |a| is about 1 g at rest. A swing starts when |a| rises above ACCEL_START_G
// and ends when it falls back below ACCEL_END_G, or after SWING_MAX_MS. Tune
// with the IMU dashboard's |a| trace.
#define ACCEL_START_G     2.0f
#define ACCEL_END_G       1.3f
// The swing goes to the console as soon as its peak is over: when |a| has
// fallen below this fraction of the highest |a| so far (or the swing ends),
// not when the swing ends: a few tens of ms after the peak, not up to SWING_MAX_MS
#define PEAK_OVER_FRAC    0.75f
// Peak |a| that counts as a full-power swing (4 g capped nearly every real
// swing; the first play test peaked at 12.8 g)
#define ACCEL_FAST_G      8.0f
#define SWING_MAX_MS      200
// Short, so a backswing that crosses ACCEL_START_G doesn't block the forward
// swing after it. A follow-through that fires a second swing is harmless: the
// hitter's swings are ignored until the ball comes back.
#define SWING_COOLDOWN_MS 100
// The strength goes to the console as deg/s on the scale the game maps to
// ball speed (SWING_SLOW_DPS..SWING_FAST_DPS, game_const.h): peak |a| from
// ACCEL_START_G to ACCEL_FAST_G maps onto this range
#define DET_SLOW_DPS 300.0f
#define DET_FAST_DPS 1500.0f

// SWING_SENT: the peak is over and the swing has been reported; waiting for
// |a| to settle before the cooldown
enum { SWING_IDLE, SWING_ACTIVE, SWING_SENT, SWING_COOLDOWN };

typedef struct {
    int      state;
    float    peak_g, peak_gyro_x;
    uint32_t start_ms, peak_ms, cooldown_until;
} swing_detect_t;

// A swing to report: its peak |a| moment, strength on the deg/s scale, time
// from the start threshold to now, peak |a|, gyro X at the peak
typedef struct {
    uint32_t peak_ms;
    float    dps;
    uint16_t duration_ms, peak_mg;
    float    gyro_x;
} swing_report_t;

void swing_detect_init(swing_detect_t *d);
// One sample (|a| in g, gyro X in deg/s). True, with *out filled, when a
// swing's peak is over and it should be sent.
bool swing_detect_update(swing_detect_t *d, float accel_mag, float gyro_x, uint32_t now_ms, swing_report_t *out);
// Inside a swing (ACTIVE or SENT), for the poses' POSE_SWING_ACTIVE flag
static inline bool swing_detect_active(const swing_detect_t *d)
{
    return d->state == SWING_ACTIVE || d->state == SWING_SENT;
}

#endif
// ################### END AI-GENERATED CODE ###################
