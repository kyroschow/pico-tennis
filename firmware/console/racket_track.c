/**
 * ECE 5730 Final Project: the on-screen racket follows the remote. See
 * racket_track.h.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19, following PLAN.md, "Racket tracking".
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include <string.h>
#include "racket_track.h"
#include "tennis_net.h"

#define DEG ((float)M_PI / 180.0f)

// Heading is ill-defined with the racket near vertical (|dir.z| above this, 35
// degrees from vertical): no snap or leak there
#define VERTICAL_DZ     0.82f
// While the remote is still, the heading leaks back toward the net with this
// time constant
#define LEAK_TAU_S      3.0f
#define LEAK_MAX_GYRO   60.0f
// Blend between the auto stroke and the remote
#define BLEND_S         0.2f
// The long axis is kept in this elevation range, as the auto stroke is
// (pose.c), so a racket pointing at the floor doesn't go through the court
#define ELEV_MIN_DEG    (-50.0f)
#define ELEV_MAX_DEG    70.0f

static const qvec_t RACKET_LONG = { 0, 1, 0 };
static const qvec_t RACKET_NORMAL = { 0, 0, 1 };

void racket_track_init(racket_track_t *t, quat_t mount)
{
    memset(t, 0, sizeof(*t));
    t->q_remote = quat_identity();
    t->mount = quat_normalize(mount);
}

void racket_track_pose(racket_track_t *t, quat_t q_remote, uint16_t flags, float max_gyro_dps, uint32_t now_ms)
{
    t->q_remote = quat_normalize(q_remote);
    t->flags = flags;
    t->max_gyro_dps = max_gyro_dps;
    t->pose_rx_ms = now_ms;
    t->have_pose = true;
}

// The racket in the player's own frame (x their right, y toward the net, z up)
static quat_t player_frame(const racket_track_t *t)
{
    quat_t yaw = quat_from_axis_angle(0, 0, 1, t->yaw);
    return quat_mul(yaw, quat_mul(t->q_remote, t->mount));
}

// The long axis's heading in the player's frame (radians, + = right), and
// whether it's far enough from vertical to have one
static bool heading_of(const racket_track_t *t, float *h)
{
    qvec_t d = quat_rotate(player_frame(t), RACKET_LONG);
    *h = atan2f(d.x, d.y);
    return fabsf(d.z) < VERTICAL_DZ;
}

float racket_track_heading_deg(const racket_track_t *t)
{
    float h;
    heading_of(t, &h);
    return h / DEG;
}

void racket_track_snap(racket_track_t *t)
{
    float h;
    // A turn of +yaw about z moves the heading by -yaw (heading is measured
    // toward +x, the right)
    if (t->have_pose && heading_of(t, &h)) t->yaw += h;
}

// Keep v's elevation in range by turning both vectors about the horizontal
// axis at right angles to v
static void clamp_elevation(qvec_t *v, qvec_t *n)
{
    float el = asinf(v->z > 1 ? 1 : (v->z < -1 ? -1 : v->z));
    float lo = ELEV_MIN_DEG * DEG, hi = ELEV_MAX_DEG * DEG;
    if (el >= lo && el <= hi) return;
    float target = el < lo ? lo : hi;
    float hx = v->x, hy = v->y, hn = sqrtf(hx * hx + hy * hy);
    if (hn < 1e-6f) { hx = 0; hy = 1; hn = 1; }   // straight up or down: tip toward +y
    // Axis: horizontal, at right angles to v's heading (heading x up)
    float ax = hy / hn, ay = -hx / hn;
    // Turning about (ax, ay, 0) by +a raises the elevation by a
    quat_t r = quat_from_axis_angle(ax, ay, 0, target - el);
    *v = quat_rotate(r, *v);
    *n = quat_rotate(r, *n);
}

float racket_track_update(racket_track_t *t, int p, uint32_t now_ms, float dt_s, qvec_t *dir, qvec_t *normal)
{
    bool fresh = t->have_pose && (now_ms - t->pose_rx_ms) < POSE_TIMEOUT_MS;
    bool live = fresh && (t->flags & POSE_BIAS_VALID) && !(t->flags & POSE_IMU_DOWN);

    // Heading leak: only while the remote is still, not in a swing
    float h;
    if (live && (t->flags & POSE_STILL) && !(t->flags & POSE_SWING_ACTIVE) &&
        t->max_gyro_dps < LEAK_MAX_GYRO && heading_of(t, &h)) {
        t->yaw += h * (dt_s / LEAK_TAU_S);
    }

    float step = dt_s / BLEND_S;
    t->weight += live ? step : -step;
    if (t->weight < 0) t->weight = 0;
    if (t->weight > 1) t->weight = 1;

    quat_t q = player_frame(t);
    if (p == 1) q = quat_mul(quat_from_axis_angle(0, 0, 1, (float)M_PI), q);
    *dir = quat_rotate(q, RACKET_LONG);
    *normal = quat_rotate(q, RACKET_NORMAL);
    clamp_elevation(dir, normal);
    return t->weight;
}
// ################### END AI-GENERATED CODE ###################
