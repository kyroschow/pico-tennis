/**
 * ECE 5730 Final Project: draws the game on VGA (640x480, 16 colors) with
 * Hunter Adams' vga16_graphics_v3 driver. The native version of the web
 * app's Three.js scene and HUD (the web app was removed on 2026-12-03).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef RENDER_H
#define RENDER_H

#include <stdbool.h>
#include "sim.h"

// What the HUD shows besides the game
typedef struct {
    bool connected[2];      // remote's Bluetooth link is up
    int  last_swing_dps[2];
    // How each player's last swing went, and its peak's time from the planned
    // contact (ms, + late) when a ball was coming
    swing_result_t last_result[2];
    int  last_timing_ms[2];
    bool swung[2];          // false until their first swing
    const char *link[2];    // each remote's link state, in words ("connected", "searching", ...)
} hud_status_t;

// A player's racket as their remote holds it (racket_track.c): its long axis
// and string normal in the game frame, and how much of the drawn racket it is
// (0 = the auto stroke .. 1 = all the remote)
typedef struct {
    float  weight;
    vec3_t dir, normal;
} racket_override_t;

void render_init(void);
// Draw one frame into the current draw buffer. dt_s is the time since the
// last frame, for the camera's and the racket side's smoothing.
// `rackets` may be NULL: both players play the auto stroke.
void render_frame(const sim_t *s, const hud_status_t *hud, const racket_override_t rackets[2], float dt_s);

#endif
// ################### END AI-GENERATED CODE ###################
