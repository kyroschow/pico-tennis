/**
 * ECE 5730 Final Project: one fixed step of ball flight.
 * Ported from the web app's physics.ts (removed 2026-12-03, in git history).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19, porting web/src/game/physics.ts (also AI-generated) to C.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef PHYSICS_H
#define PHYSICS_H

#include <stdbool.h>

typedef struct { float x, y, z; } vec3_t;

typedef struct {
    bool  net;        // hit the net this step (and was knocked back)
    bool  bounced;    // bounced this step
    float bounce_vz;  // vertical speed just after the bounce
} ball_step_t;

// Advance the ball by DT: gravity, the net and the bounce (semi-implicit
// Euler). Shared by the simulation and the shot prediction, so a prediction
// matches what actually happens exactly.
ball_step_t step_ball(vec3_t *b, vec3_t *v);

#endif
// ################### END AI-GENERATED CODE ###################
