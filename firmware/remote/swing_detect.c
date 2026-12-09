/**
 * ECE 5730 Final Project: the remote's swing detector; see swing_detect.h.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-12-09, moving detect_swing() out of remote.c unchanged.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <string.h>
#include "swing_detect.h"

void swing_detect_init(swing_detect_t *d)
{
    memset(d, 0, sizeof(*d));
    d->state = SWING_IDLE;
}

bool swing_detect_update(swing_detect_t *d, float accel_mag, float gyro_x, uint32_t now_ms, swing_report_t *out)
{
    bool report = false;
    switch (d->state) {
    case SWING_IDLE:
        if (accel_mag > ACCEL_START_G) {
            d->state = SWING_ACTIVE;
            d->peak_g = accel_mag;
            d->peak_gyro_x = gyro_x;
            d->start_ms = d->peak_ms = now_ms;
        }
        break;
    case SWING_ACTIVE: {
        if (accel_mag > d->peak_g) {
            d->peak_g = accel_mag;
            d->peak_gyro_x = gyro_x;
            d->peak_ms = now_ms;
        }
        bool ended = accel_mag < ACCEL_END_G || (now_ms - d->start_ms) > SWING_MAX_MS;
        if (ended || accel_mag < d->peak_g * PEAK_OVER_FRAC) {
            float s = (d->peak_g - ACCEL_START_G) / (ACCEL_FAST_G - ACCEL_START_G);
            if (s < 0) s = 0;
            if (s > 1) s = 1;
            out->peak_ms = d->peak_ms;
            out->dps = DET_SLOW_DPS + s * (DET_FAST_DPS - DET_SLOW_DPS);
            out->duration_ms = (uint16_t)(now_ms - d->start_ms);
            out->peak_mg = (uint16_t)(d->peak_g * 1000.0f);
            out->gyro_x = d->peak_gyro_x;
            report = true;
            if (ended) {
                d->state = SWING_COOLDOWN;
                d->cooldown_until = now_ms + SWING_COOLDOWN_MS;
            } else {
                d->state = SWING_SENT;
            }
        }
        break;
    }
    case SWING_SENT:
        // Already reported: the rest of the swing (follow-through) is ignored
        if (accel_mag < ACCEL_END_G || (now_ms - d->start_ms) > SWING_MAX_MS) {
            d->state = SWING_COOLDOWN;
            d->cooldown_until = now_ms + SWING_COOLDOWN_MS;
        }
        break;
    case SWING_COOLDOWN:
        if ((int32_t)(now_ms - d->cooldown_until) >= 0) d->state = SWING_IDLE;
        break;
    }
    return report;
}
// ################### END AI-GENERATED CODE ###################
