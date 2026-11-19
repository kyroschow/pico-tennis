// Court, physics and camera constants, ported from the original console
// firmware's game code (Hunter-Adams-RP2040-Demos repo:
// git show a593de2:Labs/Final_Tennis/console/console.c).
//
// World frame (meters, seconds): x across the court (+ right as seen from the
// camera), y along it from the near baseline (0) to the far baseline (COURT_L),
// z up from the court surface.

export const COURT_L = 23.77;
export const NET_Y = COURT_L / 2;
export const HALF_W_DOUBLES = 5.485;
export const HALF_W_SINGLES = 4.115;
export const SERVICE_D = 6.4;          // service line distance from the net
export const NET_H_CENTER = 0.914;
export const NET_H_POST = 1.07;
export const POST_X = HALF_W_DOUBLES + 0.914;

export const G = 9.81;
export const DT = 1 / 60;              // fixed simulation step
export const BALL_R = 0.033;
export const BOUNCE_COEF = 0.75;       // vertical speed kept on a bounce
export const BOUNCE_FRICTION = 0.9;    // horizontal speed kept on a bounce
export const NET_DAMPING = 0.2;        // speed kept when the ball hits the net

// Index 0 is player 1 (near side), index 1 is player 2 (far side).
// Each player's baseline. Players move freely in their half (movement.ts).
export const HIT_LINE_Y: readonly [number, number] = [0, COURT_L];

// Player movement (PLAN.md, "Player movement"). Players move themselves, as in
// Wii Tennis: the receiver runs to a planned contact point, the hitter recovers.
export const PLAYER_SPEED = 8;         // m/s, top speed
export const PLAYER_ACCEL = 25;        // m/s^2, speeding up and braking
export const REACTION_MS = 150;        // receiver waits this long after the opponent's hit
export const SPLIT_STEP_MS = 120;      // recovering player stops this long before the opponent's contact
export const REACH_MARGIN_S = 0.05;    // planned arrival this much before the ball, for the step-by-step braking
export const BODY_OFFSET_X = 1.2;      // ball is met this far from the body center: a racket's reach (pose.ts RACKET_REACH_M)
export const BODY_CENTER_H = 0.75;     // height of the body sphere's center, which the racket swings around
export const MIN_SIDE_OFFSET_M = 0.4;  // a high ball is still met at least this far to the side
// After hitting, a player jogs back toward the center line (x = 0), staying at
// the depth they hit from, until the split step
export const RECOVER_SPEED = 3;        // m/s
export const RECOVER_ACCEL = 8;        // m/s^2
export const SERVE_X = 0.6;            // server stands this far right of the center mark
export const SERVE_DEPTH_M = 0.3;      // ... and this far behind the baseline
export const SERVE_TARGET_X = 1.5;     // serves aim this far across, into the diagonal box
export const RETURN_DEPTH_M = 0.3;     // receiver's position behind the baseline for a serve
export const MAX_BACK_M = 0.5;         // furthest behind the baseline: players work from the baseline inward
export const MIN_NET_DIST_M = 3;       // groundstrokes are met no closer than this to the net
export const CONTACT_H = 0.8;          // ideal contact: where the ball first rises to this height after the bounce
export const MIN_CONTACT_H = 0.25;     // lowest contact height after the bounce

// Shot shape: swing force sets the depth, the timing angle sets the width
export const DEPTH_SOFT_M = 7;         // landing distance inside the opponent's baseline, slowest swing
export const DEPTH_HARD_M = 1.5;       // ... fastest swing
export const ANGLE_SHORTEN_M = 2;      // extra shortening at the widest aim
export const NET_CLEAR_M = 0.3;        // minimum clearance over the net
export const SERVE_FLIGHT_S = 0.9;

// Volleys (PLAN.md, "Stage 3: volleys"): meeting the ball before it bounces
export const VOLLEY_NET_DIST_M = 1.2;  // closest a volleyer gets to the net
export const MIN_VOLLEY_H = 0.4;       // hittable heights before the bounce; higher would be an overhead
export const MAX_VOLLEY_H = 2.0;
export const NET_PLAYER_M = SERVICE_D;  // inside the service line, a player volleys when they can
export const VOLLEY_HIT_ZONE_M = 2.5;  // hit window for a volley (the ball is faster before the bounce)
export const VOLLEY_PACE = 0.7;        // a volley's pace (not depth), as a fraction of the swing's
export const VOLLEY_READY_M = 3;       // where a volleyer recovers to, from the net

// Hit window: a swing counts while the ball is within this distance of the
// player's hitting line. Swinging while the ball is still in front is early.
export const HIT_ZONE_M = 1.5;
// Shot direction, from Patrick's hardware tests: gyro X at the swing's peak
// acceleration (the remote's aim_dps) beyond +/-AIM_DEADBAND_DPS sends the ball
// HIT_ANGLE_DEG to the player's left (+) or right (-); inside it, straight
export const AIM_DEADBAND_DPS = 100;
export const HIT_ANGLE_DEG = 30;
// Swing speed maps to the ball's flight time to its landing point
export const SWING_SLOW_DPS = 300;
export const SWING_FAST_DPS = 1500;
export const FLIGHT_SLOW_S = 1.4;
export const FLIGHT_FAST_S = 0.8;

export const POINT_PAUSE_MS = 1500;
export const AUTO_SERVE_MS = 1000;
export const CHEER_DELAY_MS = 400;

// Camera: behind the near player, tilted down. FOCAL is in pixels on the old
// 480-row VGA screen, which fixes the vertical field of view.
export const CAM_Y = -6;
export const CAM_Z = 7;
export const CAM_TILT_DEG = 35;
export const FOCAL_PX = 500;
export const VGA_ROWS = 480;
// The bottom of the view meets the ground ~3.9 m in front of the camera, so
// if the near player ever backs up past about -1.2 m the camera follows,
// keeping it this far behind them (smoothed with this time constant). With
// MAX_BACK_M at 0.5 m it stays put; it's there if MAX_BACK_M grows.
export const CAM_FOLLOW_M = 4.8;
export const CAM_FOLLOW_TAU_S = 0.35;
// The ball is drawn larger than life so it's visible at the far baseline
export const BALL_DRAW_R_M = 0.12;
