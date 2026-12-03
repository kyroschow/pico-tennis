/**
 * ECE 5730 Final Project: small quaternion helpers, shared by the remote's
 * orientation filter (remote/imu_filter.c) and the console's racket tracking
 * (console/racket_track.c). Plain C, no SDK, so they build on the laptop too.
 *
 * q = (w, x, y, z), unit length, rotating vectors from a body frame into a
 * world frame: v_world = q * v_body * conj(q).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef QUAT_H
#define QUAT_H

#include <math.h>

typedef struct { float w, x, y, z; } quat_t;
typedef struct { float x, y, z; } qvec_t;

static inline quat_t quat_identity(void) { quat_t q = { 1, 0, 0, 0 }; return q; }

static inline quat_t quat_mul(quat_t a, quat_t b)
{
    quat_t r = {
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
    };
    return r;
}

static inline quat_t quat_conj(quat_t q) { quat_t r = { q.w, -q.x, -q.y, -q.z }; return r; }

static inline quat_t quat_normalize(quat_t q)
{
    float n = sqrtf(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (n < 1e-9f) return quat_identity();
    quat_t r = { q.w / n, q.x / n, q.y / n, q.z / n };
    return r;
}

// Rotation by `angle` radians about a unit axis
static inline quat_t quat_from_axis_angle(float ax, float ay, float az, float angle)
{
    float s = sinf(angle / 2);
    quat_t q = { cosf(angle / 2), ax * s, ay * s, az * s };
    return q;
}

// v rotated by q (body -> world)
static inline qvec_t quat_rotate(quat_t q, qvec_t v)
{
    // t = 2 (q.xyz x v); v' = v + w t + q.xyz x t
    float tx = 2 * (q.y * v.z - q.z * v.y);
    float ty = 2 * (q.z * v.x - q.x * v.z);
    float tz = 2 * (q.x * v.y - q.y * v.x);
    qvec_t r = {
        v.x + q.w * tx + (q.y * tz - q.z * ty),
        v.y + q.w * ty + (q.z * tx - q.x * tz),
        v.z + q.w * tz + (q.x * ty - q.y * tx),
    };
    return r;
}

// Normalized linear interpolation, along the shorter way round
static inline quat_t quat_nlerp(quat_t a, quat_t b, float t)
{
    float d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    float s = d < 0 ? -1.0f : 1.0f;
    quat_t r = {
        a.w + (s * b.w - a.w) * t, a.x + (s * b.x - a.x) * t,
        a.y + (s * b.y - a.y) * t, a.z + (s * b.z - a.z) * t,
    };
    return quat_normalize(r);
}

#endif
// ################### END AI-GENERATED CODE ###################
