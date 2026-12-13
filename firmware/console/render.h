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
#include "pose.h"

// What the HUD shows besides the game
typedef struct {
    bool connected[2];      // remote's Bluetooth link is up
    int  last_swing_dps[2];
    int  last_swing_mg[2];  // its peak |a|, milli-g: for tuning ACCEL_FAST_G (remote.c)
    // How each player's last swing went, and its peak's time from the planned
    // contact (ms, + late) when a ball was coming
    swing_result_t last_result[2];
    int  last_timing_ms[2];
    bool swung[2];          // false until their first swing
    // Their last swing was judged from the racket stream: its turn rate
    // (deg/s) and where the face pointed (degrees right of the net, or
    // HUD_NO_FACE) at the hit
    bool from_racket[2];
    int  racket_dps[2], face_deg[2];
    const char *link[2];    // each remote's link state, in words ("connected", "searching", ...)
    const char *notice;     // a passing message (an alignment's result), or NULL
} hud_status_t;
#define HUD_NO_FACE 9999

// A player's racket as their remote holds it (racket_track.c): its long axis
// and string normal in the game frame, and how much of the drawn racket it is
// (0 = the auto stroke .. 1 = all the remote). Near the ball, while it's
// swinging, the drawn racket gives way to the stroke that meets the ball.
typedef struct {
    float  weight;
    vec3_t dir, normal;
    float  speed_dps;       // how fast it's turning (the remote's latest poses)
} racket_override_t;

void render_init(void);
// Draw one frame into the current draw buffer. dt_s is the time since the
// last frame, for the camera's and the racket side's smoothing.
// `rackets` may be NULL: both players play the auto stroke.
void render_frame(const sim_t *s, const hud_status_t *hud, const racket_override_t rackets[2], float dt_s);
// Player p's racket as last drawn, the middle of its strings, and how much of
// it was the remote's (0 = the auto stroke): for debugging (firmware/test/emu.c)
void render_last_racket(int p, racket_pose_t *r, vec3_t *head, float *remote_weight);

#endif
// ################### END AI-GENERATED CODE ###################
