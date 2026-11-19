/**
 * ECE 5730 Final Project: the game simulation. C port of web/src/game/sim.ts;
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
    game_event_t e = { type, player, false, 0, 0 };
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
    set_state(s, GS_SERVE_WAIT);
    int sv = s->server, r = 1 - sv;
    s->serve_x = -facing(sv) * SERVE_TARGET_X;   // into the diagonal box
    s->targets[sv] = serve_spot(sv);
    s->targets[r] = return_spot(r, s->serve_x);
    s->has_plan[0] = s->has_plan[1] = false;
    s->has_chase = false;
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
    s->vel = launch_velocity(s->ball, T, tx, ty);
    s->last_hitter = p;
    s->last_hit_ms[p] = s->time_ms;
    s->bounces = 0;
    s->has_chase = false;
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

static void serve(sim_t *s, int p)
{
    s->ball.x = s->players[p].x;
    s->ball.y = s->players[p].y;
    s->ball.z = 2.5f;   // top of the toss
    float ty = NET_Y + facing(p) * 0.8f * SERVICE_D;   // deep in the box past the net
    hit_ball(s, p, net_clearing_flight_time(s->ball, ty, SERVE_FLIGHT_S), s->serve_x, ty, true);
    emit_simple(s, EV_SERVE, p);
    set_state(s, GS_RALLY);
}

static void point_to(sim_t *s, int p)
{
    s->points[p]++;
    s->last_winner = p;
    s->cheered = false;
    set_state(s, GS_POINT_OVER);
    emit_simple(s, EV_POINT, p);
    // Both players pull up where they are
    s->stop_at_ms[0] = s->stop_at_ms[1] = s->time_ms;
    // TODO: tennis scoring (15/30/40, deuce, games, sets) and changing servers
}

void sim_on_swing(sim_t *s, int p, float peak_dps, float aim_dps)
{
    game_event_t e = { EV_SWING, p, false, peak_dps, aim_dps };
    emit(s, e);
    if (s->state == GS_SERVE_WAIT && p == s->server) {
        serve(s, p);
        return;
    }
    int receiver = 1 - s->last_hitter;
    if (s->state != GS_RALLY || p != receiver || !s->has_plan[p]) return;
    const contact_plan_t *plan = &s->plans[p];
    // A volley is hit before the bounce, a groundstroke after it
    if (s->bounces != (plan->volley ? 0 : 1)) return;

    float zone = plan->volley ? VOLLEY_HIT_ZONE_M : HIT_ZONE_M;
    float past = sim_ball_past_line(s, p);
    if (past < -zone || past > zone) return;   // missed the window

    // Strength sets depth and pace; the remote's twist (gyro X) the direction
    float speed = clampf((fabsf(peak_dps) - SWING_SLOW_DPS) / (SWING_FAST_DPS - SWING_SLOW_DPS), 0, 1);
    point2_t at = { s->ball.x, s->ball.y };
    hit_toward_opponent(s, p, speed, swing_aim_x(p, at, speed, aim_dps), plan->volley ? VOLLEY_PACE : 1);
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
        if (past > VOLLEY_HIT_ZONE_M) {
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
        } else if (past > HIT_ZONE_M) {
            point_to(s, s->last_hitter);   // the receiver let it go by
        }
    } else if (!s->has_plan[r] && past > HIT_ZONE_M) {
        // No plan (a missed volley with nothing to chase): the ball passed them
        point_to(s, s->last_hitter);
    }
}

void sim_step(sim_t *s)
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
        // Hold the ball beside the server (on their right) until they swing or press serve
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
        game_event_t e = { EV_BOUNCE, 0, fabsf(r.bounce_vz) > 0.5f, 0, 0 };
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
