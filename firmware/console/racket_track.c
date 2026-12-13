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
// degrees from vertical)
#define VERTICAL_DZ     0.82f
// (There was a heading leak: while the remote was still, the heading drifted
// back to "pointing at the screen". A racket resting at the player's side got
// "corrected" by up to 90 degrees, and the next swing's face was that far
// off: the laptop emulator showed a 53 degree mean face error with it, 3.7
// without (2026-12-09). The 5 s alignment sets the heading instead.)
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

// A face tilted further than this from vertical has no useful heading
#define FACE_FLAT_DEG 60.0f

bool racket_track_face_deg(const racket_track_t *t, float *deg)
{
    if (!t->have_pose) return false;
    qvec_t n = quat_rotate(player_frame(t), RACKET_NORMAL);
    // The face toward the net
    if (n.y < 0) { n.x = -n.x; n.y = -n.y; }
    if (sqrtf(n.x * n.x + n.y * n.y) < cosf(FACE_FLAT_DEG * DEG)) return false;
    *deg = atan2f(n.x, n.y) / DEG;
    return true;
}

align_result_t racket_track_align(racket_track_t *t)
{
    if (!t->have_pose || !(t->flags & POSE_BIAS_VALID) || (t->flags & POSE_IMU_DOWN)) return ALIGN_NO_POSE;
    if (!(t->flags & POSE_STILL)) return ALIGN_MOVING;
    quat_t q = player_frame(t);
    qvec_t d = quat_rotate(q, RACKET_LONG);
    if (fabsf(d.z) > sinf(ALIGN_LEVEL_DEG * DEG)) return ALIGN_NOT_LEVEL;
    // Near level, the long axis has a well-defined heading, and the head and
    // the handle are different ends: any heading error, even 180 degrees, is
    // corrected. (Aligning on the strings had two identical faces to choose
    // from, so an error over 90 degrees aligned the back face: 180 off.)
    // A turn of +yaw about z moves a heading (measured toward +x, the right) by -yaw
    t->yaw += atan2f(d.x, d.y);
    return ALIGN_OK;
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
