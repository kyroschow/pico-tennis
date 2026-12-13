/**
 * ECE 5730 Final Project: the racket and its swing. C port of
 * the web app's pose.ts; see pose.h.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19, porting web/src/pose.ts (also AI-generated) to C.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include "movement.h"
#include "pose.h"

#define DEG ((float)M_PI / 180.0f)

// The stroke, in degrees
static const angles_t READY = { 50, 15 };
#define TAKEBACK_EXTRA_AZ 50.0f    // take-back: this much further back than contact
#define TAKEBACK_EXTRA_EL 15.0f
static const angles_t FINISH = { -20, 45 };   // follow-through: across the front, finishing high
#define CONTACT_AZ_MIN 60.0f
#define CONTACT_AZ_MAX 120.0f
#define ELEVATION_MIN  -50.0f
#define ELEVATION_MAX  70.0f

// One stroke's shape: take-back and follow-through relative to contact, and
// its timing (seconds relative to contact, negative = before)
typedef struct {
    float back_az, back_el;
    bool  finish_fixed;          // follow-through: FINISH, or relative to contact
    float finish_daz, finish_del;
    float prep, forward, finish_s, recover;
} stroke_t;

static const stroke_t GROUNDSTROKE = {
    TAKEBACK_EXTRA_AZ, TAKEBACK_EXTRA_EL, true, 0, 0,
    0.6f, 0.15f, 0.25f, 0.65f,
};
// A volley is a punch: a small take-back, a short push through the ball and a
// short follow-through, all quicker
static const stroke_t VOLLEY_STROKE = {
    20, 5, false, -30, 10,
    0.3f, 0.1f, 0.12f, 0.4f,
};

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float smooth(float t) { float u = clampf(t, 0, 1); return u * u * (3 - 2 * u); }
static float mix(float a, float b, float t) { return a + (b - a) * smooth(t); }

angles_t angles_to(int p, vec3_t center, vec3_t point, float side)
{
    float dx = point.x - center.x, dy = point.y - center.y, dz = point.z - center.z;
    float f = facing(p);
    // Signed azimuth: + toward the player's right; flipped for the backhand side
    float az_right = atan2f(dx * f, dy * f) / DEG;
    angles_t a = { az_right * side, atan2f(dz, hypotf(dx, dy)) / DEG };
    return a;
}

angles_t swing_angles(bool has_tau, float tau, angles_t contact, bool volley)
{
    const stroke_t *k = volley ? &VOLLEY_STROKE : &GROUNDSTROKE;
    if (!has_tau || tau <= -k->prep || tau >= k->recover) return READY;
    // Kept beside the body, so the stroke always passes out to the side
    angles_t c = { clampf(contact.az, CONTACT_AZ_MIN, CONTACT_AZ_MAX), clampf(contact.el, ELEVATION_MIN, ELEVATION_MAX) };
    angles_t back = { c.az + k->back_az, c.el + k->back_el };
    angles_t finish = k->finish_fixed ? FINISH : (angles_t){ c.az + k->finish_daz, c.el + k->finish_del };
    angles_t a, b;
    float t;
    if (tau < -k->forward) { a = READY; b = back; t = (tau + k->prep) / (k->prep - k->forward); }
    else if (tau < 0)      { a = back; b = c; t = (tau + k->forward) / k->forward; }
    else if (tau < k->finish_s) { a = c; b = finish; t = tau / k->finish_s; }
    else                   { a = finish; b = READY; t = (tau - k->finish_s) / (k->recover - k->finish_s); }
    angles_t r = { mix(a.az, b.az, t), mix(a.el, b.el, t) };
    return r;
}

racket_pose_t racket_pose(int p, vec3_t center, float side, angles_t angles)
{
    float f = facing(p);
    float s = side >= 0 ? 1.0f : -1.0f;
    float az = angles.az * side * DEG;   // toward the right for +, scaled while changing sides
    float el = clampf(angles.el, ELEVATION_MIN, ELEVATION_MAX) * DEG;
    // Facing is (0, f); the player's right is (f, 0)
    float h = cosf(el);
    racket_pose_t r;
    r.dir.x = f * h * sinf(az);
    r.dir.y = f * h * cosf(az);
    r.dir.z = sinf(el);
    r.grip.x = center.x + r.dir.x * GRIP_FROM_CENTER_M;
    r.grip.y = center.y + r.dir.y * GRIP_FROM_CENTER_M;
    r.grip.z = center.z + r.dir.z * GRIP_FROM_CENTER_M;
    // up x dir is level and a quarter turn from dir: forward for a racket out
    // on the right. Flipped for the backhand side, which swings the other way.
    float n = hypotf(r.dir.x, r.dir.y);
    r.normal.x = (s * -r.dir.y) / n;
    r.normal.y = (s * r.dir.x) / n;
    r.normal.z = 0;
    return r;
}
// ################### END AI-GENERATED CODE ###################
