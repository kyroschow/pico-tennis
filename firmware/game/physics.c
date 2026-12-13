/**
 * ECE 5730 Final Project: one fixed step of ball flight.
 * Ported from the web app's physics.ts, which follows physics_step() in the
 * original console firmware.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19, porting web/src/game/physics.ts (also AI-generated) to C.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include "game_const.h"
#include "physics.h"

ball_step_t step_ball(vec3_t *b, vec3_t *v)
{
    ball_step_t r = { false, false, 0 };
    float prev_y = b->y;
    v->z -= G * DT;
    b->x += v->x * DT;
    b->y += v->y * DT;
    b->z += v->z * DT;

    // Net: crossing the net plane below the net height
    if ((prev_y - NET_Y) * (b->y - NET_Y) < 0 && b->z < NET_H_CENTER && fabsf(b->x) < POST_X) {
        b->y = prev_y;
        v->y = -NET_DAMPING * v->y;
        v->x *= NET_DAMPING;
        r.net = true;
    }

    if (b->z < BALL_R && v->z < 0) {
        b->z = BALL_R;
        v->z = -v->z * BOUNCE_COEF;
        v->x *= BOUNCE_FRICTION;
        v->y *= BOUNCE_FRICTION;
        r.bounced = true;
    }
    r.bounce_vz = v->z;
    return r;
}
// ################### END AI-GENERATED CODE ###################
