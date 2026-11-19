/**
 * ECE 5730 Final Project: draws the game on VGA (640x480, 16 colors) with
 * Hunter Adams' vga16_graphics_v3 driver. The native version of the web
 * app's Three.js scene (web/src/scene/) and HUD (web/src/hud.ts).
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
    bool connected[2];      // remote heard from within REMOTE_TIMEOUT_MS
    int  last_swing_dps[2];
    int  stations;          // stations on the access point
} hud_status_t;

void render_init(void);
// Draw one frame into the current draw buffer. dt_s is the time since the
// last frame, for the camera's and the racket side's smoothing.
void render_frame(const sim_t *s, const hud_status_t *hud, float dt_s);

#endif
// ################### END AI-GENERATED CODE ###################
