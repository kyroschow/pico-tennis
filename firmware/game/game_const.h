/**
 * ECE 5730 Final Project: court, physics and gameplay constants.
 *
 * Ported from the web app's constants.ts (the web app was removed on
 * 2026-12-03; it is in git history). The game runs in the world frame
 * (meters, seconds): x across the court (+ right as seen from the camera),
 * y along it from the near baseline (0) to the far baseline (COURT_L), z up.
 * Index 0 is player 1 (near side), index 1 is player 2 (far side).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19, porting web/src/game/constants.ts (also AI-generated) to C.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef GAME_CONST_H
#define GAME_CONST_H

#define COURT_L         23.77f
#define NET_Y           (COURT_L / 2)
#define HALF_W_DOUBLES  5.485f
#define HALF_W_SINGLES  4.115f
#define SERVICE_D       6.4f      // service line distance from the net
#define NET_H_CENTER    0.914f
#define NET_H_POST      1.07f
#define POST_X          (HALF_W_DOUBLES + 0.914f)

#define G               9.81f
#define DT              (1.0f / 60.0f)  // fixed simulation step
#define DT_MS           (1000.0 / 60.0)
#define BALL_R          0.033f
#define BOUNCE_COEF     0.75f     // vertical speed kept on a bounce
#define BOUNCE_FRICTION 0.9f      // horizontal speed kept on a bounce
#define NET_DAMPING     0.2f      // speed kept when the ball hits the net

// Each player's baseline
#define HIT_LINE_Y(p)   ((p) == 0 ? 0.0f : COURT_L)

// Player movement (PLAN.md, "Player movement"). Players move themselves, as in
// Wii Tennis: the receiver runs to a planned contact point, the hitter recovers.
#define PLAYER_SPEED      8.0f    // m/s, top speed
#define PLAYER_ACCEL      25.0f   // m/s^2, speeding up and braking
#define REACTION_MS       150     // receiver waits this long after the opponent's hit
#define SPLIT_STEP_MS     120     // recovering player stops this long before the opponent's contact
#define REACH_MARGIN_S    0.05f   // planned arrival this much before the ball
#define BODY_OFFSET_X     1.2f    // ball is met this far from the body center (pose.h RACKET_REACH_M)
#define BODY_CENTER_H     0.75f   // height of the body sphere's center, which the racket swings around
#define MIN_SIDE_OFFSET_M 0.4f    // a high ball is still met at least this far to the side
// After hitting, a player jogs back toward the center line, at the depth they hit from
#define RECOVER_SPEED     3.0f
#define RECOVER_ACCEL     8.0f
#define SERVE_X           0.6f    // server stands this far right of the center mark
#define SERVE_DEPTH_M     0.3f    // ... and this far behind the baseline
#define SERVE_TARGET_X    1.5f    // serves aim this far across, into the diagonal box
#define RETURN_DEPTH_M    0.3f    // receiver's position behind the baseline for a serve
#define MAX_BACK_M        0.5f    // furthest behind the baseline
#define MIN_NET_DIST_M    3.0f    // groundstrokes are met no closer than this to the net
#define CONTACT_H         0.8f    // ideal contact: where the ball first rises to this height after the bounce
#define MIN_CONTACT_H     0.25f   // lowest contact height after the bounce

// Shot shape: swing strength sets the depth, gyro X the direction
#define DEPTH_SOFT_M      7.0f    // landing distance inside the opponent's baseline, slowest swing
#define DEPTH_HARD_M      1.5f    // ... fastest swing
#define ANGLE_SHORTEN_M   2.0f    // extra shortening at the widest aim
#define NET_CLEAR_M       0.3f    // minimum clearance over the net
#define SERVE_FLIGHT_S    0.9f

// Volleys (PLAN.md, "Stage 3: volleys")
#define VOLLEY_NET_DIST_M 1.2f    // closest a volleyer gets to the net
#define MIN_VOLLEY_H      0.4f
#define MAX_VOLLEY_H      2.0f
#define NET_PLAYER_M      SERVICE_D  // inside the service line, a player volleys when they can
#define VOLLEY_HIT_ZONE_M 2.5f    // hit window for a volley
#define VOLLEY_PACE       0.7f    // a volley's pace (not depth), as a fraction of the swing's
#define VOLLEY_READY_M    3.0f    // where a volleyer recovers to, from the net

// Hit window: a swing counts while the ball is within this distance of the
// player's contact point
#define HIT_ZONE_M        1.5f
// A remote sends its swing when the swing ends, up to ~250 ms after the peak
// (the moment that counts), so the game judges a swing against where the ball
// was at the peak. It keeps this much ball history for that, and waits this
// long after the ball leaves the hit window before giving the point away.
#define SWING_LATE_MS     300.0
// Shot direction (Patrick's hardware tests): gyro X at the swing's peak
// acceleration beyond +/-AIM_DEADBAND_DPS sends the ball HIT_ANGLE_DEG to the
// player's left (+) or right (-); inside it, straight
#define AIM_DEADBAND_DPS  100.0f
#define HIT_ANGLE_DEG     30.0f
// Swing strength maps to the ball's flight time to its landing point
#define SWING_SLOW_DPS    300.0f
#define SWING_FAST_DPS    1500.0f
#define FLIGHT_SLOW_S     1.4f
#define FLIGHT_FAST_S     0.8f

#define POINT_PAUSE_MS    1500
#define AUTO_SERVE_MS     1000
#define CHEER_DELAY_MS    400

// Sprint: most a plan may multiply speed and acceleration by, and the search step
#define MAX_BOOST         2.0f
#define BOOST_STEP        0.1f

#endif
// ################### END AI-GENERATED CODE ###################
