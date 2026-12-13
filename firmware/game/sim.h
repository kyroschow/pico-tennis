/**
 * ECE 5730 Final Project: the game simulation: ball physics, hit window,
 * serving, points and player movement.
 * Ported from the web app's sim.ts, the TennisSim class (removed 2026-12-03,
 * in git history).
 *
 * Steps at a fixed DT and keeps its own clock, so it behaves the same at any
 * frame rate and can be tested on the laptop (firmware/test/).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19, porting web/src/game/sim.ts (also AI-generated) to C.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef SIM_H
#define SIM_H

#include <stdbool.h>
#include "movement.h"

typedef enum { GS_SERVE_WAIT, GS_RALLY, GS_POINT_OVER } game_state_t;

typedef enum {
    EV_SWING,   // every swing, hit or miss: player, peak_dps, aim_dps, result, timing_ms (racket: face_deg)
    EV_HIT,     // player
    EV_SERVE,   // player
    EV_BOUNCE,  // loud
    EV_NET,
    EV_POINT,   // player = winner
    EV_CHEER,
} game_event_type_t;

// What a swing did
typedef enum {
    SWING_NO_BALL,   // no ball coming to this player (they just hit, or between points)
    SWING_SERVE,     // (unused: only the button serves)
    SWING_HIT,
    SWING_EARLY,     // before the hit window (for a groundstroke: or before the bounce)
    SWING_LATE,      // after it
} swing_result_t;

typedef struct {
    game_event_type_t type;
    int   player;
    bool  loud;
    float peak_dps, aim_dps;
    swing_result_t result;   // EV_SWING
    float timing_ms;         // EV_SWING: the peak's time from the planned contact (+ late), if a ball was coming
    // EV_SWING judged from the racket stream: peak_dps is the racket's turn
    // rate at the hit, timing_ms the hit's time, and face_deg where the strings
    // faced then (degrees to the hitter's right; NAN if unknown)
    bool  from_racket;
    float face_deg;
} game_event_t;

// One sample of a remote's racket, from its pose stream (PKT_POSE, POSE_HZ)
typedef struct {
    double t_ms;        // game time of the IMU sample
    float  speed_dps;   // the fastest the racket turned since the previous sample
    float  face_deg;    // where the strings face, degrees to the player's right of
                        // the net (whichever face is toward it); NAN if flat or unknown
} racket_sample_t;

// How a player's last swing was judged, for debugging (the laptop emulator's
// trace, firmware/test/emu.c); the game doesn't read it
typedef struct {
    bool   valid;
    double at_ms;             // game time it was decided
    bool   from_racket;       // the racket stream judged it (else a swing packet)
    bool   predicted;         // decided at the contact on samples short of it
    swing_result_t result;
    double moment_ms;         // the racket sample (or swing peak) it was judged at
    double contact_ms;        // the planned contact
    float  timing_ms;         // the moment from the planned contact (+ late)
    float  speed_dps, face_deg, strength;
    // The shot's direction, degrees to the hitter's right, and its parts
    float  right_deg, face_term_deg, timing_term_deg;
    double shot_ms;           // when the return left (NAN until it has: it may wait for the ball)
    vec3_t ball;              // where the return left from
    float  past_m;            // ...that far past the planned contact (+ behind the player)
    float  land_x, land_y;    // where it's aimed to land
} sim_judge_t;

// Racket samples kept per player: 800 ms at 100 Hz, enough to look back from
// the window's late edge (when a miss is decided) past its early edge by
// WHIFF_REPORT_MS
#define RACKET_HISTORY 80

#define SIM_MAX_EVENTS 16

// The game as it was after one step, enough to judge a swing that arrives late
typedef struct {
    double       time_ms;
    game_state_t state;
    vec3_t       ball;
    int          last_hitter, bounces;
    bool         has_plan[2], volley[2];
    float        timing_ms[2];   // ms from each player's planned contact (+ after it), if has_plan
} sim_snapshot_t;

// Steps of history kept: SWING_LATE_MS (200 ms = 12 steps at 60 Hz) plus a
// margin for a swing that took longer to arrive
#define SIM_HISTORY 24

typedef struct {
    game_state_t state;
    vec3_t   ball, vel;
    mover_t  players[2];
    point2_t targets[2];         // where each player is heading
    // The receiver's plan for the shot in flight (none for the hitter, or between points)
    bool     has_plan[2];
    contact_plan_t plans[2];
    int      points[2];
    int      server, last_hitter;
    int      last_winner;        // who won the last point (-1 before the first); for the HUD
    int      bounces;
    bool     cheered;
    double   time_ms, state_time_ms;
    // A player doesn't move before hold_until_ms (reaction delay) and stops
    // from stop_at_ms (split step, or the point is over)
    double   hold_until_ms[2], stop_at_ms[2];
    bool     recovering[2];      // just hit, jogging back toward the center
    bool     forehand[2];        // racket side: true = their right
    double   contact_at_ms[2];   // the receiver's planned contact
    double   last_hit_ms[2];     // -INFINITY before their first hit
    vec3_t   hit_ball[2];        // where the ball was when they last hit it (for the racket drawing)
    bool     volley_stroke[2];   // last plan was a volley: for the stroke and the recovery
    // A missed volley: the groundstroke chased while the volley window is still open
    bool     has_chase;
    contact_plan_t chase;
    double   chase_from_ms;
    float    serve_x;
    // When the receiver's hit window closed (INFINITY while it hasn't)
    double   gone_at_ms;
    // Where the ball is drawn: this far from the real ball at blend_from_ms,
    // shrinking to nothing over BALL_BLEND_MS (the serve toss moves the ball
    // at once; the drawing catches up). sim_ball_drawn().
    vec3_t   ball_lag;
    double   blend_from_ms;

    // The last SIM_HISTORY steps, newest at history[history_head]
    sim_snapshot_t history[SIM_HISTORY];
    int      history_head, history_n;

    // Each remote's racket stream, newest at racket[p][racket_head[p]]
    racket_sample_t racket[2][RACKET_HISTORY];
    int      racket_head[2], racket_n[2];
    // The planned contact whose shot the stream has decided (hit or miss)
    double   judged_contact_ms[2];
    sim_judge_t judge[2];        // debugging only
    // A return decided before the ball reached the racket, played when it
    // does (take_shot): its strength (0..1), direction (deg right) and kind
    bool     pending[2];
    float    pending_strength[2], pending_right_deg[2];
    bool     pending_volley[2];
    double   pending_contact_ms[2];  // the planned contact it's for

    game_event_t events[SIM_MAX_EVENTS];
    int      n_events;

    // isControlled(p): player p's remote is connected. Uncontrolled players
    // are the placeholder auto-player.
    bool   (*is_controlled)(int p);
    // Uniform in [0, 1)
    float  (*random)(void);

    path_t path;                 // scratch for predictions (too big for a stack)
} sim_t;

void sim_init(sim_t *s, bool (*is_controlled)(int p), float (*random)(void));
// Advance the game by one fixed step of DT
void sim_step(sim_t *s);
// A swing from player p's remote: strength (300..1500, from the peak
// acceleration) and gyro X at that peak (+ left, - right). age_ms is how long
// ago the peak was, in game time: the swing is judged against the ball as it
// was then (hit, early or late, and how far into the window, which steers the
// shot), and a hit sends the ball back from where it's drawn now. Also emits
// EV_SWING with the result. A swing doesn't serve (the button does), and while
// p's racket stream is live it's ignored (SWING_NO_BALL, no event): the stream
// judges.
swing_result_t sim_on_swing(sim_t *s, int p, float peak_dps, float aim_dps, float age_ms);
// A racket sample from player p's remote, in time order (older ones are
// dropped). While they arrive (sim_racket_live), player p's returns are judged
// from them, not from swing packets: game_const.h, "The racket stream".
void sim_on_racket(sim_t *s, int p, const racket_sample_t *r);
// Player p's racket stream has a sample from the last RACKET_LIVE_MS
bool sim_racket_live(const sim_t *s, int p);
// Where to draw the ball: the real ball, plus what's left of the serve toss's jump
vec3_t sim_ball_drawn(const sim_t *s);
// The serve button on player p's remote: serves, if it's their serve
void sim_on_button(sim_t *s, int p);
void sim_reset_score(sim_t *s);
// How far the ball is past player p's contact point (positive = behind them)
float sim_ball_past_line(const sim_t *s, int p);
// Player p's stroke clock: seconds from their planned contact while they're
// the receiver, or since their last hit. False if they haven't hit yet.
bool sim_swing_tau(const sim_t *s, int p, float *tau);
// Copy out and clear the events since the last call; returns how many
int sim_take_events(sim_t *s, game_event_t *out, int max);

#endif
// ################### END AI-GENERATED CODE ###################
