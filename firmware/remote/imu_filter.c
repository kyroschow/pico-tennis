/**
 * ECE 5730 Final Project: the remote's orientation filter. See imu_filter.h.
 *
 * Mahony, R., Hamel, T., Pflimlin, J.-M., "Nonlinear Complementary Filters on
 * the Special Orthogonal Group", IEEE TAC 2008: the explicit complementary
 * filter with bias correction, in its usual quaternion form.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include <string.h>
#include "imu_filter.h"

#define DEG ((float)M_PI / 180.0f)

// Mahony gains: Kp pulls tilt toward gravity (time constant about 1 s, like
// Lab 3's 0.999 at 1 kHz); Ki learns the gyro bias that gravity can see
#define KP 1.0f
#define KI 0.02f
// Gravity correction only when the remote isn't being swung: during a swing,
// centripetal acceleration (several g) would tip "down" the wrong way
#define GATE_ACCEL_G   0.1f      // |a| within 1 +/- this
#define GATE_GYRO_DPS  300.0f
// Full scale is +/-2000 deg/s
#define CLIP_DPS       1990.0f
// Bias: a still second (each gyro axis within a 4 deg/s band, |a| within
// BIAS_ACCEL_G of 1) gives the bias as the mean gyro. The first one sets it;
// later ones refine it. The gyro band is what says "still"; the |a| check
// only rules out a swing or a drop. It was 0.05 g, which an uncalibrated
// accelerometer can miss for good (P1's read 1.175 g lying still, 2026-12-09),
// so the bias was never measured and the console never used the remote's poses.
#define BIAS_WIN_N     1000
#define BIAS_BAND_DPS  4.0f
#define BIAS_ACCEL_G   0.25f
#define BIAS_REFINE    0.2f
// STILL flag: |gyro - bias| under this for STILL_N samples (0.5 s)
#define STILL_DPS      20.0f
#define STILL_N        500

static void window_reset(imu_filter_t *f)
{
    f->win_n = 0;
    f->win_ok = true;
    for (int i = 0; i < 3; i++) {
        f->win_sum[i] = 0;
        f->win_min[i] = 1e9f;
        f->win_max[i] = -1e9f;
    }
}

void imu_filter_init(imu_filter_t *f)
{
    memset(f, 0, sizeof(*f));
    f->q = quat_identity();
    window_reset(f);
}

// Tilt from gravity, heading 0: q = Ry(pitch) Rx(roll)
static quat_t quat_from_accel(float ax, float ay, float az)
{
    float roll = atan2f(ay, az);
    float pitch = atan2f(-ax, sqrtf(ay * ay + az * az));
    quat_t qr = quat_from_axis_angle(1, 0, 0, roll);
    quat_t qp = quat_from_axis_angle(0, 1, 0, pitch);
    return quat_mul(qp, qr);
}

static void bias_window(imu_filter_t *f, const float g[3], float a_norm)
{
    if (fabsf(a_norm - 1) > BIAS_ACCEL_G) f->win_ok = false;
    for (int i = 0; i < 3; i++) {
        f->win_sum[i] += g[i];
        if (g[i] < f->win_min[i]) f->win_min[i] = g[i];
        if (g[i] > f->win_max[i]) f->win_max[i] = g[i];
        if (f->win_max[i] - f->win_min[i] > BIAS_BAND_DPS) f->win_ok = false;
    }
    if (!f->win_ok) {
        window_reset(f);
        return;
    }
    if (++f->win_n < BIAS_WIN_N) return;
    for (int i = 0; i < 3; i++) {
        float mean = f->win_sum[i] / f->win_n;
        f->bias[i] = f->bias_valid ? f->bias[i] + BIAS_REFINE * (mean - f->bias[i]) : mean;
        // The explicit bias now covers what the integral term had learned
        f->integral[i] = 0;
    }
    f->bias_valid = true;
    window_reset(f);
}

void imu_filter_update(imu_filter_t *f, float ax, float ay, float az,
                       float gx, float gy, float gz, float dt)
{
    float a_norm = sqrtf(ax * ax + ay * ay + az * az);
    // No gravity reading: the IMU isn't delivering (just powered up, or being
    // power-cycled). Skip the sample rather than integrate zeros minus the bias.
    if (a_norm < 0.5f) return;
    if (!f->started) {
        f->q = quat_from_accel(ax, ay, az);
        f->started = true;
        return;
    }

    const float raw[3] = { gx, gy, gz };
    for (int i = 0; i < 3; i++) if (fabsf(raw[i]) >= CLIP_DPS) f->clipped = true;
    bias_window(f, raw, a_norm);

    float wx = gx - f->bias[0], wy = gy - f->bias[1], wz = gz - f->bias[2];
    float w_dps = sqrtf(wx * wx + wy * wy + wz * wz);
    if (w_dps > f->max_gyro_dps) f->max_gyro_dps = w_dps;
    f->still_n = w_dps < STILL_DPS ? f->still_n + 1 : 0;

    // rad/s
    wx *= DEG; wy *= DEG; wz *= DEG;
    f->samples++;
    if (fabsf(a_norm - 1) < GATE_ACCEL_G && w_dps < GATE_GYRO_DPS) {
        // Measured gravity direction (a) against the estimate from q (v, world
        // z in board axes); the error a x v turns q toward the measurement
        quat_t q = f->q;
        float vx = 2 * (q.x * q.z - q.w * q.y);
        float vy = 2 * (q.w * q.x + q.y * q.z);
        float vz = q.w * q.w - q.x * q.x - q.y * q.y + q.z * q.z;
        float nx = ax / a_norm, ny = ay / a_norm, nz = az / a_norm;
        float ex = ny * vz - nz * vy;
        float ey = nz * vx - nx * vz;
        float ez = nx * vy - ny * vx;
        f->integral[0] += KI * ex * dt;
        f->integral[1] += KI * ey * dt;
        f->integral[2] += KI * ez * dt;
        wx += KP * ex + f->integral[0];
        wy += KP * ey + f->integral[1];
        wz += KP * ez + f->integral[2];
    } else {
        f->gated++;
    }

    // q += q * (0, w) * dt / 2
    quat_t dq = { 0, wx * dt / 2, wy * dt / 2, wz * dt / 2 };
    quat_t step = quat_mul(f->q, dq);
    f->q.w += step.w;
    f->q.x += step.x;
    f->q.y += step.y;
    f->q.z += step.z;
    f->q = quat_normalize(f->q);
}

uint16_t imu_filter_take_flags(imu_filter_t *f, float *max_gyro_dps)
{
    uint16_t flags = 0;
    if (f->bias_valid) flags |= POSE_BIAS_VALID;
    if (f->still_n >= STILL_N) flags |= POSE_STILL;
    if (f->clipped) flags |= POSE_GYRO_CLIPPED;
    if (f->samples > 0 && 2 * f->gated > f->samples) flags |= POSE_ACCEL_GATED;
    *max_gyro_dps = f->max_gyro_dps;
    f->max_gyro_dps = 0;
    f->clipped = false;
    f->samples = f->gated = 0;
    return flags;
}

void imu_filter_pitch_roll(quat_t q, float *pitch_deg, float *roll_deg)
{
    float s = 2 * (q.w * q.y - q.z * q.x);
    if (s > 1) s = 1;
    if (s < -1) s = -1;
    *pitch_deg = asinf(s) / DEG;
    *roll_deg = atan2f(2 * (q.w * q.x + q.y * q.z), 1 - 2 * (q.x * q.x + q.y * q.y)) / DEG;
}
// ################### END AI-GENERATED CODE ###################
