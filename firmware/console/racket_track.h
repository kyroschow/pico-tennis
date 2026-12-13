/**
 * ECE 5730 Final Project: the on-screen racket follows the remote (PLAN.md,
 * "Racket tracking", stage 1). Turns each remote's PKT_POSE orientation into
 * the racket's long axis and string normal in the game frame:
 *
 *   q_racket = Q_facing(p) * Q_yaw * q_remote * M_mount(p)
 *
 *  - M_mount: racket axes -> board axes (racket_mount.h).
 *  - q_remote: board -> the remote's world (z up, heading arbitrary).
 *  - Q_yaw: the heading correction. Holding the serve button 5 s with the
 *    racket's head pointed at the screen aligns it (racket_track_align):
 *    that direction becomes 0, toward the net.
 *    Gyro heading drifts with no magnetometer: align again when aim drifts.
 *  - Q_facing: player 2 faces -y, so turn their frame 180 degrees about z.
 *
 * It also decides how much of the racket comes from the remote (weight 0..1):
 * all of it while fresh poses with a measured gyro bias arrive; none (the auto
 * stroke) once they stop, with a 200 ms blend either way.
 *
 * Plain C, no SDK: runs on the console's core 1 and on the laptop (tests).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef RACKET_TRACK_H
#define RACKET_TRACK_H

#include <stdbool.h>
#include <stdint.h>
#include "quat.h"

typedef struct {
    // The latest pose from the remote
    bool     have_pose;
    quat_t   q_remote;
    uint16_t flags;          // POSE_* (remote/imu_filter.h)
    float    max_gyro_dps;
    uint32_t pose_rx_ms;     // console clock when it arrived

    quat_t   mount;          // racket -> board
    float    yaw;            // heading correction, radians about z
    float    weight;         // 0 = auto stroke .. 1 = the remote
} racket_track_t;

void racket_track_init(racket_track_t *t, quat_t mount);
// A new pose from player p's remote (PKT_POSE), received at now_ms
void racket_track_pose(racket_track_t *t, quat_t q_remote, uint16_t flags, float max_gyro_dps, uint32_t now_ms);
// Player p held the serve button ALIGN_PRESS_MS with the racket's head
// pointed at the screen: that direction becomes "toward the net". Refused
// unless the latest pose is live, still, and its long axis within
// ALIGN_LEVEL_DEG of level (the screen may be a little above or below).
typedef enum { ALIGN_OK, ALIGN_NO_POSE, ALIGN_MOVING, ALIGN_NOT_LEVEL } align_result_t;
#define ALIGN_LEVEL_DEG 45.0f
align_result_t racket_track_align(racket_track_t *t);
// Once a frame: advance the blend, and give the racket's
// long axis and string normal in the game frame (unit vectors; the long axis
// kept between 50 degrees below and 70 above horizontal). Returns the weight.
float racket_track_update(racket_track_t *t, int p, uint32_t now_ms, float dt_s, qvec_t *dir, qvec_t *normal);
// The racket's heading in the player's own frame, degrees (0 = toward the
// net, + = to their right), for the log
float racket_track_heading_deg(const racket_track_t *t);
// Where the strings face, in the player's own frame: degrees to their right
// of the net, for whichever face is toward the net (a backhand hits with the
// back). False if the face is tilted more than FACE_FLAT_DEG up or down, so
// its heading means little. From the latest pose, with the heading correction.
bool racket_track_face_deg(const racket_track_t *t, float *deg);

#endif
// ################### END AI-GENERATED CODE ###################
