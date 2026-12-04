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
    EV_SWING,   // every swing, hit or miss: player, peak_dps, aim_dps
    EV_HIT,     // player
    EV_SERVE,   // player
    EV_BOUNCE,  // loud
    EV_NET,
    EV_POINT,   // player = winner
    EV_CHEER,
} game_event_type_t;

typedef struct {
    game_event_type_t type;
    int   player;
    bool  loud;
    float peak_dps, aim_dps;
} game_event_t;

#define SIM_MAX_EVENTS 16

// The game as it was after one step, enough to judge a swing that arrives late
typedef struct {
    double       time_ms;
    game_state_t state;
    vec3_t       ball;
    int          last_hitter, bounces;
    bool         has_plan[2], volley[2];
    float        past[2];        // sim_ball_past_line() for each player
} sim_snapshot_t;

// Steps of history kept: SWING_LATE_MS (300 ms = 18 steps at 60 Hz) plus a margin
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
    bool     volley_stroke[2];   // last plan was a volley: for the stroke and the recovery
    // A missed volley: the groundstroke chased while the volley window is still open
    bool     has_chase;
    contact_plan_t chase;
    double   chase_from_ms;
    float    serve_x;
    // When the ball left the receiver's hit window (INFINITY while it hasn't)
    double   gone_at_ms;

    // The last SIM_HISTORY steps, newest at history[history_head]
    sim_snapshot_t history[SIM_HISTORY];
    int      history_head, history_n;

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
// was then, and a hit is played from there and fast-forwarded to now.
void sim_on_swing(sim_t *s, int p, float peak_dps, float aim_dps, float age_ms);
// The serve button on player p's remote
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
