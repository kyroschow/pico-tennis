/**
 * ECE 5730 Final Project: laptop tests for the remote's orientation filter
 * (remote/imu_filter.c), with synthetic IMU samples at 1 kHz.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include <stdio.h>
#include "imu_filter.h"

static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

#define DT 0.001f
#define DEG ((float)M_PI / 180.0f)

// A board gyro offset, as a real MPU6050 has (up to about 20 deg/s)
static const float OFF[3] = { 2.0f, -1.5f, 0.8f };

static void feed(imu_filter_t *f, float seconds, float ax, float ay, float az, float gx, float gy, float gz)
{
    int n = (int)(seconds / DT + 0.5f);
    for (int i = 0; i < n; i++) imu_filter_update(f, ax, ay, az, gx + OFF[0], gy + OFF[1], gz + OFF[2], DT);
}

// Angle between the board's z axis in the world and world up, degrees
static float tilt_deg(quat_t q)
{
    qvec_t z = quat_rotate(q, (qvec_t){ 0, 0, 1 });
    float c = z.z > 1 ? 1 : (z.z < -1 ? -1 : z.z);
    return acosf(c) / DEG;
}

// Heading of the board's x axis in the world, degrees
static float heading_deg(quat_t q)
{
    qvec_t x = quat_rotate(q, (qvec_t){ 1, 0, 0 });
    return atan2f(x.y, x.x) / DEG;
}

int main(void)
{
    imu_filter_t f;
    float maxg;

    // Starts from the first accelerometer sample: tilt right away, heading 0
    imu_filter_init(&f);
    imu_filter_update(&f, 0, 1, 0, 0, 0, 0, DT);     // board y up
    float pitch, roll;
    imu_filter_pitch_roll(f.q, &pitch, &roll);
    CHECK(fabsf(roll - 90) < 0.5f && fabsf(pitch) < 0.5f, "start: pitch %.1f roll %.1f", pitch, roll);

    // A wrong tilt converges to gravity; the still board's bias is measured
    imu_filter_init(&f);
    imu_filter_update(&f, 0, 0, 1, 0, 0, 0, DT);
    f.q = quat_from_axis_angle(1, 0, 0, 30 * DEG);   // 30 degrees off
    feed(&f, 0.4f, 0, 0, 1, 0, 0, 0);
    CHECK(!f.bias_valid, "bias valid too early");
    feed(&f, 3.0f, 0, 0, 1, 0, 0, 0);
    CHECK(tilt_deg(f.q) < 2, "tilt %.2f deg after 3.4 s", tilt_deg(f.q));
    CHECK(f.bias_valid, "no bias after a still 3.4 s");
    for (int i = 0; i < 3; i++) CHECK(fabsf(f.bias[i] - OFF[i]) < 0.05f, "bias[%d] %.3f vs %.3f", i, f.bias[i], OFF[i]);
    uint16_t flags = imu_filter_take_flags(&f, &maxg);
    CHECK((flags & POSE_BIAS_VALID) && (flags & POSE_STILL) && !(flags & POSE_ACCEL_GATED), "still flags %#x", flags);

    // An uncalibrated accelerometer reading 1.175 g lying still (P1's, raw):
    // the gyro still says still, so the bias is measured
    imu_filter_init(&f);
    feed(&f, 1.5f, 0.05f, 0.086f, -1.171f, 0, 0, 0);
    CHECK(f.bias_valid, "no bias at |a| 1.175 g");
    // ...but not while it's swinging (several g)
    imu_filter_init(&f);
    feed(&f, 1.5f, 0, 0, 1.4f, 0, 0, 0);
    CHECK(!f.bias_valid, "bias measured at |a| 1.4 g");

    // 90 deg/s about z for 1 s turns the heading 90 degrees
    float h0 = heading_deg(f.q);
    feed(&f, 1.0f, 0, 0, 1, 0, 0, 90);
    float turned = heading_deg(f.q) - h0;
    CHECK(fabsf(turned - 90) < 1, "turned %.2f deg", turned);
    flags = imu_filter_take_flags(&f, &maxg);
    CHECK(!(flags & POSE_STILL) && fabsf(maxg - 90) < 1, "turning: flags %#x max %.1f", flags, maxg);

    // A swing: 600 deg/s with 3 g of centripetal acceleration. The gate keeps
    // the accelerometer out, so the tilt doesn't get pulled sideways.
    feed(&f, 2.0f, 0, 0, 1, 0, 0, 0);
    imu_filter_take_flags(&f, &maxg);   // start the "since the last pose" count at the swing
    float before = tilt_deg(f.q);
    feed(&f, 0.15f, 3, 0, 1, 0, 0, 600);
    feed(&f, 0.15f, 3, 0, 1, 0, 0, -600);
    flags = imu_filter_take_flags(&f, &maxg);
    CHECK(tilt_deg(f.q) - before < 2, "swing tipped the tilt %.2f -> %.2f", before, tilt_deg(f.q));
    CHECK(flags & POSE_ACCEL_GATED, "swing samples not gated");

    // Full scale is flagged
    feed(&f, 0.01f, 0, 0, 1, 0, 0, 2000);
    flags = imu_filter_take_flags(&f, &maxg);
    CHECK(flags & POSE_GYRO_CLIPPED, "clipping not flagged");

    // A board on its side, held still: tilt converges to 90 degrees off upright
    imu_filter_init(&f);
    imu_filter_update(&f, 1, 0, 0, 0, 0, 0, DT);
    feed(&f, 2.0f, 1, 0, 0, 0, 0, 0);
    CHECK(fabsf(tilt_deg(f.q) - 90) < 1, "side tilt %.2f", tilt_deg(f.q));

    printf("imu_filter: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
// ################### END AI-GENERATED CODE ###################
