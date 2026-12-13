/**
 * ECE 5730 Final Project: draws the game on VGA. See render.h.
 *
 * A perspective camera behind the near baseline (the original console's
 * view), as the former web app's Three.js scene did: it eases back if the near player
 * backs up, and tilts up so the far player's head stays on screen. Objects
 * are drawn back to front (painter's algorithm): court, shadows, everything
 * beyond the net, the net, everything in front of it, then the HUD.
 *
 * The driver's drawHLine()/fillTri() don't clip negative coordinates, so the
 * filled shapes here go through clipped scanline fills (fill_convex(),
 * fill_circle()).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19, following web/src/scene/ (also AI-generated) and the drawing
code of the original console (draw_court(), draw_net(), draw_ball()).
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "VGA/vga16_graphics_v3.h"
#include "pose.h"
#include "render.h"

#define SCREEN_W  640
#define SCREEN_H  480
#define SCREEN_CX 320
#define SCREEN_CY 240

// Camera: behind the near player, tilted down. FOCAL is in pixels.
#define CAM_Y            (-6.0f)
#define CAM_Z            7.0f
// 30 degrees (the web view used 35) centers the court on the 480 rows: at 35
// it sat high, with the far baseline under the score box and the bottom
// ~110 rows empty
#define CAM_TILT_DEG     30.0f
#define FOCAL            500.0f
// If the near player backs up past about -1.2 m, the camera follows, keeping
// this far behind them (with MAX_BACK_M at 0.5 m it stays put)
#define CAM_FOLLOW_M     4.8f
#define CAM_FOLLOW_TAU_S 0.35f
// Height kept in view above the far player's feet: head and a raised racket
#define FAR_HEAD_M       2.1f
// The racket changes sides (forehand/backhand) with this time constant
#define GRIP_SIDE_TAU_S  0.1f
// The ball is drawn larger than life so it's visible at the far baseline
#define BALL_DRAW_R_M    0.12f
// Net mesh strand spacing. The far half of the court is only ~55 rows tall,
// so closer strands blur into a solid band.
#define NET_STRAND_M     1.0f
#define OVAL_POINTS      20
#define SHADOW_POINTS    16

#define DEG ((float)M_PI / 180.0f)

static const char PLAYER_COLOR[2]    = { RED, ORANGE };
static const char PLAYER_HILIGHT[2]  = { PINK, YELLOW };
#define SURROUND_COLOR DARK_GREEN
#define COURT_COLOR    BLUE
#define LINE_COLOR     WHITE
#define NET_MESH_COLOR LIGHT_BLUE   // no gray in the palette; shows on the blue court
#define STRINGS_COLOR  WHITE
#define FRAME_COLOR    BLACK
#define SHADOW_COLOR   BLACK
#define BALL_COLOR     YELLOW

// Camera state, smoothed between frames
static float cam_y = CAM_Y, cam_tilt = CAM_TILT_DEG;
static float cam_cos, cam_sin;
static float vfov_half_deg;
// Per player: racket side (+1 forehand .. -1 backhand, sliding between), and
// the last planned contact as stroke angles, kept for the follow-through
static float grip_side[2] = { 1, 1 };
static angles_t contact_angles[2] = { { 90, 0 }, { 90, 0 } };
// Each player's last hit seen (sim_t.last_hit_ms): on a new one, the stroke
// re-aims at where the ball actually turned around (sim_t.hit_ball)
static double seen_hit_ms[2] = { -INFINITY, -INFINITY };
// Per player: how much the remote's racket is swinging (0..1, from its turn
// rate against HIT_MIN_DPS): up at once, down over SWING_LEVEL_TAU_S
static float swing_level[2];
// The rackets as last drawn, and how much of each was the remote's (render_last_racket)
static racket_pose_t drawn_racket[2];
static float drawn_weight[2];

// The racket assist. Within ASSIST_HOLD_S of the planned contact or a hit
// (fading out over ASSIST_FADE_S beyond), the drawn racket gives way to the
// stroke that meets the ball: fully after a hit, and before it as much as the
// remote's racket is swinging. A racket held still stays the remote's, so a
// ball that's let go passes it by.
#define ASSIST_HOLD_S      0.08f
#define ASSIST_FADE_S      0.15f
#define SWING_LEVEL_TAU_S  0.15f
// Strings to the shot: just after a hit (with the assist's hold and fade),
// the drawn racket turns about the middle of its strings, which stay on the
// ball, so the strings face where the ball went. Up to this much.
#define STRINGS_TURN_MAX_DEG 35.0f

typedef struct { float x, y; } spt_t;   // screen point (pixels, floats for sub-pixel fills)

void render_init(void)
{
    vfov_half_deg = atanf((SCREEN_H / 2) / FOCAL) / DEG;
}

// ==================================================
// === projection
// ==================================================
// Camera-space depth of a world point (distance along the view direction)
static float depth_of(vec3_t p)
{
    float dy = p.y - cam_y, dz = p.z - CAM_Z;
    return dy * cam_cos - dz * cam_sin;
}

// Project a world point. False if it's behind the camera.
static bool project(vec3_t p, spt_t *s, float *depth)
{
    float dy = p.y - cam_y, dz = p.z - CAM_Z;
    float d  = dy * cam_cos - dz * cam_sin;
    float up = dy * cam_sin + dz * cam_cos;
    if (d < 0.1f) return false;
    s->x = SCREEN_CX + FOCAL * p.x / d;
    s->y = SCREEN_CY - FOCAL * up / d;
    if (depth) *depth = d;
    return true;
}

static vec3_t v3(float x, float y, float z) { vec3_t v = { x, y, z }; return v; }
static vec3_t add_scaled(vec3_t a, vec3_t d, float k) { return v3(a.x + d.x * k, a.y + d.y * k, a.z + d.z * k); }

// ==================================================
// === clipped primitives
// ==================================================
static void hline(int x0, int x1, int y, char color)
{
    if (y < 0 || y >= SCREEN_H) return;
    if (x0 < 0) x0 = 0;
    if (x1 > SCREEN_W - 1) x1 = SCREEN_W - 1;
    if (x1 < x0) return;
    drawHLine(x0, y, x1 - x0 + 1, color);
}

// Scanline fill of a convex polygon
static void fill_convex(const spt_t *pts, int n, char color)
{
    float ymin = pts[0].y, ymax = pts[0].y;
    for (int i = 1; i < n; i++) {
        if (pts[i].y < ymin) ymin = pts[i].y;
        if (pts[i].y > ymax) ymax = pts[i].y;
    }
    int y0 = (int)ceilf(ymin - 0.5f), y1 = (int)floorf(ymax - 0.5f);
    if (y0 < 0) y0 = 0;
    if (y1 > SCREEN_H - 1) y1 = SCREEN_H - 1;
    for (int y = y0; y <= y1; y++) {
        float yc = y + 0.5f, xl = 1e9f, xr = -1e9f;
        for (int i = 0; i < n; i++) {
            spt_t a = pts[i], b = pts[(i + 1) % n];
            if ((a.y <= yc && b.y > yc) || (b.y <= yc && a.y > yc)) {
                float x = a.x + (yc - a.y) * (b.x - a.x) / (b.y - a.y);
                if (x < xl) xl = x;
                if (x > xr) xr = x;
            }
        }
        if (xl <= xr) hline((int)ceilf(xl - 0.5f), (int)floorf(xr - 0.5f), y, color);
    }
}

static void fill_circle(float cx, float cy, float r, char color)
{
    if (r < 0.75f) r = 0.75f;
    int y0 = (int)ceilf(cy - r - 0.5f), y1 = (int)floorf(cy + r - 0.5f);
    for (int y = y0; y <= y1; y++) {
        float dy = y + 0.5f - cy;
        float h = r * r - dy * dy;
        if (h < 0) continue;
        float w = sqrtf(h);
        hline((int)ceilf(cx - w - 0.5f), (int)floorf(cx + w - 0.5f), y, color);
    }
}

// A line between two world points (drawLine clips per pixel)
static void world_line(vec3_t a, vec3_t b, char color)
{
    spt_t sa, sb;
    if (project(a, &sa, NULL) && project(b, &sb, NULL))
        drawLine((short)sa.x, (short)sa.y, (short)sb.x, (short)sb.y, color);
}

static void thick_line(spt_t a, spt_t b, int width, char color)
{
    float dx = b.x - a.x, dy = b.y - a.y;
    bool steep = fabsf(dy) > fabsf(dx);
    for (int k = -(width / 2); k <= (width - 1) / 2; k++) {
        float ox = steep ? k : 0, oy = steep ? 0 : k;
        drawLine((short)(a.x + ox), (short)(a.y + oy), (short)(b.x + ox), (short)(b.y + oy), color);
    }
}

// ==================================================
// === court and net
// ==================================================
static void draw_court(void)
{
    spt_t c[4];
    project(v3(-HALF_W_DOUBLES, 0, 0), &c[0], NULL);
    project(v3( HALF_W_DOUBLES, 0, 0), &c[1], NULL);
    project(v3( HALF_W_DOUBLES, COURT_L, 0), &c[2], NULL);
    project(v3(-HALF_W_DOUBLES, COURT_L, 0), &c[3], NULL);
    fill_convex(c, 4, COURT_COLOR);

    world_line(v3(-HALF_W_DOUBLES, 0, 0), v3(HALF_W_DOUBLES, 0, 0), LINE_COLOR);              // baselines
    world_line(v3(-HALF_W_DOUBLES, COURT_L, 0), v3(HALF_W_DOUBLES, COURT_L, 0), LINE_COLOR);
    for (int s = -1; s <= 1; s += 2) {
        world_line(v3(s * HALF_W_DOUBLES, 0, 0), v3(s * HALF_W_DOUBLES, COURT_L, 0), LINE_COLOR);  // doubles sidelines
        world_line(v3(s * HALF_W_SINGLES, 0, 0), v3(s * HALF_W_SINGLES, COURT_L, 0), LINE_COLOR);  // singles sidelines
        world_line(v3(-HALF_W_SINGLES, NET_Y + s * SERVICE_D, 0),
                   v3( HALF_W_SINGLES, NET_Y + s * SERVICE_D, 0), LINE_COLOR);                      // service lines
    }
    world_line(v3(0, NET_Y - SERVICE_D, 0), v3(0, NET_Y + SERVICE_D, 0), LINE_COLOR);             // center service line
    world_line(v3(0, 0, 0), v3(0, 0.3f, 0), LINE_COLOR);                                          // center marks
    world_line(v3(0, COURT_L, 0), v3(0, COURT_L - 0.3f, 0), LINE_COLOR);
}

static float tape_height(float x) { return NET_H_CENTER + (NET_H_POST - NET_H_CENTER) * fabsf(x) / POST_X; }

static void draw_net(void)
{
    // Vertical strands, offset half a spacing so none covers the center line
    for (int k = 0; (k + 0.5f) * NET_STRAND_M < POST_X; k++) {
        for (int s = -1; s <= 1; s += 2) {
            float x = s * (k + 0.5f) * NET_STRAND_M;
            world_line(v3(x, NET_Y, 0), v3(x, NET_Y, tape_height(x)), NET_MESH_COLOR);
        }
    }
    // Horizontal strands following the sag
    for (int i = 1; i <= 3; i++) {
        float f = i / 4.0f;
        world_line(v3(-POST_X, NET_Y, f * NET_H_POST), v3(0, NET_Y, f * NET_H_CENTER), NET_MESH_COLOR);
        world_line(v3(0, NET_Y, f * NET_H_CENTER), v3(POST_X, NET_Y, f * NET_H_POST), NET_MESH_COLOR);
    }
    // Posts and the top tape
    for (int s = -1; s <= 1; s += 2)
        world_line(v3(s * POST_X, NET_Y, 0), v3(s * POST_X, NET_Y, NET_H_POST), LINE_COLOR);
    world_line(v3(-POST_X, NET_Y, NET_H_POST), v3(0, NET_Y, NET_H_CENTER), LINE_COLOR);
    world_line(v3(0, NET_Y, NET_H_CENTER), v3(POST_X, NET_Y, NET_H_POST), LINE_COLOR);
}

// ==================================================
// === players, rackets, ball
// ==================================================
// A disc of radius r on the ground, as a projected polygon
static void draw_ground_disc(float x, float y, float r, char color)
{
    spt_t pts[SHADOW_POINTS];
    for (int i = 0; i < SHADOW_POINTS; i++) {
        float a = 2 * (float)M_PI * i / SHADOW_POINTS;
        if (!project(v3(x + r * cosf(a), y + r * sinf(a), 0), &pts[i], NULL)) return;
    }
    fill_convex(pts, SHADOW_POINTS, color);
}

// A sphere: a disc in its color with a small highlight up and to the left
static void draw_sphere(vec3_t c, float r, char color, char hilight)
{
    spt_t s;
    float d;
    if (!project(c, &s, &d)) return;
    float rp = r * FOCAL / d;
    fill_circle(s.x, s.y, rp, color);
    fill_circle(s.x - 0.35f * rp, s.y - 0.35f * rp, 0.3f * rp, hilight);
}

// The racket: a handle (rectangle) and an oval head, drawn larger than life
static void draw_racket(const racket_pose_t *r)
{
    const float k = RACKET_DRAW_SCALE;
    vec3_t neck = add_scaled(r->grip, r->dir, HANDLE_L * k);
    vec3_t center = add_scaled(r->grip, r->dir, (HANDLE_L + HEAD_L / 2) * k);
    // Across the head: perpendicular to the long axis and the string-bed normal
    vec3_t w = v3(r->normal.y * r->dir.z - r->normal.z * r->dir.y,
                  r->normal.z * r->dir.x - r->normal.x * r->dir.z,
                  r->normal.x * r->dir.y - r->normal.y * r->dir.x);
    spt_t pts[OVAL_POINTS], g, n;
    for (int i = 0; i < OVAL_POINTS; i++) {
        float a = 2 * (float)M_PI * i / OVAL_POINTS;
        vec3_t p = add_scaled(add_scaled(center, r->dir, cosf(a) * HEAD_L / 2 * k), w, sinf(a) * HEAD_W / 2 * k);
        if (!project(p, &pts[i], NULL)) return;
    }
    if (!project(r->grip, &g, NULL) || !project(neck, &n, NULL)) return;
    thick_line(g, n, 3, FRAME_COLOR);
    // Seen edge-on, the strings would be a sliver: draw just the rim
    vec3_t to_cam = v3(-center.x, cam_y - center.y, CAM_Z - center.z);
    float dist = sqrtf(to_cam.x * to_cam.x + to_cam.y * to_cam.y + to_cam.z * to_cam.z);
    float facing_cam = (r->normal.x * to_cam.x + r->normal.y * to_cam.y + r->normal.z * to_cam.z) / dist;
    if (fabsf(facing_cam) > 0.15f) fill_convex(pts, OVAL_POINTS, STRINGS_COLOR);
    for (int i = 0; i < OVAL_POINTS; i++) {
        spt_t a = pts[i], b = pts[(i + 1) % OVAL_POINTS];
        thick_line(a, b, 2, FRAME_COLOR);
    }
}

// Player p's racket this frame: the auto stroke toward their planned contact
static vec3_t normalized(vec3_t v)
{
    float n = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
    return n > 1e-6f ? v3(v.x / n, v.y / n, v.z / n) : v;
}

// Blend the auto stroke toward the remote's racket by o->weight: the racket
// stays a spoke from the body center (the remote gives orientation, not position)
static racket_pose_t blend_racket(racket_pose_t r, vec3_t center, const racket_override_t *o)
{
    float w = o->weight;
    vec3_t dir = normalized(v3(r.dir.x + (o->dir.x - r.dir.x) * w, r.dir.y + (o->dir.y - r.dir.y) * w,
                               r.dir.z + (o->dir.z - r.dir.z) * w));
    vec3_t n = v3(r.normal.x + (o->normal.x - r.normal.x) * w, r.normal.y + (o->normal.y - r.normal.y) * w,
                  r.normal.z + (o->normal.z - r.normal.z) * w);
    // Keep the face at right angles to the long axis
    float d = n.x * dir.x + n.y * dir.y + n.z * dir.z;
    n = v3(n.x - d * dir.x, n.y - d * dir.y, n.z - d * dir.z);
    if (n.x * n.x + n.y * n.y + n.z * n.z < 1e-6f) return r;   // degenerate mid-blend: keep the auto pose
    r.dir = dir;
    r.normal = normalized(n);
    r.grip = add_scaled(center, dir, GRIP_FROM_CENTER_M);
    return r;
}

// Turn racket r by `turn` (radians, about the vertical) about the middle of its strings
static racket_pose_t turn_about_head(racket_pose_t r, float turn)
{
    float L = (HANDLE_L + HEAD_L / 2) * RACKET_DRAW_SCALE;
    vec3_t head = add_scaled(r.grip, r.dir, L);
    float c = cosf(turn), sn = sinf(turn);
    r.dir = v3(r.dir.x * c - r.dir.y * sn, r.dir.x * sn + r.dir.y * c, r.dir.z);
    r.normal = v3(r.normal.x * c - r.normal.y * sn, r.normal.x * sn + r.normal.y * c, r.normal.z);
    r.grip = add_scaled(head, r.dir, -L);
    return r;
}

// How far (radians, about the vertical) racket r's strings are from facing
// the ball's flight; 0 if either is near vertical
static float turn_to_shot(int p, racket_pose_t r, vec3_t vel)
{
    float nx = r.normal.x, ny = r.normal.y;
    // The face toward the net
    if (ny * facing(p) < 0) { nx = -nx; ny = -ny; }
    if (hypotf(nx, ny) < 0.3f || hypotf(vel.x, vel.y) < 1) return 0;
    float turn = atan2f(nx * vel.y - ny * vel.x, nx * vel.x + ny * vel.y);
    float max = STRINGS_TURN_MAX_DEG * DEG;
    return turn > max ? max : (turn < -max ? -max : turn);
}

static racket_pose_t player_racket(const sim_t *s, int p, const racket_override_t *o, float dt_s)
{
    const mover_t *m = &s->players[p];
    float side = s->forehand[p] ? 1.0f : -1.0f;
    grip_side[p] += (side - grip_side[p]) * (1 - expf(-dt_s / GRIP_SIDE_TAU_S));
    vec3_t center = body_center(m->x, m->y);
    // Aim the stroke at where the ball will be met, seen from where the player is now
    if (s->has_plan[p]) {
        vec3_t c = v3(s->plans[p].x, s->plans[p].y, s->plans[p].z);
        contact_angles[p] = angles_to(p, center, c, side);
    }
    // Just hit: meet the ball where it turned around (a late hit is past the
    // planned contact), and follow through from there
    if (s->last_hit_ms[p] != seen_hit_ms[p]) {
        seen_hit_ms[p] = s->last_hit_ms[p];
        if (!s->has_plan[p]) contact_angles[p] = angles_to(p, center, s->hit_ball[p], side);
    }
    float tau;
    bool has_tau = sim_swing_tau(s, p, &tau);
    angles_t a = swing_angles(has_tau, tau, contact_angles[p], s->volley_stroke[p]);
    racket_pose_t r = racket_pose(p, center, grip_side[p], a);
    drawn_weight[p] = 0;
    // tau: from the planned contact while receiving, else since their last hit
    float near = has_tau ? 1 - (fabsf(tau) - ASSIST_HOLD_S) / ASSIST_FADE_S : 0;
    if (near < 0) near = 0;
    if (near > 1) near = 1;
    bool hit = !s->has_plan[p] && has_tau && tau >= 0;
    // Just hit, and the ball still on that shot: strings toward it
    float turn_w = hit && s->last_hitter == p ? near : 0;
    if (!o || o->weight <= 0) return turn_w > 0 ? turn_about_head(r, turn_w * turn_to_shot(p, r, s->vel)) : r;

    float level = o->speed_dps / HIT_MIN_DPS;
    if (level > 1) level = 1;
    if (level >= swing_level[p]) swing_level[p] = level;
    else swing_level[p] += (level - swing_level[p]) * (1 - expf(-dt_s / SWING_LEVEL_TAU_S));
    float assist = near * (hit ? 1 : swing_level[p]);
    racket_override_t held = *o;
    held.weight = o->weight * (1 - assist);
    drawn_weight[p] = held.weight;
    if (held.weight > 0) r = blend_racket(r, center, &held);
    return turn_w > 0 ? turn_about_head(r, turn_w * turn_to_shot(p, r, s->vel)) : r;
}

static void draw_player(const sim_t *s, int p, const racket_pose_t *r)
{
    const mover_t *m = &s->players[p];
    vec3_t body = body_center(m->x, m->y);
    vec3_t head = v3(m->x, m->y, HEAD_H);
    vec3_t racket_mid = add_scaled(r->grip, r->dir, (HANDLE_L + HEAD_L / 2) * RACKET_DRAW_SCALE);
    // The racket in front of or behind the body, whichever is nearer the camera
    bool racket_behind = depth_of(racket_mid) > depth_of(body);
    if (racket_behind) draw_racket(r);
    draw_sphere(body, BODY_R, PLAYER_COLOR[p], PLAYER_HILIGHT[p]);
    draw_sphere(head, HEAD_R, PLAYER_COLOR[p], PLAYER_HILIGHT[p]);
    if (!racket_behind) draw_racket(r);
}

static void draw_ball(const vec3_t *b)
{
    spt_t s;
    float d;
    if (project(*b, &s, &d)) fill_circle(s.x, s.y, BALL_DRAW_R_M * FOCAL / d, BALL_COLOR);
}

static void draw_ball_shadow(const vec3_t *b)
{
    spt_t s;
    float d;
    if (project(v3(b->x, b->y, 0), &s, &d)) fill_circle(s.x, s.y, BALL_DRAW_R_M * FOCAL / d, SHADOW_COLOR);
}

// ==================================================
// === HUD
// ==================================================
static void draw_hud(const sim_t *s, const hud_status_t *h)
{
    static char text[64];
    // Score box, top left, clear of the far baseline
    fillRect(6, 6, 132, 42, BLACK);
    drawRect(6, 6, 132, 42, WHITE);
    for (int p = 0; p < 2; p++) {
        // TODO: tennis scores instead of raw point counts
        snprintf(text, sizeof(text), "%cP%d %2d %s", s->server == p ? '*' : ' ', p + 1, s->points[p],
                 h->connected[p] ? "remote" : "auto");
        drawTextVGA437(12, 10 + 18 * p, text, p == 0 ? PINK : YELLOW, BLACK);
    }
    // Each player's last swing, bottom left: strength, and whether it hit or
    // how early or late it was
    char swing[2][32];
    for (int p = 0; p < 2; p++) {
        static const char *word[] = { "no ball", "serve", "HIT", "early", "late" };
        swing_result_t r = h->last_result[p];
        // Peak |a| in g, one decimal (integer maths: no float printf)
        int mg = h->last_swing_mg[p];
        if (!h->swung[p])
            snprintf(swing[p], sizeof(swing[p]), "-");
        else if (h->from_racket[p] && h->face_deg[p] != HUD_NO_FACE)
            // The racket stream: turn rate, result, timing, face
            snprintf(swing[p], sizeof(swing[p]), "%d %s %+dms f%+d", h->racket_dps[p], word[r],
                     h->last_timing_ms[p], h->face_deg[p]);
        else if (h->from_racket[p])
            snprintf(swing[p], sizeof(swing[p]), "%d %s %+dms", h->racket_dps[p], word[r], h->last_timing_ms[p]);
        else if (r == SWING_HIT || r == SWING_EARLY || r == SWING_LATE)
            snprintf(swing[p], sizeof(swing[p]), "%d %d.%dg %s %+d ms", h->last_swing_dps[p], mg / 1000,
                     (mg % 1000) / 100, word[r], h->last_timing_ms[p]);
        else
            snprintf(swing[p], sizeof(swing[p]), "%d %d.%dg %s", h->last_swing_dps[p], mg / 1000, (mg % 1000) / 100,
                     word[r]);
    }
    snprintf(text, sizeof(text), "P1 %s  P2 %s", swing[0], swing[1]);
    drawTextGLCD(8, SCREEN_H - 12, text, WHITE, SURROUND_COLOR);

    // Prompt for a remote-controlled server, and who won the point: top, right
    // of the score box, above the far player
    if (s->state == GS_SERVE_WAIT && h->connected[s->server]) {
        snprintf(text, sizeof(text), "P%d: press to serve", s->server + 1);
        drawTextVGA437(148, 10, text, WHITE, BLACK);
    } else if (s->state == GS_POINT_OVER && s->last_winner >= 0) {
        snprintf(text, sizeof(text), "Point P%d", s->last_winner + 1);
        drawTextArial24(148, 8, text, WHITE, SURROUND_COLOR);
    }

    // How to align, between points while anyone's remote is connected (text
    // is opaque: not over a rally); an alignment's result for a few seconds
    const char *line = h->notice ? h->notice
                     : (s->state == GS_SERVE_WAIT && (h->connected[0] || h->connected[1]))
                           ? "point racket at screen, hold serve 5 s: align"
                           : NULL;
    if (line) {
        int n = (int)strlen(line);
        drawTextGLCD((SCREEN_W - 6 * n) / 2 & ~1, SCREEN_H - 26, (char *)line, h->notice ? YELLOW : LIGHT_BLUE,
                     SURROUND_COLOR);
    }

    // Each remote's Bluetooth link, bottom right
    int len = snprintf(text, sizeof(text), "P1 %s  P2 %s", h->link[0], h->link[1]);
    drawTextGLCD((SCREEN_W - 8 - 6 * len) & ~1, SCREEN_H - 12, text, LIGHT_BLUE, SURROUND_COLOR);
}

// ==================================================
// === frame
// ==================================================
typedef struct { float depth; int kind; int p; } drawable_t;   // kind 0 = player, 1 = ball

void render_frame(const sim_t *s, const hud_status_t *h, const racket_override_t rackets_in[2], float dt_s)
{
    if (dt_s > 0.25f) dt_s = 0.25f;

    // Camera, eased: back with the near player when they'd leave the bottom of
    // the view; tilted up a little when the far player backs up
    float k = 1 - expf(-dt_s / CAM_FOLLOW_TAU_S);
    float near_y = s->players[0].y, far_y = s->players[1].y;
    float want_y = near_y - CAM_FOLLOW_M < CAM_Y ? near_y - CAM_FOLLOW_M : CAM_Y;
    cam_y += (want_y - cam_y) * k;
    float head_angle = atan2f(CAM_Z - FAR_HEAD_M, far_y - cam_y) / DEG;
    float want_tilt = head_angle + vfov_half_deg < CAM_TILT_DEG ? head_angle + vfov_half_deg : CAM_TILT_DEG;
    cam_tilt += (want_tilt - cam_tilt) * k;
    cam_cos = cosf(cam_tilt * DEG);
    cam_sin = sinf(cam_tilt * DEG);

    racket_pose_t rackets[2];
    for (int p = 0; p < 2; p++) {
        rackets[p] = player_racket(s, p, rackets_in ? &rackets_in[p] : NULL, dt_s);
        drawn_racket[p] = rackets[p];
    }

    // Every frame starts blank
    clearLowFrame(0, SURROUND_COLOR);
    draw_court();
    for (int p = 0; p < 2; p++) draw_ground_disc(s->players[p].x, s->players[p].y, BODY_R * 0.9f, SHADOW_COLOR);
    // The ball as drawn: after a late hit it glides onto its new path
    vec3_t ball = sim_ball_drawn(s);
    draw_ball_shadow(&ball);

    // Players and the ball, back to front; the net between the two halves
    drawable_t items[3] = {
        { depth_of(body_center(s->players[0].x, s->players[0].y)), 0, 0 },
        { depth_of(body_center(s->players[1].x, s->players[1].y)), 0, 1 },
        { depth_of(ball), 1, 0 },
    };
    bool far_side[3] = { s->players[0].y > NET_Y, s->players[1].y > NET_Y, ball.y > NET_Y };
    int order[3] = { 0, 1, 2 };
    for (int i = 0; i < 3; i++) for (int j = i + 1; j < 3; j++) {
        // Far side first, then by depth, farthest first
        int a = order[i], b = order[j];
        bool swap = far_side[a] != far_side[b] ? far_side[b] : items[b].depth > items[a].depth;
        if (swap) { order[i] = b; order[j] = a; }
    }
    bool net_drawn = false;
    for (int i = 0; i < 3; i++) {
        int it = order[i];
        if (!far_side[it] && !net_drawn) { draw_net(); net_drawn = true; }
        if (items[it].kind == 0) draw_player(s, items[it].p, &rackets[items[it].p]);
        else draw_ball(&ball);
    }
    if (!net_drawn) draw_net();

    draw_hud(s, h);
}

void render_last_racket(int p, racket_pose_t *r, vec3_t *head, float *remote_weight)
{
    *r = drawn_racket[p];
    *head = add_scaled(r->grip, r->dir, (HANDLE_L + HEAD_L / 2) * RACKET_DRAW_SCALE);
    *remote_weight = drawn_weight[p];
}
// ################### END AI-GENERATED CODE ###################
