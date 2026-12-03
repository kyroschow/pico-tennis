/**
 * ECE 5730 Final Project: the remote's orientation filter (PLAN.md, "Racket
 * tracking"). A 6-axis Mahony filter: integrate the gyro as a quaternion and
 * correct toward gravity from the accelerometer, with an integral term that
 * learns the gyro bias gravity can see. On top of that, a stillness detector
 * that measures the full gyro bias whenever the remote is held still for a
 * second (BIAS_VALID after the first such second).
 *
 * Plain C, no SDK, float: it runs in the remote's 1 kHz IMU interrupt and is
 * tested on the laptop (firmware/test/).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef IMU_FILTER_H
#define IMU_FILTER_H

#include <stdbool.h>
#include <stdint.h>
#include "quat.h"
#include "tennis_net.h"   // POSE_* flags

typedef struct {
    quat_t q;              // board -> world (z up; heading arbitrary, 0 at start)
    float  bias[3];        // gyro bias, deg/s, subtracted before integrating
    float  integral[3];    // Mahony integral term, rad/s
    bool   started;        // q set from the first accelerometer sample
    bool   bias_valid;

    // Stillness window for bias measurement
    int    win_n;
    float  win_sum[3], win_min[3], win_max[3];
    bool   win_ok;
    // STILL flag: consecutive samples with |gyro - bias| under STILL_DPS
    int    still_n;

    // Since the last imu_filter_take_flags()
    float  max_gyro_dps;
    bool   clipped;
    int    samples, gated;
} imu_filter_t;

void imu_filter_init(imu_filter_t *f);
// One sample: accel in g, gyro in deg/s (board axes), dt in seconds
void imu_filter_update(imu_filter_t *f, float ax, float ay, float az,
                       float gx, float gy, float gz, float dt);
// The POSE_* flags for a pose packet (not SWING_ACTIVE or IMU_DOWN, which the
// remote adds), and max |gyro| since the last call; clears the "since the last
// pose" accumulators
uint16_t imu_filter_take_flags(imu_filter_t *f, float *max_gyro_dps);
// Pitch and roll in degrees from q, for the heartbeat
void imu_filter_pitch_roll(quat_t q, float *pitch_deg, float *roll_deg);

#endif
// ################### END AI-GENERATED CODE ###################
