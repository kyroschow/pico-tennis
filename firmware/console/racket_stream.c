/**
 * ECE 5730 Final Project: a remote's poses as racket samples; see racket_stream.h.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-12-09, moving the pose timing out of console.c's frame loop unchanged.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include "racket_stream.h"
#include "tennis_net.h"

int64_t racket_clock_time_us(racket_clock_t *c, uint32_t remote_ms, uint64_t rx_us)
{
    int64_t off = (int64_t)rx_us - (int64_t)remote_ms * 1000;
    if (!c->ok || off < c->off_us || off > c->off_us + 1000000) {
        c->off_us = off;
        c->ok = true;
    }
    return (int64_t)remote_ms * 1000 + c->off_us;
}

void racket_clock_creep(racket_clock_t *c, uint64_t elapsed_us)
{
    c->off_us += (int64_t)(elapsed_us / 1000);
}

bool racket_stream_sample(racket_clock_t *c, const racket_track_t *t, uint16_t flags, float max_gyro_dps,
                          uint32_t remote_ms, uint64_t rx_us, double game_ms, uint64_t game_us,
                          racket_sample_t *out)
{
    if (!(flags & POSE_BIAS_VALID) || (flags & POSE_IMU_DOWN)) return false;
    int64_t sample_us = racket_clock_time_us(c, remote_ms, rx_us);
    out->t_ms = game_ms - (double)((int64_t)game_us - sample_us) / 1000.0;
    out->speed_dps = max_gyro_dps;
    float face;
    out->face_deg = racket_track_face_deg(t, &face) ? face : NAN;
    return true;
}
// ################### END AI-GENERATED CODE ###################
