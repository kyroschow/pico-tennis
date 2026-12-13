/**
 * ECE 5730 Final Project: shot shape, path prediction, contact planning and
 * player movement (PLAN.md, "Player movement").
 * Ported from the web app's movement.ts (removed 2026-12-03, in git history).
 *
 * As in Wii Tennis, the game moves the players and the remote only controls
 * the swing. When a shot is hit, the receiver gets a contact point they can
 * reach in time, and the hitter recovers toward home.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19, porting web/src/game/movement.ts (also AI-generated) to C.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef MOVEMENT_H
#define MOVEMENT_H

#include <stdbool.h>
#include "game_const.h"
#include "physics.h"

typedef struct { float x, y; } point2_t;

// +1 for player 0, -1 for player 1: both the direction toward the net along y
// and the player's right along x (player 0 faces +y, player 1 faces -y)
static inline float facing(int p) { return p == 0 ? 1.0f : -1.0f; }

#define MAX_PLAYER_X (HALF_W_DOUBLES + 2.0f)
// The auto-player aims inside this; a wider aim lands shorter, up to
// ANGLE_SHORTEN_M at this width and beyond
#define MAX_AIM_X    (0.8f * HALF_W_SINGLES)
// The widest any shot lands: a remote's swing may land out past the singles
// sideline (HALF_W_SINGLES), and loses the point at the bounce
#define MAX_SHOT_X   (HALF_W_DOUBLES + 1.5f)

// A point d meters behind player p's baseline
float behind_baseline(int p, float d);
// Where player p may stand: from MAX_BACK_M behind the baseline to VOLLEY_NET_DIST_M from the net
void zone_y(int p, float *lo, float *hi);
// Where player p meets a ball after the bounce: no closer than MIN_NET_DIST_M to the net
void ground_zone_y(int p, float *lo, float *hi);
// Closer to the net than NET_PLAYER_M, so they volley when they can
bool at_net(point2_t from);

// Where the hitter recovers to: the center line at the depth they hit from;
// after a volley, VOLLEY_READY_M from the net
point2_t recovery_position(int p, point2_t from, bool volley);
// The server's spot, just behind the baseline right of the center mark
point2_t serve_spot(int p);
// The receiver's spot for a serve aimed at serve_x
point2_t return_spot(int p, float serve_x);

// Where player p's shot lands. speed (0..1) sets the depth; a wider aim lands
// up to ANGLE_SHORTEN_M shorter. Always inside the baselines; across, aim_x
// as given (out wide if it's past the singles sideline), up to MAX_SHOT_X.
point2_t shot_landing(int p, float speed, float aim_x);
// -1 to the player's left (gyro X positive), +1 to their right, 0 straight
int aim_side(float aim_dps);
// A swing's direction, degrees to the hitter's right: the twist (gyro X,
// aim_side) plus the timing, -1 (early, at the window's edge) .. +1 (late),
// which pulls a forehand one way and a backhand the other (game_const.h)
float swing_angle_deg(float aim_dps, float timing, bool forehand);
// Where a swing hitting the ball at `from` aims across the court: right_deg
// to the player's right of straight ahead (shot_landing caps it at MAX_SHOT_X)
float swing_aim_x(int p, point2_t from, float speed, float right_deg);
// The flight time for a shot from `from` landing at y = ty: T, or longer if
// T would put the ball into the net
float net_clearing_flight_time(vec3_t from, float ty, float T);
// Launch velocity that takes the ball from b to (tx, ty) on the ground in T seconds
vec3_t launch_velocity(vec3_t b, float T, float tx, float ty);

// ---- prediction
typedef struct {
    float t;        // seconds after the prediction started
    float x, y, z;
    int   bounces;  // bounces so far, including this step's
} path_point_t;

#define PATH_MAX_S      4.0f
#define PATH_MAX_POINTS 240   // PATH_MAX_S / DT

typedef struct {
    path_point_t pts[PATH_MAX_POINTS];
    int n;
} path_t;

// The ball's path from now, using the simulation's own integrator. Stops at
// the second bounce, the net, or after PATH_MAX_S.
void predict_path(vec3_t ball, vec3_t vel, path_t *out);

// ---- contact planning
// Seconds to cover dist from rest and stop there, at PLAYER_SPEED and
// PLAYER_ACCEL times boost
float reach_time_s(float dist, float boost);
// How far to the side of the body a ball at height z is met
float side_offset(float z);

typedef struct {
    float    x, y, z;    // where the ball is met
    float    t;          // seconds after the shot was hit
    bool     forehand;   // ball on the player's right
    point2_t stand;      // where the player stands to meet it
    float    boost;      // speed and acceleration multiplier needed (1 = normal)
    bool     reachable;  // the player gets there in time, within the allowed boost
    bool     volley;     // met before the bounce
} contact_plan_t;

// Each returns false where the TypeScript returns null.
bool plan_groundstroke(const path_t *path, int p, point2_t from, float reaction_s,
                       float max_boost, contact_plan_t *out);
bool plan_volley(const path_t *path, int p, point2_t from, float reaction_s, contact_plan_t *out);
// A volley when there's a volley point and the player is at the net or the
// groundstroke is worse; otherwise the groundstroke
bool plan_contact(const path_t *path, int p, point2_t from, float reaction_s,
                  bool allow_volley, float max_boost, contact_plan_t *out);

// ---- moving
typedef struct { float x, y, vx, vy; } mover_t;

// Where a moving player comes to rest when braking at amax
point2_t rest_point(const mover_t *m, float amax);
// One DT step toward (tx, ty), or braking to a stop when !go; keeps the player in their zone
void move_toward(mover_t *m, int p, float tx, float ty, bool go, float vmax, float amax);

#endif
// ################### END AI-GENERATED CODE ###################
