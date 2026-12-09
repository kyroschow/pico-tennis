/**
 * ECE 5730 Final Project: the game simulation. Ported from the web app's sim.ts;
 * see sim.h.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19, porting web/src/game/sim.ts (also AI-generated) to C. The
TypeScript started as a port of the original console firmware's game logic
(physics_step(), on_swing(), hit_ball(), serve(), point_to()).
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include <string.h>
#include "sim.h"

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static point2_t pos_of(const mover_t *m) { point2_t r = { m->x, m->y }; return r; }

static void emit(sim_t *s, game_event_t e)
{
    if (s->n_events < SIM_MAX_EVENTS) s->events[s->n_events++] = e;
}

static void emit_simple(sim_t *s, game_event_type_t type, int player)
{
    game_event_t e = { type, player, false, 0, 0, SWING_NO_BALL, 0, false, NAN };
    emit(s, e);
}

static void set_state(sim_t *s, game_state_t st)
{
    s->state = st;
    s->state_time_ms = s->time_ms;
}

// Server to the serving spot, receiver to the return position
static void enter_serve_wait(sim_t *s)
{
    s->pending[0] = s->pending[1] = false;
    set_state(s, GS_SERVE_WAIT);
    int sv = s->server, r = 1 - sv;
    s->serve_x = -facing(sv) * SERVE_TARGET_X;   // into the diagonal box
    s->targets[sv] = serve_spot(sv);
    s->targets[r] = return_spot(r, s->serve_x);
    s->has_plan[0] = s->has_plan[1] = false;
    s->has_chase = false;
    s->gone_at_ms = INFINITY;
    for (int p = 0; p < 2; p++) {
        s->recovering[p] = false;
        s->forehand[p] = true;
        s->volley_stroke[p] = false;
        s->hold_until_ms[p] = s->time_ms;
        s->stop_at_ms[p] = INFINITY;
    }
}

void sim_init(sim_t *s, bool (*is_controlled)(int p), float (*random)(void))
{
    memset(s, 0, sizeof(*s));
    s->is_controlled = is_controlled;
    s->random = random;
    s->state = GS_SERVE_WAIT;
    s->ball.z = 1;
    point2_t sp = serve_spot(0), rp = return_spot(1, -SERVE_TARGET_X);
    s->players[0].x = sp.x; s->players[0].y = sp.y;
    s->players[1].x = rp.x; s->players[1].y = rp.y;
    s->targets[0] = sp;
    s->targets[1] = rp;
    s->last_hit_ms[0] = s->last_hit_ms[1] = -INFINITY;
    s->last_winner = -1;
    enter_serve_wait(s);
}

void sim_reset_score(sim_t *s)
{
    s->points[0] = s->points[1] = 0;
    enter_serve_wait(s);
}

float sim_ball_past_line(const sim_t *s, int p)
{
    float line = s->has_plan[p] ? s->plans[p].y : HIT_LINE_Y(p);
    return facing(p) * (line - s->ball.y);
}

bool sim_swing_tau(const sim_t *s, int p, float *tau)
{
    if (s->has_plan[p]) { *tau = (float)((s->time_ms - s->contact_at_ms[p]) / 1000.0); return true; }
    if (s->last_hit_ms[p] > -INFINITY) { *tau = (float)((s->time_ms - s->last_hit_ms[p]) / 1000.0); return true; }
    return false;
}

int sim_take_events(sim_t *s, game_event_t *out, int max)
{
    int n = s->n_events < max ? s->n_events : max;
    memcpy(out, s->events, n * sizeof(game_event_t));
    s->n_events = 0;
    return n;
}

// Launch the ball from where it is so it lands at (tx, ty) after T seconds,
// then plan both players' movement for this shot. A serve can't be volleyed.
static void hit_ball(sim_t *s, int p, float T, float tx, float ty, bool is_serve)
{
    s->pending[0] = s->pending[1] = false;
    s->vel = launch_velocity(s->ball, T, tx, ty);
    s->hit_ball[p] = s->ball;
    s->last_hitter = p;
    s->last_hit_ms[p] = s->time_ms;
    s->bounces = 0;
    s->has_chase = false;
    s->gone_at_ms = INFINITY;
    emit_simple(s, EV_HIT, p);

    // Receiver: wait the reaction delay, then run to the contact point. They
    // may still be jogging from their own recovery, so plan from where they'll
    // come to rest.
    int r = 1 - p;
    point2_t from = rest_point(&s->players[r], PLAYER_ACCEL);
    predict_path(s->ball, s->vel, &s->path);
    contact_plan_t plan;
    bool has = plan_contact(&s->path, r, from, REACTION_MS / 1000.0f, !is_serve, MAX_BOOST, &plan);
    bool hitter_volleyed = s->has_plan[p] && s->plans[p].volley;
    s->has_plan[r] = has;
    if (has) s->plans[r] = plan;
    s->has_plan[p] = false;
    if (has) s->targets[r] = plan.stand;
    s->hold_until_ms[r] = s->time_ms + REACTION_MS;
    s->stop_at_ms[r] = INFINITY;
    s->recovering[r] = false;
    if (has) {
        s->forehand[r] = plan.forehand;
        s->volley_stroke[r] = plan.volley;
        s->contact_at_ms[r] = s->time_ms + plan.t * 1000.0;
    }

    // Hitter: jog toward the center line at the depth they hit from (after a
    // volley, to the net position), and split-step before the opponent's contact
    s->targets[p] = recovery_position(p, pos_of(&s->players[p]), hitter_volleyed);
    s->recovering[p] = true;
    s->hold_until_ms[p] = s->time_ms;
    s->stop_at_ms[p] = has ? s->time_ms + plan.t * 1000.0 - SPLIT_STEP_MS : INFINITY;
}

// A shot from player p: speed (0..1) sets the depth and pace, aim_x the
// width. pace (VOLLEY_PACE for a volley) scales the pace only.
static void hit_toward_opponent(sim_t *s, int p, float speed, float aim_x, float pace)
{
    point2_t land = shot_landing(p, speed, aim_x);
    float T = net_clearing_flight_time(s->ball, land.y,
        FLIGHT_SLOW_S + clampf(speed * pace, 0, 1) * (FLIGHT_FAST_S - FLIGHT_SLOW_S));
    hit_ball(s, p, T, land.x, land.y, false);
}

// From now, draw the ball moving smoothly from where it's drawn to where it is
// (the serve toss)
static void blend_from(sim_t *s, vec3_t drawn)
{
    s->ball_lag.x = drawn.x - s->ball.x;
    s->ball_lag.y = drawn.y - s->ball.y;
    s->ball_lag.z = drawn.z - s->ball.z;
    s->blend_from_ms = s->time_ms;
}

vec3_t sim_ball_drawn(const sim_t *s)
{
    double u = (s->time_ms - s->blend_from_ms) / BALL_BLEND_MS;
    if (!(u >= 0 && u < 1)) return s->ball;
    // Smoothstep: eases out of the old path and onto the new one
    float k = (float)(1 - u * u * (3 - 2 * u));
    vec3_t b = { s->ball.x + k * s->ball_lag.x, s->ball.y + k * s->ball_lag.y, s->ball.z + k * s->ball_lag.z };
    return b;
}

static void serve(sim_t *s, int p)
{
    vec3_t drawn = sim_ball_drawn(s);
    s->ball.x = s->players[p].x;
    s->ball.y = s->players[p].y;
    s->ball.z = 2.5f;   // top of the toss
    float ty = NET_Y + facing(p) * 0.8f * SERVICE_D;   // deep in the box past the net
    hit_ball(s, p, net_clearing_flight_time(s->ball, ty, SERVE_FLIGHT_S), s->serve_x, ty, true);
    blend_from(s, drawn);   // the toss: up from beside the server
    emit_simple(s, EV_SERVE, p);
    set_state(s, GS_RALLY);
}

static void point_to(sim_t *s, int p)
{
    s->pending[0] = s->pending[1] = false;
    s->points[p]++;
    s->last_winner = p;
    s->cheered = false;
    set_state(s, GS_POINT_OVER);
    emit_simple(s, EV_POINT, p);
    // Both players pull up where they are
    s->stop_at_ms[0] = s->stop_at_ms[1] = s->time_ms;
    // TODO: tennis scoring (15/30/40, deuce, games, sets). Until there are
    // games, the serve alternates every point (sim_step).
}

// The snapshot from about age_ms ago (the oldest kept if it's older than that)
static const sim_snapshot_t *snapshot_at(const sim_t *s, float age_ms)
{
    double t = s->time_ms - (age_ms > 0 ? age_ms : 0) + DT_MS / 2;
    int i = s->history_head;
    for (int k = 0; k < s->history_n - 1 && s->history[i].time_ms > t; k++)
        i = (i + SIM_HISTORY - 1) % SIM_HISTORY;
    return &s->history[i];
}

static void record_snapshot(sim_t *s)
{
    s->history_head = (s->history_head + 1) % SIM_HISTORY;
    if (s->history_n < SIM_HISTORY) s->history_n++;
    sim_snapshot_t *h = &s->history[s->history_head];
    h->time_ms = s->time_ms;
    h->state = s->state;
    h->ball = s->ball;
    h->last_hitter = s->last_hitter;
    h->bounces = s->bounces;
    for (int p = 0; p < 2; p++) {
        h->has_plan[p] = s->has_plan[p];
        h->volley[p] = s->has_plan[p] && s->plans[p].volley;
        h->timing_ms[p] = s->has_plan[p] ? (float)(s->time_ms - s->contact_at_ms[p]) : 0;
    }
}

// The receiver let the ball go by: their hit window has closed, and has been
// closed for SWING_LATE_MS, so no swing still on its way can have been in time
static bool ball_gone(sim_t *s, bool window_closed)
{
    if (!window_closed) return false;
    if (s->gone_at_ms > s->time_ms) s->gone_at_ms = s->time_ms;
    return s->time_ms - s->gone_at_ms >= SWING_LATE_MS;
}

// Judge a swing by player p that peaked (or, from the racket stream, hit)
// age_ms ago against the game as it was then: the same rally (no hit since),
// p the receiver, and the moment within their window around the planned
// contact. Sets e->result and e->timing_ms; *timing is the moment's offset
// from the window's center as a fraction of the window (-1 early edge .. +1
// late edge). A groundstroke may be hit a little before the bounce.
static void judge(sim_t *s, int p, float age_ms, game_event_t *e, float *timing, bool *volley)
{
    const sim_snapshot_t *h = NULL;
    if (s->state == GS_RALLY && s->history_n > 0) {
        h = snapshot_at(s, age_ms);
        if (h->state != GS_RALLY || h->last_hitter != s->last_hitter || p != 1 - h->last_hitter || !h->has_plan[p])
            h = NULL;
    }
    *volley = h && h->volley[p];
    *timing = 0;
    e->result = SWING_NO_BALL;
    if (!h) return;
    e->timing_ms = h->timing_ms[p];
    float window = *volley ? VOLLEY_HIT_WINDOW_MS : HIT_WINDOW_MS;
    *timing = (float)((e->timing_ms - HIT_WINDOW_CENTER_MS) / window);
    // A volley is hit before the bounce
    if (*volley && h->bounces != 0) e->result = SWING_LATE;
    else if (!*volley && h->bounces > 1) e->result = SWING_LATE;
    else if (*timing < -1) e->result = SWING_EARLY;
    else if (*timing > 1) e->result = SWING_LATE;
    else e->result = SWING_HIT;
}

// Player p returns the ball: strength (0..1) sets depth and pace, right_deg
// the direction. It leaves from where the ball is drawn now, so it turns
// around where the player sees it. (Playing it from where the ball was at the
// swing's moment and fast-forwarding made it jump by the ball's speed both
// ways times the swing's delay, about 2 m for 60 ms.)
static void return_shot(sim_t *s, int p, float strength, float right_deg, bool volley)
{
    s->ball = sim_ball_drawn(s);
    s->ball_lag.x = s->ball_lag.y = s->ball_lag.z = 0;
    point2_t at = { s->ball.x, s->ball.y };
    float aim_x = swing_aim_x(p, at, strength, right_deg);
    // For the debugging record (judge): where it leaves from and goes
    sim_judge_t *j = &s->judge[p];
    j->shot_ms = s->time_ms;
    j->ball = s->ball;
    j->past_m = s->has_plan[p] ? facing(p) * (s->plans[p].y - s->ball.y) : NAN;
    j->strength = strength;
    j->right_deg = right_deg;
    point2_t land = shot_landing(p, strength, aim_x);
    j->land_x = land.x;
    j->land_y = land.y;
    hit_toward_opponent(s, p, strength, aim_x, volley ? VOLLEY_PACE : 1);
}

// Start player p's judging record (sim_judge_t)
static void judge_begin(sim_t *s, int p, bool from_racket, bool predicted, double moment_ms, float speed_dps,
                        float face_deg)
{
    sim_judge_t *j = &s->judge[p];
    memset(j, 0, sizeof(*j));
    j->valid = true;
    j->at_ms = s->time_ms;
    j->from_racket = from_racket;
    j->predicted = predicted;
    j->moment_ms = moment_ms;
    j->contact_ms = s->has_plan[p] ? s->contact_at_ms[p] : NAN;
    j->speed_dps = speed_dps;
    j->face_deg = face_deg;
    j->past_m = j->land_x = j->land_y = j->right_deg = NAN;
    j->shot_ms = NAN;
}

// Whether a swing judged a hit can still reach the ball: not once it's more
// than REACH_PAST_M past the planned contact (then it's late)
static bool in_reach(const sim_t *s, int p)
{
    return !s->has_plan[p] || sim_ball_past_line(s, p) <= REACH_PAST_M;
}

// Play player p's return where the racket meets the ball: now, if the ball has
// reached the planned contact; else when it does (receiver_step)
static void take_shot(sim_t *s, int p, float strength, float right_deg, bool volley)
{
    if (s->has_plan[p] && sim_ball_past_line(s, p) < 0) {
        s->pending[p] = true;
        s->pending_strength[p] = strength;
        s->pending_right_deg[p] = right_deg;
        s->pending_volley[p] = volley;
        s->pending_contact_ms[p] = s->contact_at_ms[p];
        return;
    }
    return_shot(s, p, strength, right_deg, volley);
}

swing_result_t sim_on_swing(sim_t *s, int p, float peak_dps, float aim_dps, float age_ms)
{
    game_event_t e = { EV_SWING, p, false, peak_dps, aim_dps, SWING_NO_BALL, 0, false, NAN };
    // Only the button serves (sim_on_button). The racket stream judges this
    // player's shots while it's live.
    if (sim_racket_live(s, p)) return SWING_NO_BALL;
    // Already swung at this ball (a hit waiting for it): ignore the follow-through
    if (s->pending[p]) return SWING_NO_BALL;
    float timing;
    bool volley;
    judge(s, p, age_ms, &e, &timing, &volley);
    if (e.result == SWING_HIT && !in_reach(s, p)) e.result = SWING_LATE;   // the ball's gone past the racket
    emit(s, e);
    if (e.result != SWING_NO_BALL) {
        judge_begin(s, p, false, false, s->time_ms - age_ms, peak_dps, NAN);
        s->judge[p].result = e.result;
        s->judge[p].timing_ms = e.timing_ms;
    }
    if (e.result != SWING_HIT) return e.result;
    // Strength sets depth and pace; the twist (gyro X) and the timing the direction
    float strength = clampf((fabsf(peak_dps) - SWING_SLOW_DPS) / (SWING_FAST_DPS - SWING_SLOW_DPS), 0, 1);
    float right = swing_angle_deg(aim_dps, timing, s->forehand[p]);
    s->judge[p].timing_term_deg = swing_angle_deg(0, timing, s->forehand[p]);
    s->judge[p].face_term_deg = right - s->judge[p].timing_term_deg;   // the twist, here
    take_shot(s, p, strength, right, volley);
    return e.result;
}

// ---------------------------------------------------------------- racket stream

void sim_on_racket(sim_t *s, int p, const racket_sample_t *r)
{
    if (s->racket_n[p] > 0 && r->t_ms <= s->racket[p][s->racket_head[p]].t_ms) return;
    s->racket_head[p] = (s->racket_head[p] + 1) % RACKET_HISTORY;
    s->racket[p][s->racket_head[p]] = *r;
    if (s->racket_n[p] < RACKET_HISTORY) s->racket_n[p]++;
}

// The most the face is carried on when predicting it at the contact
#define PREDICT_MAX_TURN_DEG 30.0f
// ...and the turn rate at most this (the gyro's full scale)
#define PREDICT_MAX_DPS 2000.0f

// Player p's k-th newest racket sample (0 = the newest)
static const racket_sample_t *racket_at(const sim_t *s, int p, int k)
{
    return &s->racket[p][(s->racket_head[p] - k + RACKET_HISTORY) % RACKET_HISTORY];
}

bool sim_racket_live(const sim_t *s, int p)
{
    return s->racket_n[p] > 0 && s->time_ms - racket_at(s, p, 0)->t_ms < RACKET_LIVE_MS;
}

// No racket sample in player r's window was fast enough. If they swung just
// outside it, say so (EV_SWING, early or late); if they didn't swing, nothing.
static void racket_whiff(sim_t *s, int r, double c, double window)
{
    const racket_sample_t *early = NULL, *late = NULL;
    for (int k = 0; k < s->racket_n[r]; k++) {
        const racket_sample_t *q = racket_at(s, r, k);
        if (q->speed_dps < HIT_MIN_DPS) continue;
        if (q->t_ms > c + window) late = q;                                   // ends at the first after it
        else if (q->t_ms < c - window && q->t_ms >= c - window - WHIFF_REPORT_MS && !early) early = q;   // the last before it
    }
    const racket_sample_t *q = early && late ? ((c - window) - early->t_ms < late->t_ms - (c + window) ? early : late)
                                             : (early ? early : late);
    if (!q) return;
    game_event_t e = { EV_SWING, r, false, q->speed_dps, 0, q == early ? SWING_EARLY : SWING_LATE,
                       (float)(q->t_ms - s->contact_at_ms[r]), true, q->face_deg };
    emit(s, e);
    judge_begin(s, r, true, false, q->t_ms, q->speed_dps, q->face_deg);
    s->judge[r].result = e.result;
    s->judge[r].timing_ms = e.timing_ms;
}

// Judge receiver r's shot from their racket stream, once the samples reach
// past the planned contact. The hit is at the sample nearest the contact
// (the window's center) at which the racket turns at least HIT_MIN_DPS: the
// last one up to it, else the first after it, within the window.
static void racket_judge(sim_t *s, int r)
{
    if (!s->has_plan[r] || s->judged_contact_ms[r] == s->contact_at_ms[r]) return;
    double window = s->plans[r].volley ? VOLLEY_HIT_WINDOW_MS : HIT_WINDOW_MS;
    double c = s->contact_at_ms[r] + HIT_WINDOW_CENTER_MS;
    int n = s->racket_n[r];
    double newest = racket_at(s, r, 0)->t_ms;
    // Decide at the contact, on the samples so far (they arrive ~10-30 ms
    // late: waiting for one past the contact let the ball fly on ~1 m), if
    // they reach within RACKET_PREDICT_MS of it; else once they pass it
    bool at_contact = s->time_ms >= c && newest < c && newest >= c - RACKET_PREDICT_MS;
    if (newest < c && !at_contact) return;

    const racket_sample_t *hit = NULL;
    for (int k = 0; k < n && !hit; k++) {
        const racket_sample_t *q = racket_at(s, r, k);
        if (q->t_ms < c - window) break;
        if (q->t_ms <= c && q->speed_dps >= HIT_MIN_DPS) hit = q;
    }
    racket_sample_t predicted;
    if (hit && at_contact && hit == racket_at(s, r, 0)) {
        // Still swinging at the latest sample: hit at the contact, with the
        // turn rate and the face carried on at their last rates of change
        predicted = *hit;
        predicted.t_ms = c;
        const racket_sample_t *prev = n > 1 ? racket_at(s, r, 1) : NULL;
        if (prev && hit->t_ms > prev->t_ms) {
            float dt = (float)(c - hit->t_ms), span = (float)(hit->t_ms - prev->t_ms);
            predicted.speed_dps = clampf(hit->speed_dps + (hit->speed_dps - prev->speed_dps) / span * dt,
                                         HIT_MIN_DPS, PREDICT_MAX_DPS);
            if (!isnan(hit->face_deg) && !isnan(prev->face_deg))
                predicted.face_deg += clampf((hit->face_deg - prev->face_deg) / span * dt, -PREDICT_MAX_TURN_DEG,
                                             PREDICT_MAX_TURN_DEG);
        }
        hit = &predicted;
    }
    if (!hit && at_contact) return;   // not swinging yet: wait for a late swing
    for (int k = n - 1; k >= 0 && !hit; k--) {
        const racket_sample_t *q = racket_at(s, r, k);
        if (q->t_ms > c && q->t_ms <= c + window && q->speed_dps >= HIT_MIN_DPS) hit = q;
    }
    if (!hit && newest < c + window) return;   // a late swing may still come
    s->judged_contact_ms[r] = s->contact_at_ms[r];
    if (!hit) {
        racket_whiff(s, r, c, window);
        return;
    }

    game_event_t e = { EV_SWING, r, false, hit->speed_dps, 0, SWING_NO_BALL, 0, true, hit->face_deg };
    float timing;
    bool volley;
    judge(s, r, (float)(s->time_ms - hit->t_ms), &e, &timing, &volley);
    if (e.result == SWING_HIT && !in_reach(s, r)) e.result = SWING_LATE;   // the ball's gone past the racket
    emit(s, e);
    judge_begin(s, r, true, hit == &predicted, hit->t_ms, hit->speed_dps, hit->face_deg);
    s->judge[r].result = e.result;
    s->judge[r].timing_ms = e.timing_ms;
    if (e.result != SWING_HIT) return;
    float strength = clampf((hit->speed_dps - RACKET_SLOW_DPS) / (RACKET_FAST_DPS - RACKET_SLOW_DPS), 0, 1);
    // Where the strings face, and (a little) how early or late: early pulls a
    // forehand to the hitter's left and a backhand to their right
    float pull = clampf(timing, -1, 1) * RACKET_TIMING_ANGLE_DEG;
    float timing_term = s->forehand[r] ? pull : -pull;
    float face_term = 0;
    if (!isnan(hit->face_deg)) {
        float u = clampf(hit->face_deg, -FACE_MAX_DEG, FACE_MAX_DEG) / FACE_MAX_DEG;
        face_term = FACE_AIM_GAIN * FACE_MAX_DEG * (FACE_CURVE_K * u + (1 - FACE_CURVE_K) * u * u * u);
    }
    s->judge[r].timing_term_deg = timing_term;
    s->judge[r].face_term_deg = face_term;
    take_shot(s, r, strength, timing_term + face_term, volley);
}

void sim_on_button(sim_t *s, int p)
{
    if (s->state == GS_SERVE_WAIT && p == s->server) serve(s, p);
}

// The receiver's side of the step: the auto-player's return, a missed volley
// turning into a chase, and a ball let go by
static void receiver_step(sim_t *s)
{
    int r = 1 - s->last_hitter;
    float past = sim_ball_past_line(s, r);
    bool autoplay = !s->is_controlled(r);
    // A return decided early: play it when the ball reaches the racket (the
    // planned contact), unless the plan has changed since
    if (s->pending[r]) {
        if (!s->has_plan[r] || s->contact_at_ms[r] != s->pending_contact_ms[r]) {
            s->pending[r] = false;
        } else if (past >= 0) {
            s->pending[r] = false;
            return_shot(s, r, s->pending_strength[r], s->pending_right_deg[r], s->pending_volley[r]);
            return;
        } else {
            return;   // on its way to the racket
        }
    }
    if (!autoplay && sim_racket_live(s, r)) {
        racket_judge(s, r);
        if (s->last_hitter == r) return;   // returned
    }

    if (s->has_plan[r] && s->plans[r].volley) {
        if (s->bounces == 0 && past >= 0 && autoplay) {
            // PLACEHOLDER: no live input for this player, so volley the ball back automatically
            float speed = s->random();
            hit_toward_opponent(s, r, speed, -2.5f + 5 * s->random(), VOLLEY_PACE);
            return;
        }
        if (past >= 0 && !s->has_chase) {
            // Past the volley point and not hit: chase the groundstroke now,
            // while still taking a late volley until the window closes. No
            // reaction delay and no sprint.
            predict_path(s->ball, s->vel, &s->path);
            s->has_chase = plan_groundstroke(&s->path, r, rest_point(&s->players[r], PLAYER_ACCEL), 0, 1,
                                             &s->chase);
            s->chase_from_ms = s->time_ms;
            if (s->has_chase && s->chase.reachable) {
                s->targets[r] = s->chase.stand;
                s->hold_until_ms[r] = s->time_ms;
            }
        }
        if (s->time_ms - s->contact_at_ms[r] - HIT_WINDOW_CENTER_MS > VOLLEY_HIT_WINDOW_MS) {
            // Volley window closed: play the chase if it's reachable, else let it go
            bool ok = s->has_chase && s->chase.reachable;
            s->has_plan[r] = ok;
            if (ok) {
                s->plans[r] = s->chase;
                s->forehand[r] = s->chase.forehand;
                s->volley_stroke[r] = false;
                s->contact_at_ms[r] = s->chase_from_ms + s->chase.t * 1000.0;
            }
            s->has_chase = false;
        }
        return;
    }

    if (s->has_plan[r] && s->bounces == 1) {
        if (autoplay && past >= 0) {
            // PLACEHOLDER: no live input for this player, so return the ball automatically
            float speed = s->random();
            hit_toward_opponent(s, r, speed, -2.5f + 5 * s->random(), 1);
        } else if (ball_gone(s, s->time_ms - s->contact_at_ms[r] - HIT_WINDOW_CENTER_MS > HIT_WINDOW_MS)) {
            point_to(s, s->last_hitter);   // the receiver let it go by
        }
    } else if (!s->has_plan[r] && ball_gone(s, past > HIT_ZONE_M)) {
        // No plan (a missed volley with nothing to chase): the ball passed them
        point_to(s, s->last_hitter);
    }
}

static void step(sim_t *s);

void sim_step(sim_t *s)
{
    step(s);
    record_snapshot(s);
}

static void step(sim_t *s)
{
    s->time_ms += DT_MS;
    double t = s->time_ms - s->state_time_ms;

    for (int p = 0; p < 2; p++) {
        bool go = s->time_ms >= s->hold_until_ms[p] && s->time_ms < s->stop_at_ms[p];
        // Recovering after a hit: a jog. Otherwise full speed, and a receiver
        // whose plan needs a sprint gets it for this shot only.
        float boost = s->has_plan[p] ? s->plans[p].boost : 1;
        float vmax = s->recovering[p] ? RECOVER_SPEED : PLAYER_SPEED * boost;
        float amax = s->recovering[p] ? RECOVER_ACCEL : PLAYER_ACCEL * boost;
        move_toward(&s->players[p], p, s->targets[p].x, s->targets[p].y, go, vmax, amax);
    }

    if (s->state == GS_SERVE_WAIT) {
        // Hold the ball beside the server (on their right) until they press serve
        const mover_t *sv = &s->players[s->server];
        s->ball.x = sv->x + 0.4f * facing(s->server);
        s->ball.y = sv->y;
        s->ball.z = 1;
        s->vel.x = s->vel.y = s->vel.z = 0;
        // Without a live input, serve automatically once at the serving spot
        point2_t spot = s->targets[s->server];
        bool ready = hypotf(sv->x - spot.x, sv->y - spot.y) < 0.2f || t > 3 * AUTO_SERVE_MS;
        if (!s->is_controlled(s->server) && t > AUTO_SERVE_MS && ready) serve(s, s->server);
        return;
    }

    if (s->state == GS_POINT_OVER) {
        if (!s->cheered && t > CHEER_DELAY_MS) {
            emit_simple(s, EV_CHEER, 0);
            s->cheered = true;
        }
        if (t > POINT_PAUSE_MS) {
            s->server = 1 - s->server;
            enter_serve_wait(s);
            return;
        }
    }

    // Ballistic flight. The ball keeps moving after a point so it rolls out.
    ball_step_t r = step_ball(&s->ball, &s->vel);
    if (r.net) {
        emit_simple(s, EV_NET, 0);
        if (s->state == GS_RALLY) point_to(s, 1 - s->last_hitter);
    }
    if (r.bounced) {
        game_event_t e = { EV_BOUNCE, 0, fabsf(r.bounce_vz) > 0.5f, 0, 0, SWING_NO_BALL, 0, false, NAN };
        emit(s, e);
        if (s->state == GS_RALLY) {
            int receiver = 1 - s->last_hitter;
            s->bounces++;
            if (s->bounces == 1) {
                // First bounce must land in the receiver's half, inside the singles lines
                const vec3_t *b = &s->ball;
                bool in_half = receiver == 0 ? (b->y >= 0 && b->y < NET_Y) : (b->y > NET_Y && b->y <= COURT_L);
                if (!in_half || fabsf(b->x) > HALF_W_SINGLES) point_to(s, receiver);
            } else {
                point_to(s, s->last_hitter);   // double bounce
            }
        }
    }

    if (s->state == GS_RALLY) receiver_step(s);
}
// ################### END AI-GENERATED CODE ###################
