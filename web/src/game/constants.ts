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
// Each player hits from their own baseline and stands half a meter behind it.
export const HIT_LINE_Y: readonly [number, number] = [0, COURT_L];
export const STAND_OFFSET_Y: readonly [number, number] = [-0.5, 0.5];
export const PLAYER_SPEED = 6;         // m/s, players auto-move toward the ball, as in Wii Tennis

// Hit window: a swing counts while the ball is within this distance of the
// player's hitting line. Swinging while the ball is still in front is early.
export const HIT_ZONE_M = 1.5;
// Early/late timing moves the aim point sideways by up to this much
export const AIM_SPREAD_M = 3.5;
// Swing speed maps to the ball's flight time to its landing point
export const SWING_SLOW_DPS = 300;
export const SWING_FAST_DPS = 1500;
export const FLIGHT_SLOW_S = 1.4;
export const FLIGHT_FAST_S = 0.8;
// Flight time for placeholder auto-returns (players without a remote)
export const FLIGHT_AUTO_S = 1.1;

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
// The ball is drawn larger than life so it's visible at the far baseline
export const BALL_DRAW_R_M = 0.12;
