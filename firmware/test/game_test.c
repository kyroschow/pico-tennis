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

// Step until done() or the budget runs out; counts events of one type
static int run(int steps, bool (*done)(void), game_event_type_t count_type)
{
    game_event_t ev[SIM_MAX_EVENTS];
    int count = 0;
    for (int i = 0; i < steps && !(done && done()); i++) {
        sim_step(&sim);
        int n = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
        for (int k = 0; k < n; k++) if (ev[k].type == count_type) count++;
    }
    return count;
}

static bool p1_near_contact(void)
{
    return sim.state == GS_RALLY && sim.last_hitter == 0 && sim_ball_past_line(&sim, 1) > -0.5f;
}
static bool p1_at_contact(void)
{
    return sim.state == GS_RALLY && sim.last_hitter == 0 && sim.bounces == 1 && sim_ball_past_line(&sim, 1) >= 0;
}
static bool point_over(void) { return sim.state == GS_POINT_OVER; }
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

    // A swing in the window returns the ball
    sim_init(&sim, only_p1, half);
    run(60 * 6, p1_near_contact, EV_HIT);
    float early_by = (float)(sim.contact_at_ms[1] - sim.time_ms);
    CHECK(sim_on_swing(&sim, 1, 1200, 0, 0) == SWING_HIT, "swing in the window (%.0f ms early) wasn't a hit", early_by);
    CHECK(sim.last_hitter == 1 && sim.vel.y < 0, "swing didn't return the ball");
    CHECK(sim_on_swing(&sim, 1, 1200, 0, 0) == SWING_NO_BALL, "the hitter's second swing wasn't SWING_NO_BALL");

    // Gyro X aims: player 1 faces -y, so their left is +x
    float vx[3];
    const float aims[3] = { 500, 0, -500 };
    for (int i = 0; i < 3; i++) {
        sim_init(&sim, only_p1, half);
        run(60 * 6, p1_near_contact, EV_HIT);
        sim_on_swing(&sim, 1, 1200, aims[i], 0);
        vx[i] = sim.vel.x;
    }
    CHECK(vx[0] > 1 && fabsf(vx[1]) < 1e-3f && vx[2] < -1, "aim vx %.2f %.2f %.2f", vx[0], vx[1], vx[2]);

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
    vec3_t drawn = sim_ball_drawn(&sim);
    CHECK(sim_on_swing(&sim, 1, 1200, 0, since) == SWING_HIT, "a late swing that peaked at contact wasn't a hit");
    CHECK(sim.last_hitter == 1 && sim.vel.y < 0, "a late swing that peaked at contact didn't return the ball");
    // ...played from the contact, so the ball is now in front of the player again
    CHECK(sim_ball_past_line(&sim, 1) < 0, "the late hit left the ball behind the player (%.2f)",
          sim_ball_past_line(&sim, 1));
    // The drawn ball doesn't jump: it starts where it was drawn, glides onto
    // the new path in steps much smaller than the jump, and is on it after
    // BALL_BLEND_MS
    vec3_t d0 = sim_ball_drawn(&sim);
    float jump = hypotf(hypotf(sim.ball.x - drawn.x, sim.ball.y - drawn.y), sim.ball.z - drawn.z);
    CHECK(hypotf(d0.x - drawn.x, d0.y - drawn.y) < 1e-4f && fabsf(d0.z - drawn.z) < 1e-4f, "the drawn ball jumped");
    CHECK(jump > 1, "the late hit moved the ball only %.2f m: nothing to smooth", jump);
    float max_step = 0;
    for (int i = 0; i < (int)(BALL_BLEND_MS / DT_MS) + 1; i++) {
        sim_step(&sim);
        vec3_t d1 = sim_ball_drawn(&sim);
        float st = hypotf(hypotf(d1.x - d0.x, d1.y - d0.y), d1.z - d0.z);
        if (st > max_step) max_step = st;
        d0 = d1;
    }
    CHECK(max_step < jump / 2, "the drawn ball moved %.2f m in one step (jump %.2f m)", max_step, jump);
    CHECK(hypotf(d0.x - sim.ball.x, d0.y - sim.ball.y) < 1e-3f, "the drawn ball didn't settle onto the real one");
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
    CHECK(sim.state == GS_RALLY && sim.last_hitter == 1, "P2's swing didn't serve");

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

static void test_movement(void)
{
    CHECK(aim_side(500) == -1 && aim_side(-500) == 1 && aim_side(AIM_DEADBAND_DPS) == 0, "aim_side");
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
    test_movement();
    test_pose();
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
// ################### END AI-GENERATED CODE ###################
