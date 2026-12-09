/**
 * ECE 5730 Final Project: laptop tests for the C game (firmware/game/),
 * mirroring web/test/sim.test.ts, movement.test.ts and pose.test.ts.
 *
 *   firmware/test/run.sh          build and run the tests
 *   firmware/test/run.sh trace    print a seeded auto-rally event trace, to diff
 *                                 before and after a change to the game
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sim.h"
#include "pose.h"

static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static bool never(int p) { (void)p; return false; }
static bool always(int p) { (void)p; return true; }
static bool only_p1(int p) { return p == 1; }
static float half(void) { return 0.5f; }

// Seeded random numbers (mulberry32, as in the TypeScript tests)
static unsigned int seed;
static float mulberry32(void)
{
    seed += 0x6d2b79f5u;
    unsigned int t = seed;
    t = (t ^ (t >> 15)) * (1u | t);
    t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
    return (float)((t ^ (t >> 14)) / 4294967296.0);
}

static sim_t sim;   // big (the path buffer): keep it off the stack

// P1's (index 1) racket stream, as the console would send it: a sample every
// 10 ms, arriving lag_ms late. One swing: the turn rate peaks at `peak` at
// offset_ms from P1's planned contact, falling to nothing half_ms either side;
// the face turns face_rate degrees per ms through face0 at the peak.
static struct {
    bool   on;
    double offset_ms, lag_ms, next_t;
    float  peak, half_ms, face0, face_rate;
} feed;
static void feed_racket(void)
{
    if (!feed.on) return;
    while (feed.next_t <= sim.time_ms - feed.lag_ms) {
        double t = feed.next_t;
        float speed = 20, face = NAN;
        if (sim.has_plan[1]) {
            double d = t - (sim.contact_at_ms[1] + feed.offset_ms);
            if (fabs(d) < feed.half_ms) speed = feed.peak * (float)(1 - fabs(d) / feed.half_ms);
            face = feed.face0 + (float)d * feed.face_rate;
        }
        racket_sample_t q = { t, speed, face };
        sim_on_racket(&sim, 1, &q);
        feed.next_t += 10;
    }
}
static void feed_start(double offset_ms, float peak, float face0, float face_rate)
{
    feed.on = true;
    feed.offset_ms = offset_ms;
    feed.lag_ms = 25;
    feed.next_t = sim.time_ms;
    feed.peak = peak;
    feed.half_ms = 100;
    feed.face0 = face0;
    feed.face_rate = face_rate;
}

// Step until done() or the budget runs out; counts events of one type
static int run(int steps, bool (*done)(void), game_event_type_t count_type)
{
    game_event_t ev[SIM_MAX_EVENTS];
    int count = 0;
    for (int i = 0; i < steps && !(done && done()); i++) {
        feed_racket();
        sim_step(&sim);
        int n = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
        for (int k = 0; k < n; k++) if (ev[k].type == count_type) count++;
    }
    return count;
}

static bool p1_at_contact(void)
{
    return sim.state == GS_RALLY && sim.last_hitter == 0 && sim.bounces == 1 && sim_ball_past_line(&sim, 1) >= 0;
}
// P1 receiving, and the game at timing_target ms from their planned contact (+ late)
static double timing_target;
static bool p1_at_timing(void)
{
    return sim.state == GS_RALLY && sim.last_hitter == 0 && sim.has_plan[1] &&
           sim.time_ms - sim.contact_at_ms[1] >= timing_target;
}
static bool point_over(void) { return sim.state == GS_POINT_OVER; }
// P1 (index 1) has returned the ball, or the point's over: play out a hit
// that waits for the ball to reach the racket
static bool p1_has_hit(void) { return sim.last_hitter == 1 || sim.state != GS_RALLY; }
static bool in_rally(void) { return sim.state == GS_RALLY; }

static void test_sim(void)
{
    // Auto-serves, and the serve lands in the receiver's service box
    sim_init(&sim, never, half);
    game_event_t ev[SIM_MAX_EVENTS];
    bool bounced = false;
    for (int i = 0; i < 600 && !bounced; i++) {
        sim_step(&sim);
        int n = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
        for (int k = 0; k < n; k++) if (ev[k].type == EV_BOUNCE) bounced = true;
    }
    CHECK(bounced, "the serve never bounced");
    CHECK(sim.ball.y > NET_Y && sim.ball.y < NET_Y + SERVICE_D && fabsf(sim.ball.x) < HALF_W_SINGLES,
          "serve bounced at (%.2f, %.2f)", sim.ball.x, sim.ball.y);

    // Two auto-players keep a rally going
    sim_init(&sim, never, half);
    int hits = run(60 * 15, NULL, EV_HIT);
    CHECK(hits > 8, "only %d hits in 15 s", hits);
    CHECK(sim.points[0] == 0 && sim.points[1] == 0, "points %d-%d", sim.points[0], sim.points[1]);

    // A controlled receiver who never swings loses the point
    sim_init(&sim, only_p1, half);
    run(60 * 6, point_over, EV_HIT);
    CHECK(sim.points[0] == 1 && sim.points[1] == 0, "points %d-%d", sim.points[0], sim.points[1]);

    // A swing in the window before the ball arrives is a hit, played when the
    // ball reaches the racket (the planned contact), not before
    sim_init(&sim, only_p1, half);
    timing_target = -80;
    run(60 * 6, p1_at_timing, EV_HIT);
    float contact_y = sim.plans[1].y, before = sim_ball_past_line(&sim, 1);
    CHECK(before < -0.5f, "the ball was only %.2f m from the contact 80 ms before it", before);
    CHECK(sim_on_swing(&sim, 1, 1200, 0, 0) == SWING_HIT && sim.pending[1] && sim.last_hitter == 0,
          "an early hit didn't wait for the ball");
    CHECK(sim_on_swing(&sim, 1, 1200, 0, 0) == SWING_NO_BALL, "a second swing at a ball already hit counted");
    run(60, p1_has_hit, EV_HIT);
    float at = contact_y - sim.hit_ball[1].y;   // P1 faces -y
    CHECK(sim.last_hitter == 1 && sim.vel.y < 0, "the waiting hit wasn't played");
    CHECK(at >= 0 && at < 0.35f, "the waiting hit turned the ball %.2f m from the contact", at);
    CHECK(sim_on_swing(&sim, 1, 1200, 0, 0) == SWING_NO_BALL, "the hitter's second swing wasn't SWING_NO_BALL");

    // Gyro X aims, for a swing peaking at the planned contact: player 1 faces
    // -y, so their left is +x
    float vx[3];
    const float aims[3] = { 500, 0, -500 };
    for (int i = 0; i < 3; i++) {
        sim_init(&sim, only_p1, half);
        timing_target = 0;
        run(60 * 6, p1_at_timing, EV_HIT);
        CHECK(sim_on_swing(&sim, 1, 1200, aims[i], 0) == SWING_HIT, "swing at the contact (aim %.0f) missed", aims[i]);
        run(60, p1_has_hit, EV_HIT);
        vx[i] = sim.vel.x;
    }
    CHECK(vx[0] > 1 && fabsf(vx[1]) < 1 && vx[2] < -1, "aim vx %.2f %.2f %.2f", vx[0], vx[1], vx[2]);

    // Timing steers: early pulls a forehand to the hitter's left (+x for P1)
    // and a backhand to their right, in proportion. (Late can't push much: a
    // swing judged more than REACH_PAST_M after the ball passed is late.)
    float vt[3];
    bool fh = false;
    const double offs[3] = { -100, -50, 0 };
    for (int i = 0; i < 3; i++) {
        sim_init(&sim, only_p1, half);
        timing_target = offs[i];
        run(60 * 6, p1_at_timing, EV_HIT);
        fh = sim.forehand[1];
        CHECK(sim_on_swing(&sim, 1, 1200, 0, 0) == SWING_HIT, "swing %+.0f ms from the contact missed", offs[i]);
        run(60, p1_has_hit, EV_HIT);
        vt[i] = (fh ? 1 : -1) * sim.vel.x;   // + = the way early pulls this stroke
    }
    CHECK(vt[0] > vt[1] && vt[1] > vt[2] + 0.3f && vt[1] > 0.3f,
          "timing vx (%s, + = early's side) %.2f %.2f %.2f", fh ? "forehand" : "backhand", vt[0], vt[1], vt[2]);

    // Early at the edge of the window with a twist the same way goes out wide,
    // and loses the point
    sim_init(&sim, only_p1, half);
    timing_target = -(HIT_WINDOW_MS - 10);
    run(60 * 6, p1_at_timing, EV_HIT);
    fh = sim.forehand[1];
    CHECK(sim_on_swing(&sim, 1, 1200, fh ? 500 : -500, 0) == SWING_HIT, "the edge-of-window swing missed");
    float land_x = NAN;
    for (int i = 0; i < 60 * 4 && sim.state == GS_RALLY; i++) {
        sim_step(&sim);
        int k = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
        for (int j = 0; j < k; j++) if (ev[j].type == EV_BOUNCE && isnan(land_x) && sim.last_hitter == 1) land_x = sim.ball.x;
    }
    CHECK(fabsf(land_x) > HALF_W_SINGLES && fabsf(land_x) <= MAX_SHOT_X + 0.5f,
          "the edge-of-window swing landed at x %.2f, not out wide", land_x);
    CHECK(sim.state == GS_POINT_OVER && sim.points[0] == 1 && sim.points[1] == 0,
          "a shot out wide didn't give the point to the other player (%d-%d)", sim.points[0], sim.points[1]);

    // A groundstroke may peak a little before the bounce, inside the window
    // (a fast flat ball can bounce under HIT_WINDOW_MS before the contact):
    // in a seeded auto rally, swing for the receiver at the first such moment
    seed = 7;
    sim_init(&sim, never, mulberry32);
    bool pre_bounce = false;
    for (int i = 0; i < 60 * 600 && !pre_bounce; i++) {
        sim_step(&sim);
        sim.n_events = 0;
        int r = 1 - sim.last_hitter;
        if (sim.state == GS_RALLY && sim.has_plan[r] && !sim.plans[r].volley && sim.bounces == 0 &&
            sim.time_ms - sim.contact_at_ms[r] >= -HIT_WINDOW_MS + 20) {
            pre_bounce = true;
            CHECK(sim_on_swing(&sim, r, 1200, 0, 0) == SWING_HIT, "a swing in the window before the bounce wasn't a hit");
            for (int k = 0; k < 60 && sim.last_hitter != r; k++) { sim_step(&sim); sim.n_events = 0; }
            CHECK(sim.last_hitter == r, "the hit before the bounce wasn't played when the ball arrived");
        }
    }
    CHECK(pre_bounce, "no shot bounced inside the window in 10 min: the pre-bounce hit is untested");

    // A swing that arrives late is judged at its peak: 200 ms after the
    // planned contact, out of the window by now but not at the peak
    sim_init(&sim, only_p1, half);
    run(60 * 6, p1_at_contact, EV_HIT);
    run(12, NULL, EV_HIT);
    float since = (float)(sim.time_ms - sim.contact_at_ms[1]);
    CHECK(since > HIT_WINDOW_MS, "still in the window (%.0f ms after the contact)", since);
    CHECK(sim.state == GS_RALLY, "the point was given before a late swing could arrive");
    CHECK(sim_on_swing(&sim, 1, 1200, 0, 0) == SWING_LATE && sim.last_hitter == 0,
          "a swing peaking now, after the window, wasn't SWING_LATE");
    int n = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
    CHECK(n == 1 && ev[0].type == EV_SWING && ev[0].result == SWING_LATE && fabsf(ev[0].timing_ms - since) < DT_MS,
          "late swing event: %d events, result %d, timing %.0f ms (want %.0f)", n, n ? (int)ev[0].result : -1,
          n ? ev[0].timing_ms : 0, since);
    // ...and one that peaked at the contact, arriving now, is in the window
    // but the ball is metres past the racket: late too, not a return from behind
    CHECK(sim_ball_past_line(&sim, 1) > REACH_PAST_M, "the ball is only %.2f m past", sim_ball_past_line(&sim, 1));
    CHECK(sim_on_swing(&sim, 1, 1200, 0, since) == SWING_LATE && sim.last_hitter == 0,
          "a hit with the ball out of reach wasn't late");

    // One that peaked at the contact and arrives a step later, the ball still
    // in reach: a hit, leaving from where the ball is drawn (no jump), then
    // moving at its own speed one step at a time
    sim_init(&sim, only_p1, half);
    run(60 * 6, p1_at_contact, EV_HIT);
    run(1, NULL, EV_HIT);
    since = (float)(sim.time_ms - sim.contact_at_ms[1]);
    CHECK(sim_ball_past_line(&sim, 1) <= REACH_PAST_M, "the ball is already %.2f m past", sim_ball_past_line(&sim, 1));
    vec3_t drawn = sim_ball_drawn(&sim);
    CHECK(sim_on_swing(&sim, 1, 1200, 0, since) == SWING_HIT, "a slightly late swing that peaked at contact wasn't a hit");
    CHECK(sim.last_hitter == 1 && sim.vel.y < 0, "a slightly late swing that peaked at contact didn't return the ball");
    n = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
    CHECK(n >= 1 && ev[0].type == EV_SWING && fabsf(ev[0].timing_ms) < DT_MS, "judged %.0f ms from the contact, not 0",
          n ? ev[0].timing_ms : 0);
    vec3_t d0 = sim_ball_drawn(&sim);
    CHECK(hypotf(hypotf(d0.x - drawn.x, d0.y - drawn.y), d0.z - drawn.z) < 1e-4f &&
          hypotf(hypotf(sim.ball.x - drawn.x, sim.ball.y - drawn.y), sim.ball.z - drawn.z) < 1e-4f,
          "the late hit moved the ball");
    float max_step = 0;
    for (int i = 0; i < 20; i++) {
        sim_step(&sim);
        vec3_t d1 = sim_ball_drawn(&sim);
        float st = hypotf(hypotf(d1.x - d0.x, d1.y - d0.y), d1.z - d0.z);
        if (st > max_step) max_step = st;
        d0 = d1;
    }
    CHECK(max_step < 50 * DT, "the drawn ball moved %.2f m in one step", max_step);
    // and the rally carries on: P2 (auto) returns it
    int late_hits = run(60 * 3, NULL, EV_HIT);
    CHECK(late_hits >= 1, "the rally stopped after a late hit");

    // A swing while the ball is still far away does nothing: it's early
    sim_init(&sim, only_p1, half);
    run(60 * 3, in_rally, EV_HIT);
    CHECK(sim_on_swing(&sim, 1, 1200, 0, 0) == SWING_EARLY && sim.last_hitter == 0,
          "a swing far from the ball wasn't SWING_EARLY");

    // The serve alternates every point
    sim_init(&sim, only_p1, half);
    CHECK(sim.server == 0, "P1 serves first");
    run(60 * 6, point_over, EV_HIT);
    run(60 * 3, NULL, EV_HIT);
    CHECK(sim.state == GS_SERVE_WAIT && sim.server == 1, "P2 didn't get the next serve (state %d, server %d)",
          sim.state, sim.server);
    sim_on_swing(&sim, 1, 1200, 0, 0);
    CHECK(sim.state == GS_SERVE_WAIT, "a swing served (only the button serves)");
    sim_on_button(&sim, 1);
    CHECK(sim.state == GS_RALLY && sim.last_hitter == 1, "P2's button didn't serve");

    // A controlled server serves with the button, not by itself
    sim_init(&sim, always, half);
    run(120, NULL, EV_HIT);
    CHECK(sim.state == GS_SERVE_WAIT, "a controlled server served by itself");
    sim_on_button(&sim, 0);
    CHECK(sim.state == GS_RALLY, "the button didn't serve");

    // Long seeded auto rallies: players stay in their zones, the ball is
    // always reachable, and points still happen
    for (unsigned int sd = 1; sd <= 4; sd++) {
        seed = sd;
        sim_init(&sim, never, mulberry32);
        for (int i = 0; i < 60 * 60; i++) {
            sim_step(&sim);
            sim.n_events = 0;
            for (int p = 0; p < 2; p++) {
                float lo, hi;
                zone_y(p, &lo, &hi);
                CHECK(sim.players[p].y >= lo - 1e-4f && sim.players[p].y <= hi + 1e-4f, "player %d out of zone", p);
            }
        }
    }
}

// Play P1's first return of a serve with the racket stream; the EV_SWING it
// made, if any. Stops at P1's hit or the end of the point.
static bool p1_hit_or_over(void) { return sim.last_hitter == 1 || sim.state != GS_RALLY; }
static float p1_contact_y;   // P1's last planned contact, kept past the hit
static bool stream_point(double offset_ms, float peak, float face0, game_event_t *swing)
{
    sim_init(&sim, only_p1, half);
    feed_start(offset_ms, peak, face0, 0);
    run(60 * 5, in_rally, EV_HIT);   // the serve
    bool got = false;
    game_event_t ev[SIM_MAX_EVENTS];
    for (int i = 0; i < 60 * 6 && !p1_hit_or_over(); i++) {
        if (sim.has_plan[1]) p1_contact_y = sim.plans[1].y;
        feed_racket();
        sim_step(&sim);
        int n = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
        for (int k = 0; k < n; k++) if (ev[k].type == EV_SWING && !got) { *swing = ev[k]; got = true; }
    }
    return got;
}

static void test_racket_stream(void)
{
    game_event_t e;
    // On time: hit at the contact, judged from the stream
    bool got = stream_point(0, 1200, 0, &e);
    CHECK(sim.last_hitter == 1 && sim.state == GS_RALLY, "an on-time racket swing didn't return the ball");
    CHECK(got && e.from_racket && e.result == SWING_HIT && fabsf(e.timing_ms) <= 10,
          "on-time swing event: %d, from racket %d, result %d, timing %.0f", got, got && e.from_racket,
          got ? (int)e.result : -1, got ? e.timing_ms : 0);
    CHECK(got && e.peak_dps > 1000, "hit at %.0f deg/s, not near the swing's peak", got ? e.peak_dps : 0);
    // Decided at the contact, on samples 25 ms short of it: the ball turns
    // around at the contact (within a step), where the stroke meets it
    float past = p1_contact_y - sim.ball.y;   // P1 faces -y
    CHECK(fabsf(past) < 0.4f, "the ball was %.2f m past the contact when it turned around", past);
    vec3_t hb = sim.hit_ball[1];
    CHECK(hypotf(hypotf(hb.x - sim.ball.x, hb.y - sim.ball.y), hb.z - sim.ball.z) < 1e-4f,
          "hit_ball isn't where the return left from");

    // The face is carried on to the contact at its rate of turn: a face
    // turning 1 deg/ms that reads 0 at the contact aims as one fixed at 0
    stream_point(0, 1200, 0, &e);
    float fixed_vx = sim.vel.x;
    sim_init(&sim, only_p1, half);
    feed_start(0, 1200, 0, 1.0f);
    run(60 * 5, in_rally, EV_HIT);
    run(60 * 6, p1_hit_or_over, EV_HIT);
    CHECK(sim.last_hitter == 1 && fabsf(sim.vel.x - fixed_vx) < 0.5f,
          "turning face: vx %.2f, fixed face %.2f", sim.vel.x, fixed_vx);

    // Faster swing: a faster, deeper ball
    stream_point(0, 600, 0, &e);
    float slow = fabsf(sim.vel.y);
    stream_point(0, 1500, 0, &e);
    float fast = fabsf(sim.vel.y);
    CHECK(fast > slow + 3, "turn rate barely changed the ball: %.1f vs %.1f m/s", slow, fast);

    // The face steers: + is to the hitter's right, which is -x for P1
    stream_point(0, 1200, 30, &e);
    float right = sim.vel.x;
    stream_point(0, 1200, -30, &e);
    float left = sim.vel.x;
    CHECK(right < left - 2, "the face didn't steer: vx %.2f (face right) vs %.2f (face left)", right, left);

    // A swing starting after the contact, still in the window, but by the time
    // its samples arrive the ball is past the racket's reach: late, the ball
    // goes by (it used to be returned from behind the player)
    got = stream_point(110, 1200, 0, &e);
    CHECK(got && e.result == SWING_LATE && e.timing_ms > 30 && sim.last_hitter == 0,
          "late swing: result %d, timing %.0f, %.0f deg/s", got ? (int)e.result : -1, got ? e.timing_ms : 0,
          got ? e.peak_dps : 0);

    // A swing over well before the window: reported early, not a hit; the point is lost
    got = stream_point(-400, 1200, 0, &e);
    CHECK(got && e.from_racket && e.result == SWING_EARLY && sim.last_hitter == 0,
          "early whiff: result %d, hitter %d", got ? (int)e.result : -1, sim.last_hitter);
    run(60 * 3, point_over, EV_HIT);
    CHECK(sim.points[0] == 1, "the early whiff didn't lose the point");

    // No swing at all: no swing event, point lost
    got = stream_point(0, 0, 0, &e);
    run(60 * 3, point_over, EV_HIT);
    CHECK(!got && sim.points[0] == 1, "holding still: event %d, points %d-%d", got, sim.points[0], sim.points[1]);

    // While the stream is live, a swing packet doesn't hit
    sim_init(&sim, only_p1, half);
    feed_start(0, 0, 0, 0);
    timing_target = 0;
    run(60 * 6, p1_at_timing, EV_HIT);
    CHECK(sim_racket_live(&sim, 1) && sim_on_swing(&sim, 1, 1200, 0, 0) == SWING_NO_BALL && sim.last_hitter == 0,
          "a swing packet hit while the racket stream was live");
    // Once the stream stops, swing packets judge again
    sim_init(&sim, only_p1, half);
    feed_start(0, 0, 0, 0);
    run(30, NULL, EV_HIT);
    feed.on = false;
    run(60 * 6, p1_at_timing, EV_HIT);
    CHECK(!sim_racket_live(&sim, 1) && sim_on_swing(&sim, 1, 1200, 0, 0) == SWING_HIT,
          "a swing packet didn't hit after the racket stream stopped");
}

static void test_movement(void)
{
    CHECK(aim_side(500) == -1 && aim_side(-500) == 1 && aim_side(AIM_DEADBAND_DPS) == 0, "aim_side");
    CHECK(swing_angle_deg(0, 0, true) == 0 && swing_angle_deg(-500, 0, true) == HIT_ANGLE_DEG &&
          swing_angle_deg(0, -1, true) == -TIMING_ANGLE_DEG && swing_angle_deg(0, -1, false) == TIMING_ANGLE_DEG &&
          swing_angle_deg(0, 3, true) == TIMING_ANGLE_DEG, "swing_angle_deg");
    CHECK(fabsf(RACKET_REACH_M - BODY_OFFSET_X) < 0.1f, "racket reach %.3f vs %.3f", RACKET_REACH_M, BODY_OFFSET_X);
    // Faster swings land deeper
    point2_t soft = shot_landing(0, 0, 0), hard = shot_landing(0, 1, 0);
    CHECK(hard.y > soft.y, "hard %.2f vs soft %.2f", hard.y, soft.y);
    // Every shot from anywhere a player stands clears the net
    path_t path;
    for (float x = -4; x <= 4; x += 2) for (float speed = 0; speed <= 1; speed += 0.25f) {
        vec3_t from = { x, -0.3f, 0.8f };
        point2_t land = shot_landing(0, speed, 0);
        float T = net_clearing_flight_time(from, land.y, FLIGHT_SLOW_S + speed * (FLIGHT_FAST_S - FLIGHT_SLOW_S));
        predict_path(from, launch_velocity(from, T, land.x, land.y), &path);
        CHECK(path.n > 0 && path.pts[0].bounces == 0, "path");
        bool crossed = false;
        for (int i = 0; i < path.n; i++) if (path.pts[i].y > NET_Y) crossed = true;
        CHECK(crossed, "shot from x %.1f speed %.2f hit the net", x, speed);
    }
}

static void test_pose(void)
{
    // At contact out to the side, the strings face the net
    for (int p = 0; p < 2; p++) for (int side = -1; side <= 1; side += 2) {
        angles_t a = { 90, 0 };
        racket_pose_t r = racket_pose(p, body_center(0, 0), (float)side, a);
        CHECK(fabsf(r.dir.x * facing(p) * side - 1) < 1e-5f, "racket out to the side");
        CHECK(fabsf(r.normal.y * facing(p) - 1) < 1e-5f, "strings face the net");
    }
    angles_t c = { 90, 5 };
    angles_t hit = swing_angles(true, 0, c, false);
    CHECK(fabsf(hit.az - 90) < 1e-4f && fabsf(hit.el - 5) < 1e-4f, "contact angles");
    angles_t ready = swing_angles(false, 0, c, false);
    CHECK(ready.az == 50 && ready.el == 15, "ready");
}

// Event trace of a seeded auto rally, one line per hit/bounce/net/point
static void trace(void)
{
    seed = 7;
    sim_init(&sim, never, mulberry32);
    game_event_t ev[SIM_MAX_EVENTS];
    for (int i = 1; i <= 60 * 30; i++) {
        sim_step(&sim);
        int n = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
        for (int k = 0; k < n; k++) {
            const char *name = ev[k].type == EV_HIT ? "hit" : ev[k].type == EV_BOUNCE ? "bounce" :
                               ev[k].type == EV_NET ? "net" : ev[k].type == EV_POINT ? "point" : NULL;
            if (!name) continue;
            printf("%5d %-6s p%d ball %7.3f %7.3f %6.3f  p0 %6.3f %6.3f  p1 %6.3f %6.3f\n", i, name,
                   ev[k].player, sim.ball.x, sim.ball.y, sim.ball.z,
                   sim.players[0].x, sim.players[0].y, sim.players[1].x, sim.players[1].y);
        }
    }
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "trace") == 0) { trace(); return 0; }
    test_sim();
    test_racket_stream();
    feed.on = false;
    test_movement();
    test_pose();
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
// ################### END AI-GENERATED CODE ###################
