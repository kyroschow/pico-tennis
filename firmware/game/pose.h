/**
 * ECE 5730 Final Project: the racket and its swing (PLAN.md, "Player model
 * and racket"). Ported from the web app's pose.ts
 * (removed 2026-12-03, in git history). Pure math in the game frame.
 *
 * The racket is a spoke out from the center of the player's body: the handle
 * points back into the body and the head points out. A swing is a timed
 * stroke around the body, keyed to the planned contact: ready, take-back,
 * forward swing and follow-through. At contact the head is at the ball with
 * the strings facing the net.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19, porting web/src/pose.ts (also AI-generated) to C.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef POSE_H
#define POSE_H

#include <stdbool.h>
#include "game_const.h"
#include "physics.h"

// The body: a sphere this big, its center BODY_CENTER_H up; the head above it
#define BODY_R      0.45f
#define HEAD_R      0.22f
#define HEAD_H      1.5f

// Racket dimensions (m, before RACKET_DRAW_SCALE: drawn larger than life)
#define RACKET_DRAW_SCALE  1.6f
#define HANDLE_L           0.30f
#define HEAD_L             0.34f
#define HEAD_W             0.27f
// The grip sits just outside the body sphere, on the spoke
#define GRIP_FROM_CENTER_M (BODY_R + 0.05f)
// Body center to the middle of the strings; BODY_OFFSET_X must match it
#define RACKET_REACH_M     (GRIP_FROM_CENTER_M + (HANDLE_L + HEAD_L / 2) * RACKET_DRAW_SCALE)

// Stroke angles in degrees. Azimuth is measured from the player's facing
// toward their racket side, so 90 is straight out to the side.
typedef struct { float az, el; } angles_t;

// The racket's grip, long axis (grip to head) and string-bed normal, unit vectors
typedef struct { vec3_t grip, dir, normal; } racket_pose_t;

static inline vec3_t body_center(float x, float y) { vec3_t c = { x, y, BODY_CENTER_H }; return c; }

// Where `point` is as seen from the body center, as stroke angles for a racket
// on `side` (+1 forehand = their right, -1 backhand)
angles_t angles_to(int p, vec3_t center, vec3_t point, float side);
// The stroke at tau seconds from contact (has_tau false: not in a stroke, so
// ready). A volley is a shorter, quicker punch.
angles_t swing_angles(bool has_tau, float tau, angles_t contact, bool volley);
// The racket for player p around `center` on `side` (+1 forehand, -1
// backhand, in between while it changes sides) at the stroke angles
racket_pose_t racket_pose(int p, vec3_t center, float side, angles_t angles);

#endif
// ################### END AI-GENERATED CODE ###################
