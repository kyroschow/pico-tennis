/**
 * ECE 5730 Final Project: shot shape, path prediction, contact planning and
 * player movement. Ported from the web app's movement.ts; see movement.h.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19, porting web/src/game/movement.ts (also AI-generated) to C.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include "movement.h"

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

float behind_baseline(int p, float d) { return HIT_LINE_Y(p) - facing(p) * d; }

static void range_y(int p, float net_dist, float *lo, float *hi)
{
    if (p == 0) { *lo = -MAX_BACK_M; *hi = NET_Y - net_dist; }
    else        { *lo = NET_Y + net_dist; *hi = COURT_L + MAX_BACK_M; }
}

void zone_y(int p, float *lo, float *hi) { range_y(p, VOLLEY_NET_DIST_M, lo, hi); }
void ground_zone_y(int p, float *lo, float *hi) { range_y(p, MIN_NET_DIST_M, lo, hi); }
bool at_net(point2_t from) { return fabsf(from.y - NET_Y) < NET_PLAYER_M; }

// ---------------------------------------------------------------- positions

point2_t recovery_position(int p, point2_t from, bool volley)
{
    point2_t r = { 0, volley ? NET_Y - facing(p) * VOLLEY_READY_M : from.y };
    return r;
}

point2_t serve_spot(int p)
{
    point2_t r = { SERVE_X * facing(p), behind_baseline(p, SERVE_DEPTH_M) };
    return r;
}

point2_t return_spot(int p, float serve_x)
{
    point2_t r = { serve_x, behind_baseline(p, RETURN_DEPTH_M) };
    return r;
}

// ---------------------------------------------------------------- shot shape

point2_t shot_landing(int p, float speed, float aim_x)
{
    float x = clampf(aim_x, -MAX_SHOT_X, MAX_SHOT_X);
    float s = clampf(speed, 0, 1);
    float depth = DEPTH_SOFT_M + s * (DEPTH_HARD_M - DEPTH_SOFT_M) +
                  ANGLE_SHORTEN_M * fminf(fabsf(x) / MAX_AIM_X, 1);
    if (depth > NET_Y - 0.5f) depth = NET_Y - 0.5f;
    int opp = 1 - p;
    point2_t r = { x, HIT_LINE_Y(opp) + facing(opp) * depth };
    return r;
}

int aim_side(float aim_dps)
{
    return aim_dps > AIM_DEADBAND_DPS ? -1 : (aim_dps < -AIM_DEADBAND_DPS ? 1 : 0);
}

float swing_angle_deg(float aim_dps, float timing, bool forehand)
{
    // Early (timing < 0) pulls a forehand to the left and a backhand to the right
    float pull = clampf(timing, -1, 1) * TIMING_ANGLE_DEG;
    return (float)aim_side(aim_dps) * HIT_ANGLE_DEG + (forehand ? pull : -pull);
}

float swing_aim_x(int p, point2_t from, float speed, float right_deg)
{
    float length = fabsf(shot_landing(p, speed, 0).y - from.y);
    float a = clampf(right_deg, -80, 80) * (float)M_PI / 180.0f;
    // The player's right is +x for player 0 (facing +y), -x for player 1
    return from.x + facing(p) * tanf(a) * length;
}

// With the launch below, the height where the ball crosses the net plane (a
// fraction f of the way) is z0 + (BALL_R - z0) f + G T^2 (f - f^2) / 2, so
// clearing it by NET_CLEAR_M needs T >= sqrt(2 (H - z0 - (BALL_R - z0) f) / (G (f - f^2))).
float net_clearing_flight_time(vec3_t from, float ty, float T)
{
    float f = (NET_Y - from.y) / (ty - from.y);
    if (!(f > 0 && f < 1)) return T;
    float need = NET_H_CENTER + NET_CLEAR_M - from.z - (BALL_R - from.z) * f;
    if (need <= 0) return T;
    float t_min = sqrtf((2 * need) / (G * (f - f * f)));
    return t_min > T ? t_min : T;
}

vec3_t launch_velocity(vec3_t b, float T, float tx, float ty)
{
    vec3_t v = { (tx - b.x) / T, (ty - b.y) / T, (BALL_R - b.z) / T + 0.5f * G * T };
    return v;
}

// ---------------------------------------------------------------- prediction

void predict_path(vec3_t ball, vec3_t vel, path_t *out)
{
    vec3_t b = ball, v = vel;
    int bounces = 0;
    out->n = 0;
    for (int i = 1; i <= PATH_MAX_POINTS; i++) {
        ball_step_t r = step_ball(&b, &v);
        if (r.net) break;
        if (r.bounced) bounces++;
        path_point_t *q = &out->pts[out->n++];
        q->t = i * DT;
        q->x = b.x; q->y = b.y; q->z = b.z;
        q->bounces = bounces;
        if (bounces >= 2) break;
    }
}

// ---------------------------------------------------------------- contact planning

float reach_time_s(float dist, float boost)
{
    float v = PLAYER_SPEED * boost, a = PLAYER_ACCEL * boost;
    float full = (v * v) / a;   // distance to reach top speed and brake again
    return dist < full ? 2 * sqrtf(dist / a) : (2 * v) / a + (dist - full) / v;
}

float side_offset(float z)
{
    float dz = z - BODY_CENTER_H;
    float s = BODY_OFFSET_X * BODY_OFFSET_X - dz * dz;
    float off = sqrtf(s > 0 ? s : 0);
    return off > MIN_SIDE_OFFSET_M ? off : MIN_SIDE_OFFSET_M;
}

// Where player p stands to meet the ball at q, coming from `from`
static point2_t stand_for(int p, const path_point_t *q, point2_t from, bool *forehand)
{
    // Forehand unless the ball is clearly on the backhand side of where they are
    float off = side_offset(q->z);
    *forehand = (q->x - from.x) * facing(p) >= -off;
    float side = *forehand ? 1.0f : -1.0f;
    point2_t s = { clampf(q->x - side * facing(p) * off, -MAX_PLAYER_X, MAX_PLAYER_X), q->y };
    return s;
}

// Seconds player p needs to be standing at `stand`, from `from`
static float need_s(point2_t stand, point2_t from, float reaction_s, float boost)
{
    return reaction_s + reach_time_s(hypotf(stand.x - from.x, stand.y - from.y), boost) + REACH_MARGIN_S;
}

static void fill_plan(contact_plan_t *c, const path_point_t *q, bool forehand, point2_t stand,
                      float boost, bool reachable, bool volley)
{
    c->x = q->x; c->y = q->y; c->z = q->z; c->t = q->t;
    c->forehand = forehand;
    c->stand = stand;
    c->boost = boost;
    c->reachable = reachable;
    c->volley = volley;
}

// Players work from the baseline inward, taking the ball on the rise: ideally
// where it first climbs back to CONTACT_H after the bounce (or the top of the
// bounce, if lower). Only points after the first bounce, at least
// MIN_CONTACT_H high and inside the player's zone, count. If the ideal isn't
// reachable, take the reachable point closest to it in time. If none is
// reachable, sprint: the smallest boost up to max_boost that makes one so.
bool plan_groundstroke(const path_t *path, int p, point2_t from, float reaction_s,
                       float max_boost, contact_plan_t *out)
{
    float lo, hi;
    ground_zone_y(p, &lo, &hi);

    // The points after the first bounce are one contiguous run of the path
    int first = -1, last = -1;
    for (int i = 0; i < path->n; i++) {
        if (path->pts[i].bounces == 1) { if (first < 0) first = i; last = i; }
    }
    if (first < 0) return false;

    // Candidates: in the zone and high enough; failing that, just in the zone
    bool need_height = false;
    for (int i = first; i <= last; i++) {
        const path_point_t *q = &path->pts[i];
        if (q->y >= lo && q->y <= hi && q->z >= MIN_CONTACT_H) { need_height = true; break; }
    }
    bool any = need_height;
    if (!any) {
        for (int i = first; i <= last; i++) {
            const path_point_t *q = &path->pts[i];
            if (q->y >= lo && q->y <= hi) { any = true; break; }
        }
    }
    if (!any) return false;

    int apex = first;
    for (int i = first; i <= last; i++) if (path->pts[i].z > path->pts[apex].z) apex = i;
    float ideal_t = path->pts[apex].t;
    for (int i = first; i <= last; i++) {
        if (path->pts[i].t <= path->pts[apex].t && path->pts[i].z >= CONTACT_H) { ideal_t = path->pts[i].t; break; }
    }

    bool found = false;
    for (int k = 0; ; k++) {
        float boost = 1.0f + k * BOOST_STEP;
        if (boost > max_boost + 1e-4f) break;
        float best_cost = INFINITY;
        found = false;
        for (int i = first; i <= last; i++) {
            const path_point_t *q = &path->pts[i];
            if (q->y < lo || q->y > hi || (need_height && q->z < MIN_CONTACT_H)) continue;
            bool forehand;
            point2_t stand = stand_for(p, q, from, &forehand);
            float late = need_s(stand, from, reaction_s, boost) - q->t;
            bool reachable = late <= 0;
            // Reachable points by closeness to the ideal; unreachable ones only
            // if nothing is reachable, least late first
            float cost = reachable ? fabsf(q->t - ideal_t) : 1e6f + late;
            if (cost < best_cost) {
                best_cost = cost;
                fill_plan(out, q, forehand, stand, boost, reachable, false);
                found = true;
            }
        }
        if (found && out->reachable) break;
    }
    return found;
}

// Before the bounce, on their side and no closer than VOLLEY_NET_DIST_M to the
// net, between MIN_VOLLEY_H and MAX_VOLLEY_H high, reachable without a sprint;
// of those, the one with the least running (the earlier one on a tie)
bool plan_volley(const path_t *path, int p, point2_t from, float reaction_s, contact_plan_t *out)
{
    float lo, hi;
    zone_y(p, &lo, &hi);
    bool found = false;
    float best_run = INFINITY;
    for (int i = 0; i < path->n; i++) {
        const path_point_t *q = &path->pts[i];
        if (q->bounces != 0) break;   // everything after is post-bounce
        if (q->y < lo || q->y > hi || q->z < MIN_VOLLEY_H || q->z > MAX_VOLLEY_H) continue;
        bool forehand;
        point2_t stand = stand_for(p, q, from, &forehand);
        float run = need_s(stand, from, reaction_s, 1);
        if (run > q->t || run >= best_run) continue;
        best_run = run;
        fill_plan(out, q, forehand, stand, 1, true, true);
        found = true;
    }
    return found;
}

bool plan_contact(const path_t *path, int p, point2_t from, float reaction_s,
                  bool allow_volley, float max_boost, contact_plan_t *out)
{
    contact_plan_t ground, volley;
    bool has_ground = plan_groundstroke(path, p, from, reaction_s, max_boost, &ground);
    if (allow_volley && plan_volley(path, p, from, reaction_s, &volley)) {
        bool ground_worse = !has_ground || !ground.reachable || ground.boost > 1 + 1e-4f ||
                            ground.z < MIN_CONTACT_H;
        if (at_net(from) || ground_worse) {
            *out = volley;
            return true;
        }
    }
    if (has_ground) *out = ground;
    return has_ground;
}

// ---------------------------------------------------------------- moving

point2_t rest_point(const mover_t *m, float amax)
{
    float v = hypotf(m->vx, m->vy);
    float k = v / (2 * amax);
    point2_t r = { m->x + m->vx * k, m->y + m->vy * k };
    return r;
}

void move_toward(mover_t *m, int p, float tx, float ty, bool go, float vmax, float amax)
{
    float wx = 0, wy = 0;
    if (go) {
        float dx = tx - m->x, dy = ty - m->y;
        float d = hypotf(dx, dy);
        if (d > 1e-4f) {
            float s = vmax;
            float brake = sqrtf(2 * amax * d);
            if (brake < s) s = brake;
            if (d / DT < s) s = d / DT;
            wx = (dx / d) * s;
            wy = (dy / d) * s;
        }
    }
    float ax = wx - m->vx, ay = wy - m->vy;
    float a = hypotf(ax, ay);
    float max_dv = amax * DT;
    if (a > max_dv) {
        ax *= max_dv / a;
        ay *= max_dv / a;
    }
    m->vx += ax;
    m->vy += ay;
    m->x = clampf(m->x + m->vx * DT, -MAX_PLAYER_X, MAX_PLAYER_X);
    float lo, hi;
    zone_y(p, &lo, &hi);
    m->y = clampf(m->y + m->vy * DT, lo, hi);
}
// ################### END AI-GENERATED CODE ###################
