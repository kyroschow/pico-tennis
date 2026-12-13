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
#include "racket_mount.h"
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

    // Turned right 40 degrees: the heading reads 40
    racket_track_init(&t, quat_identity());
    run(&t, 0, 0.3f, turned_right(40), LIVE, &d, &n);
    CHECK(fabsf(racket_track_heading_deg(&t) - 40) < 0.5f, "heading %.1f", racket_track_heading_deg(&t));
    CHECK(d.x > 0.5f, "turned right but dir.x %.2f", d.x);

    float fd;
    // Align: the head pointed 25 degrees right of the screen, still. The
    // heading then reads 0.
    racket_track_init(&t, quat_identity());
    run(&t, 0, 0.3f, turned_right(25), LIVE, &d, &n);
    CHECK(fabsf(racket_track_heading_deg(&t) - 25) < 0.5f, "heading before align %.1f", racket_track_heading_deg(&t));
    CHECK(racket_track_align(&t) == ALIGN_MOVING, "aligned while moving");
    run(&t, 0, 0.05f, turned_right(25), LIVE | POSE_STILL, &d, &n);
    CHECK(racket_track_align(&t) == ALIGN_OK, "didn't align pointed at the screen and still");
    CHECK(fabsf(racket_track_heading_deg(&t)) < 0.5f, "heading after align %.1f", racket_track_heading_deg(&t));
    // ...and the same turn afterwards reads as the same heading change
    run(&t, 0, 0.05f, turned_right(25 + 30), LIVE | POSE_STILL, &d, &n);
    CHECK(fabsf(racket_track_heading_deg(&t) - 30) < 0.5f, "heading after a 30 degree turn %.1f",
          racket_track_heading_deg(&t));
    // Heading 160 degrees off (the remote powered up facing away): corrected
    // in full, not to 180 off
    racket_track_init(&t, quat_identity());
    run(&t, 0, 0.3f, turned_right(160), LIVE | POSE_STILL, &d, &n);
    CHECK(racket_track_align(&t) == ALIGN_OK && fabsf(racket_track_heading_deg(&t)) < 0.5f,
          "160 degrees off: heading after align %.1f", racket_track_heading_deg(&t));
    run(&t, 0, 0.05f, turned_right(160), LIVE | POSE_STILL, &d, &n);
    CHECK(d.y > 0.99f, "160 degrees off: after align points (%.2f %.2f %.2f)", d.x, d.y, d.z);
    // Pointed 30 degrees up (a screen above): aligns; upright: refused, heading unchanged
    racket_track_init(&t, quat_identity());
    run(&t, 0, 0.3f, quat_mul(turned_right(20), quat_from_axis_angle(1, 0, 0, 30 * DEG)), LIVE | POSE_STILL, &d, &n);
    CHECK(racket_track_align(&t) == ALIGN_OK && fabsf(racket_track_heading_deg(&t)) < 0.5f,
          "pointed up 30: heading after align %.1f", racket_track_heading_deg(&t));
    quat_t upright = quat_from_axis_angle(1, 0, 0, 90 * DEG);
    racket_track_init(&t, quat_identity());
    run(&t, 0, 0.3f, quat_mul(turned_right(40), upright), LIVE | POSE_STILL, &d, &n);
    float before = racket_track_heading_deg(&t);
    CHECK(racket_track_align(&t) == ALIGN_NOT_LEVEL && racket_track_heading_deg(&t) == before,
          "aligned a racket held upright");
    // No pose: refused
    racket_track_init(&t, quat_identity());
    CHECK(racket_track_align(&t) == ALIGN_NO_POSE, "aligned with no pose");

    // Held still, turned away from the screen: the heading stays where it is
    // (no leak back toward the screen)
    racket_track_init(&t, quat_identity());
    run(&t, 0, 9.0f, turned_right(80), LIVE | POSE_STILL, &d, &n);
    CHECK(fabsf(racket_track_heading_deg(&t) - 80) < 0.5f, "heading moved to %.1f while still",
          racket_track_heading_deg(&t));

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

    // The face: flat (identity, strings up) has no heading; stood up facing
    // the net it's 0; turned 30 degrees right it's +30; the back face toward
    // the net (a backhand) reads the same way
    float face;
    racket_track_init(&t, quat_identity());
    run(&t, 0, 0.1f, quat_identity(), LIVE, &d, &n);
    CHECK(!racket_track_face_deg(&t, &face), "a flat face had a heading (%.1f)", face);
    quat_t up = quat_from_axis_angle(1, 0, 0, -90 * DEG);   // face normal z -> +y
    run(&t, 0, 0.1f, up, LIVE, &d, &n);
    CHECK(racket_track_face_deg(&t, &face) && fabsf(face) < 0.5f, "face to the net reads %.1f", face);
    run(&t, 0, 0.1f, quat_mul(turned_right(30), up), LIVE, &d, &n);
    CHECK(racket_track_face_deg(&t, &face) && fabsf(face - 30) < 0.5f, "face turned right reads %.1f", face);
    run(&t, 0, 0.1f, quat_mul(turned_right(30 + 180), up), LIVE, &d, &n);
    CHECK(racket_track_face_deg(&t, &face) && fabsf(face - 30) < 0.5f, "back face turned right reads %.1f", face);

    // The remotes' mount (racket_mount.h): board +x toward the head, +z out
    // of the front face, +y across. Held upright, front face to the screen
    // (board x -> up, y -> right, z -> toward the net): the racket points up,
    // the face reads 0, and it doesn't align (not pointed at the screen).
    quat_t mount_p1 = RACKET_MOUNT_P1;
    quat_t held_up = { -0.5f, 0.5f, 0.5f, 0.5f };
    racket_track_init(&t, mount_p1);
    run(&t, 0, 0.3f, held_up, LIVE | POSE_STILL, &d, &n);
    CHECK(fabsf(d.z - sinf(70 * DEG)) < 1e-3f && racket_track_face_deg(&t, &fd) && fabsf(fd) < 0.5f &&
          racket_track_align(&t) == ALIGN_NOT_LEVEL,
          "mounted remote upright: dir (%.2f %.2f %.2f), face %.1f", d.x, d.y, d.z, fd);
    // ...and tipped forward to point at the screen: the front face turns down
    quat_t tipped = quat_mul(quat_from_axis_angle(1, 0, 0, -90 * DEG), held_up);
    run(&t, 0, 0.1f, tipped, LIVE, &d, &n);
    CHECK(fabsf(d.y - 1) < 1e-3f && fabsf(n.z + 1) < 1e-3f, "mounted remote tipped: dir (%.2f %.2f %.2f) normal z %.2f",
          d.x, d.y, d.z, n.z);
    run(&t, 0, 0.1f, tipped, LIVE | POSE_STILL, &d, &n);
    CHECK(racket_track_align(&t) == ALIGN_OK && fabsf(racket_track_heading_deg(&t)) < 0.5f,
          "mounted remote pointed at the screen: align, heading %.1f", racket_track_heading_deg(&t));

    printf("racket_track: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
// ################### END AI-GENERATED CODE ###################
