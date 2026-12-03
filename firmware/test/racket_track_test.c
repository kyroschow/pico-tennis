/**
 * ECE 5730 Final Project: laptop tests for the console's racket tracking
 * (console/racket_track.c).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include <stdio.h>
#include "racket_track.h"
#include "tennis_net.h"

static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

#define DEG ((float)M_PI / 180.0f)
#define LIVE (POSE_BIAS_VALID)
#define FRAME_S (1.0f / 60)

static uint32_t now = 1000;

// Run frames for `seconds`, feeding the same pose each frame
static float run(racket_track_t *t, int p, float seconds, quat_t q, uint16_t flags, qvec_t *d, qvec_t *n)
{
    float w = 0;
    for (float s = 0; s < seconds; s += FRAME_S) {
        now += 17;
        racket_track_pose(t, q, flags, 0, now);
        w = racket_track_update(t, p, now, FRAME_S, d, n);
    }
    return w;
}

// The remote turned to the player's right by `deg` (heading +deg)
static quat_t turned_right(float deg) { return quat_from_axis_angle(0, 0, 1, -deg * DEG); }

int main(void)
{
    racket_track_t t;
    qvec_t d, n;

    // Identity mount and pose: the racket points toward the net, face to the
    // net, for player 1 (+y) and player 2 (-y); the blend ramps in over 0.2 s
    for (int p = 0; p < 2; p++) {
        racket_track_init(&t, quat_identity());
        float w = run(&t, p, 0.1f, quat_identity(), LIVE, &d, &n);
        CHECK(w > 0.3f && w < 0.7f, "half-way blend %.2f", w);
        w = run(&t, p, 0.2f, quat_identity(), LIVE, &d, &n);
        float f = p == 0 ? 1 : -1;
        CHECK(w == 1 && fabsf(d.y - f) < 1e-4f && fabsf(n.z - 1) < 1e-4f, "p%d dir (%.2f %.2f %.2f) w %.2f",
              p, d.x, d.y, d.z, w);
    }

    // No measured bias yet: stays on the auto stroke
    racket_track_init(&t, quat_identity());
    CHECK(run(&t, 0, 0.5f, quat_identity(), 0, &d, &n) == 0, "blended in without a bias");

    // Turned right 40 degrees, then serve: the heading snaps back to 0
    racket_track_init(&t, quat_identity());
    run(&t, 0, 0.3f, turned_right(40), LIVE, &d, &n);
    CHECK(fabsf(racket_track_heading_deg(&t) - 40) < 0.5f, "heading %.1f", racket_track_heading_deg(&t));
    CHECK(d.x > 0.5f, "turned right but dir.x %.2f", d.x);
    racket_track_snap(&t);
    run(&t, 0, 0.05f, turned_right(40), LIVE, &d, &n);
    CHECK(fabsf(racket_track_heading_deg(&t)) < 0.5f && fabsf(d.x) < 0.01f, "after snap %.1f", racket_track_heading_deg(&t));

    // Held still, a heading leaks back to the net (3 time constants, 5%)...
    racket_track_init(&t, quat_identity());
    run(&t, 0, 9.0f, turned_right(30), LIVE | POSE_STILL, &d, &n);
    CHECK(fabsf(racket_track_heading_deg(&t)) < 2, "leak left %.1f deg", racket_track_heading_deg(&t));
    // ...but not during a swing
    racket_track_init(&t, quat_identity());
    run(&t, 0, 3.0f, turned_right(30), LIVE | POSE_STILL | POSE_SWING_ACTIVE, &d, &n);
    CHECK(fabsf(racket_track_heading_deg(&t) - 30) < 0.5f, "leaked in a swing: %.1f", racket_track_heading_deg(&t));

    // Poses stop: back to the auto stroke within the blend time after the timeout
    racket_track_init(&t, quat_identity());
    run(&t, 0, 0.5f, quat_identity(), LIVE, &d, &n);
    float w = 1;
    for (int i = 0; i < 40; i++) { now += 17; w = racket_track_update(&t, 0, now, FRAME_S, &d, &n); }
    CHECK(w == 0, "still %.2f after 0.68 s without poses", w);

    // Pointing at the floor is kept at 50 degrees down, face still at right angles
    racket_track_init(&t, quat_identity());
    run(&t, 0, 0.3f, quat_from_axis_angle(1, 0, 0, -80 * DEG), LIVE, &d, &n);
    float dot = d.x * n.x + d.y * n.y + d.z * n.z;
    CHECK(fabsf(d.z + sinf(50 * DEG)) < 1e-3f && d.y > 0 && fabsf(dot) < 1e-4f, "clamped dir (%.2f %.2f %.2f)", d.x, d.y, d.z);
    // ...and high is kept at 70 up
    run(&t, 0, 0.1f, quat_from_axis_angle(1, 0, 0, 85 * DEG), LIVE, &d, &n);
    CHECK(fabsf(d.z - sinf(70 * DEG)) < 1e-3f && d.y > 0, "clamped high (%.2f %.2f %.2f)", d.x, d.y, d.z);

    // The mount: a board mounted with its x along the handle
    racket_track_init(&t, quat_from_axis_angle(0, 0, 1, -90 * DEG));   // racket y -> board x
    run(&t, 0, 0.3f, turned_right(-90), LIVE, &d, &n);                 // board x turned to face the net
    CHECK(fabsf(d.y - 1) < 1e-3f, "mounted dir (%.2f %.2f %.2f)", d.x, d.y, d.z);

    printf("racket_track: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
// ################### END AI-GENERATED CODE ###################
