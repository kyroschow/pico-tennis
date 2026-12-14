/**
 * ECE 5730 Final Project: a laptop emulator of the whole system, for
 * debugging the swing logic without the boards.
 *
 *   firmware/test/run.sh emu <out_dir> [key=value ...]
 *
 * P1's racket follows a motion model (a swing for each ball coming to P1,
 * timed against the game's planned contact), which becomes IMU samples
 * through the remotes' mount, with noise, gyro bias and optional faults.
 * The real code runs on them:
 *   remote:  the orientation filter (imu_filter.c) and the swing detector
 *            (swing_detect.c) at 1 kHz, a pose every 10 ms
 *   link:    Bluetooth LE: packets go at connection events every 7.5 ms; a
 *            waiting pose is replaced by a newer one; optional retries
 *   console: the frame loop of console.c, at the VGA's 59.94 Hz: inputs,
 *            racket samples (racket_stream.c), the game (sim.c), racket
 *            tracking (racket_track.c) and the VGA drawing (render.c)
 * P2 is the auto-player. Writes the frames (frames.z: each frame its own zlib
 * stream, 4 bits a pixel; trace.json's "frame_sizes" splits them) and a trace
 * (trace.json) to out_dir; tools/emu_view.py turns them into a
 * page to play back.
 *
 * Parameters (lists are per ball P1 receives, used in turn):
 *   duration=14        seconds of play
 *   seed=1
 *   timing=-60,0,40,90,-20   the swing's peak, ms from the planned contact (+ late)
 *   peak=1100          the swing's peak turn rate, deg/s (list)
 *   face=0             where the strings face at the peak, deg right of the net (list)
 *   sigma=60           the swing's width, ms (turn rate ~ a Gaussian)
 *   radius=0.3         the IMU's distance from the swing's pivot, m
 *   gyro_noise=0.15    deg/s rms;  accel_noise=0.005  g rms (P1's, measured lying still)
 *   gyro_bias=0.2,-2,0.5   deg/s, board axes (the remote measures it while still)
 *   drift=0            deg/s added to board z from 3 s on (a bias it didn't measure)
 *   accel_err=0,0,0    g, a residual accelerometer offset after calibration
 *   stuck_at=-1 stuck_for=0.5 stuck_kind=0   the IMU stops: 0 = frozen at its
 *                      last reading, 1 = garbage (14.6 g, gyro X 1816 deg/s), with
 *                      the poses down to 2 a second, as P1's were (the ISR overran)
 *   link_retry=0       chance a packet misses its connection event (0..1)
 *   aim_alt=0          1: P2 aims its returns alternately at P1's forehand and backhand
 *   aim_side=0         1: P2 aims them all at P1's forehand, 2: all at the backhand
 *   timing_b=  face_b= the lists for backhands, if different (with per_side)
 *   frames=1           0: no frames (the trace only, quick); frame_every=1 keeps every Nth
 *   per_side=0         1: the swing lists run separately for forehands and backhands
 *                      (each stroke gets the whole sweep)
 *   stream=1           0: the remote never measures its gyro bias (as P1 with its
 *                      uncalibrated accelerometer), so the console ignores its poses
 *                      and swing packets judge every shot
 *   both_auto=0        1: no remote; the computer plays both sides, as the console
 *                      does with no remotes connected (the report's intro loop)
 *   paces=  aims=      lists (0..1) the auto-players' returns take in turn, in place of
 *                      random ones: a pace, then an aim (x = -2.5 + 5 aim, m), so the
 *                      rally repeats exactly and can loop
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-12-09; the both_auto, paces and aims options were added on 2026-12-14.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "VGA/vga16_graphics_v3.h"
#include "render.h"
#include "sim.h"
#include "pose.h"
#include "racket_track.h"
#include "racket_stream.h"
#include "racket_mount.h"
#include "imu_filter.h"
#include "swing_detect.h"
#include "tennis_net.h"

#define MAXL 64
#define FRAME_US 16683.0            // the VGA's 59.94 Hz
#define REMOTE_CLOCK_OFF_MS 4321    // the remote's clock runs ahead of the console's by this
#define CONN_INTERVAL_MS 7.5
#define CONN_PHASE_MS 3.1

// ================================================================ parameters
static struct {
    double duration, sigma, radius, gyro_noise, accel_noise, drift, stuck_at, stuck_for, link_retry;
    int seed, stuck_kind, stream, aim_alt, per_side, aim_side, frames, frame_every;
    double timing[MAXL], peak[MAXL], face[MAXL], gyro_bias[3], accel_err[3], timing_b[MAXL], face_b[MAXL];
    int n_timing, n_peak, n_face, n_timing_b, n_face_b;
} P = {
    14, 60, 0.3, 0.15, 0.005, 0, -1, 0.5, 0,
    1, 0, 1, 0, 0, 0, 1, 1,
    { -60, 0, 40, 90, -20 }, { 1100 }, { 0 }, { 0.2, -2, 0.5 }, { 0, 0, 0 }, { 0 }, { 0 },
    5, 1, 1, 0, 0,
};

static int both_auto;   // both_auto=1: no remote, both players auto
static double paces[MAXL], aims[MAXL];
static int n_paces, n_aims;

static int parse_list(const char *v, double *out, int max)
{
    int n = 0;
    char *end;
    while (*v) {
        if (n == max) { fprintf(stderr, "a list has more than %d entries\n", max); exit(2); }
        out[n++] = strtod(v, &end);
        if (end == v) break;
        v = *end == ',' ? end + 1 : end;
    }
    return n;
}

static void parse_args(int argc, char **argv)
{
    for (int i = 2; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        if (!eq) { fprintf(stderr, "bad argument %s (want key=value)\n", argv[i]); exit(2); }
        *eq = 0;
        const char *k = argv[i], *v = eq + 1;
        if (!strcmp(k, "duration")) P.duration = atof(v);
        else if (!strcmp(k, "seed")) P.seed = atoi(v);
        else if (!strcmp(k, "timing")) P.n_timing = parse_list(v, P.timing, MAXL);
        else if (!strcmp(k, "peak")) P.n_peak = parse_list(v, P.peak, MAXL);
        else if (!strcmp(k, "face")) P.n_face = parse_list(v, P.face, MAXL);
        else if (!strcmp(k, "sigma")) P.sigma = atof(v);
        else if (!strcmp(k, "radius")) P.radius = atof(v);
        else if (!strcmp(k, "gyro_noise")) P.gyro_noise = atof(v);
        else if (!strcmp(k, "accel_noise")) P.accel_noise = atof(v);
        else if (!strcmp(k, "gyro_bias")) parse_list(v, P.gyro_bias, 3);
        else if (!strcmp(k, "drift")) P.drift = atof(v);
        else if (!strcmp(k, "accel_err")) parse_list(v, P.accel_err, 3);
        else if (!strcmp(k, "stuck_at")) P.stuck_at = atof(v);
        else if (!strcmp(k, "stuck_for")) P.stuck_for = atof(v);
        else if (!strcmp(k, "stuck_kind")) P.stuck_kind = atoi(v);
        else if (!strcmp(k, "link_retry")) P.link_retry = atof(v);
        else if (!strcmp(k, "stream")) P.stream = atoi(v);
        else if (!strcmp(k, "aim_alt")) P.aim_alt = atoi(v);
        else if (!strcmp(k, "per_side")) P.per_side = atoi(v);
        else if (!strcmp(k, "aim_side")) P.aim_side = atoi(v);
        else if (!strcmp(k, "timing_b")) P.n_timing_b = parse_list(v, P.timing_b, MAXL);
        else if (!strcmp(k, "face_b")) P.n_face_b = parse_list(v, P.face_b, MAXL);
        else if (!strcmp(k, "frames")) P.frames = atoi(v);
        else if (!strcmp(k, "both_auto")) both_auto = atoi(v);
        else if (!strcmp(k, "paces")) n_paces = parse_list(v, paces, MAXL);
        else if (!strcmp(k, "aims")) n_aims = parse_list(v, aims, MAXL);
        else if (!strcmp(k, "frame_every")) P.frame_every = atoi(v) > 0 ? atoi(v) : 1;
        else { fprintf(stderr, "unknown parameter %s\n", k); exit(2); }
    }
    if (P.n_timing < 1 || P.n_peak < 1 || P.n_face < 1) { fprintf(stderr, "empty list\n"); exit(2); }
}

// ================================================================ random
static unsigned long long rng = 88172645463325252ull;
static double urand(void)
{
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return (rng >> 11) * (1.0 / 9007199254740992.0);
}
static double grand(void)
{
    double u = urand(), v = urand();
    return sqrt(-2 * log(u > 1e-300 ? u : 1e-300)) * cos(2 * M_PI * v);
}

// ================================================================ quaternions (double)
typedef struct { double w, x, y, z; } dq_t;
typedef struct { double x, y, z; } dv_t;

static dq_t dq_mul(dq_t a, dq_t b)
{
    dq_t r = { a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
               a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w };
    return r;
}
static dq_t dq_conj(dq_t q) { dq_t r = { q.w, -q.x, -q.y, -q.z }; return r; }
static dq_t dq_norm(dq_t q)
{
    double n = sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    dq_t r = { q.w / n, q.x / n, q.y / n, q.z / n };
    return r;
}
static dq_t dq_axis(double ax, double ay, double az, double a)
{
    double s = sin(a / 2);
    dq_t r = { cos(a / 2), ax * s, ay * s, az * s };
    return r;
}
static dv_t dq_rot(dq_t q, dv_t v)
{
    dq_t p = { 0, v.x, v.y, v.z };
    dq_t r = dq_mul(dq_mul(q, p), dq_conj(q));
    dv_t o = { r.x, r.y, r.z };
    return o;
}
// The rotation whose columns are where it takes x, y and z
static dq_t dq_cols(dv_t cx, dv_t cy, dv_t cz)
{
    double m[3][3] = { { cx.x, cy.x, cz.x }, { cx.y, cy.y, cz.y }, { cx.z, cy.z, cz.z } };
    double tr = m[0][0] + m[1][1] + m[2][2];
    dq_t q;
    if (tr > 0) {
        double s = sqrt(tr + 1) * 2;
        q = (dq_t){ s / 4, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s };
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        double s = sqrt(1 + m[0][0] - m[1][1] - m[2][2]) * 2;
        q = (dq_t){ (m[2][1] - m[1][2]) / s, s / 4, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s };
    } else if (m[1][1] > m[2][2]) {
        double s = sqrt(1 + m[1][1] - m[0][0] - m[2][2]) * 2;
        q = (dq_t){ (m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, s / 4, (m[1][2] + m[2][1]) / s };
    } else {
        double s = sqrt(1 + m[2][2] - m[0][0] - m[1][1]) * 2;
        q = (dq_t){ (m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, s / 4 };
    }
    return dq_norm(q);
}
static dq_t dq_slerp(dq_t a, dq_t b, double u)
{
    double d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (d < 0) { b = (dq_t){ -b.w, -b.x, -b.y, -b.z }; d = -d; }
    if (d > 0.9995) {
        dq_t r = { a.w + (b.w - a.w) * u, a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, a.z + (b.z - a.z) * u };
        return dq_norm(r);
    }
    double th = acos(d), s = sin(th), ka = sin((1 - u) * th) / s, kb = sin(u * th) / s;
    dq_t r = { ka * a.w + kb * b.w, ka * a.x + kb * b.x, ka * a.y + kb * b.y, ka * a.z + kb * b.z };
    return r;
}

// ================================================================ P1's racket (truth)
// In P1's frame (x right, y toward the net, z up), racket axes x across, y
// toward the head, z out of the front face. Swings are turns about the
// vertical, with the long axis level.
static dq_t R_FORE, R_BACK, R_POINT, MOUNT;

typedef struct {
    bool on;
    double tp, sigma, peak, s, face, contact;   // peak time ms, width ms, rad/s, side, rad, planned contact
} swing_t;
typedef struct { bool on; double t0, t1; dq_t a, b; } move_t;
static swing_t sw;          // the swing for the ball coming now
static move_t mv;           // moving to its take-back
static dq_t q_rest;         // where the racket is when nothing's planned

static double smoother(double u) { return u <= 0 ? 0 : u >= 1 ? 1 : u * u * u * (u * (u * 6 - 15) + 10); }

static dq_t swing_pose(const swing_t *s, double t)
{
    double sg = s->sigma / 1000, dt = (t - s->tp) / 1000;
    double turned = s->peak * sg * sqrt(M_PI / 2) * erf(dt / (sg * sqrt(2)));
    double phi = -s->face + s->s * turned;
    return dq_mul(dq_axis(0, 0, 1, phi), s->s > 0 ? R_FORE : R_BACK);
}
static double swing_half(const swing_t *s) { return 4 * s->sigma; }

static dq_t racket_at(double t)
{
    if (sw.on && fabs(t - sw.tp) <= swing_half(&sw)) return swing_pose(&sw, t);
    if (mv.on && t >= mv.t0 && t <= mv.t1) return dq_slerp(mv.a, mv.b, smoother((t - mv.t0) / (mv.t1 - mv.t0)));
    if (mv.on && t > mv.t1 && (!sw.on || t < sw.tp)) return mv.b;
    if (sw.on && t > sw.tp) return swing_pose(&sw, sw.tp + swing_half(&sw));
    return q_rest;
}

// Turn rate (deg/s) and acceleration of the IMU (specific force, g), world frame
static void racket_motion(double t, dq_t *q, dv_t *w_dps, dv_t *f_g)
{
    const double h = 0.5;   // ms
    dq_t qa = racket_at(t - h), qb = racket_at(t + h);
    *q = racket_at(t);
    dq_t d = dq_mul(qb, dq_conj(qa));
    if (d.w < 0) d = (dq_t){ -d.w, -d.x, -d.y, -d.z };
    double k = 2 / (2 * h / 1000) * 180 / M_PI;   // small angle: vec part ~ axis * angle / 2
    *w_dps = (dv_t){ d.x * k, d.y * k, d.z * k };
    dv_t y0 = dq_rot(racket_at(t - h), (dv_t){ 0, 1, 0 }), y1 = dq_rot(*q, (dv_t){ 0, 1, 0 }),
         y2 = dq_rot(racket_at(t + h), (dv_t){ 0, 1, 0 });
    double hs = h / 1000, r = P.radius;
    dv_t a = { r * (y2.x - 2 * y1.x + y0.x) / (hs * hs), r * (y2.y - 2 * y1.y + y0.y) / (hs * hs),
               r * (y2.z - 2 * y1.z + y0.z) / (hs * hs) };
    *f_g = (dv_t){ a.x / 9.81, a.y / 9.81, a.z / 9.81 + 1 };
}

// Where the strings face (the face toward the net), deg right of it
static double face_of(dq_t q)
{
    dv_t n = dq_rot(q, (dv_t){ 0, 0, 1 });
    if (n.y < 0) { n.x = -n.x; n.y = -n.y; }
    return hypot(n.x, n.y) < 0.5 ? NAN : atan2(n.x, n.y) * 180 / M_PI;
}

// ================================================================ trace buffers
typedef struct { double *v; size_t n, cap; } buf_t;
static void push(buf_t *b, double x)
{
    if (b->n == b->cap) { b->cap = b->cap ? b->cap * 2 : 1024; b->v = realloc(b->v, b->cap * sizeof(double)); }
    b->v[b->n++] = x;
}
static void push_row(buf_t *b, int n, const double *row) { for (int i = 0; i < n; i++) push(b, row[i]); }

// Each table: its column names (trace.json carries them, for the tools)
// 1 kHz IMU, decimated to 500 Hz; stuck: the IMU is stuck then
#define IMU_COLS "t,true_dps,accel_g,true_face,det_state,stuck"
#define IMU_W 6
static buf_t tr_imu;
// Poses as received: remote sample t on the console clock, then on the game clock
#define POSE_COLS "arrive,sample_t,flags,max_gyro,game_t,face"
#define POSE_W 6
static buf_t tr_pose;
// Swing packets
#define PKT_COLS "peak_t,arrive,dps,mg,gyro_x,age"
#define PKT_W 6
static buf_t tr_pkt;
// Truth swings: scheduled at, peak t, peak deg/s, face, side (+1 forehand), planned contact
#define SW_COLS "at,peak_t,peak_dps,face,side,contact"
#define SW_W 6
static buf_t tr_swing;
// Frames: P1's drawn racket head, how much of it was the remote's, the plan's contact, P1's
// tracked and true face (deg)
#define FR_COLS "t,sim_t,ball_x,ball_y,ball_z,head_x,head_y,head_z,weight,contact,state,last_hitter,tracked_face," \
                "true_face"
#define FR_W 14
static buf_t tr_frame;
// Judgments (sim_judge_t): head_dist is the drawn racket head to the ball at the turnaround;
// shot_t when the return left (a hit decided early waits for the ball); drawn_face the drawn
// strings then and launch the ball's direction (deg right of the net, P1's view)
#define J_COLS "at,moment,contact,result,from_racket,predicted,timing,speed,face,strength,right,face_term," \
               "timing_term,past,land_x,land_y,head_dist,ball_x,ball_y,ball_z,shot_t,drawn_face,launch"
#define J_W 23
static buf_t tr_judge;
// Game events
#define EV_COLS "t,type,player,result"
#define EV_W 4
static buf_t tr_ev;
// Remote actions: kind 0 align sent, 1 serve press sent, 2 align result (value: align_result_t)
#define ACT_COLS "t,kind,value"
#define ACT_W 3
static buf_t tr_act;

static void jnum(FILE *f, double x)
{
    if (isnan(x) || isinf(x)) fputs("null", f);
    else if (x == (long long)x && fabs(x) < 1e15) fprintf(f, "%lld", (long long)x);
    else fprintf(f, "%.9g", x);
}
static void write_rows(FILE *f, const char *name, const char *cols, const buf_t *b, int w, bool last)
{
    int n = 1;
    for (const char *c = cols; *c; c++) n += *c == ',';
    if (n != w) { fprintf(stderr, "emu: %s has %d columns named, %d wide\n", name, n, w); exit(1); }
    fprintf(f, "\"%s\":{\"w\":%d,\"cols\":[\"", name, w);
    for (const char *c = cols; *c; c++) fputs(*c == ',' ? "\",\"" : (char[]){ *c, 0 }, f);
    fprintf(f, "\"],\"v\":[");
    for (size_t i = 0; i < b->n; i++) { if (i) fputc(',', f); jnum(f, b->v[i]); }
    fprintf(f, "]}%s\n", last ? "" : ",");
}

// ================================================================ link (BLE)
typedef struct { tennis_pkt_t pkt; double sent, arrive; } msg_t;
#define LINK_MAX 4096
static msg_t pending[64];
static int n_pending;
static msg_t inflight[LINK_MAX];
static int if_head, if_tail;
static double next_event = CONN_PHASE_MS;
static uint8_t tx_seq;

static void link_send(tennis_pkt_t pkt, double now)
{
    pkt.magic = TENNIS_MAGIC;
    pkt.player = 1;
    if (pkt.type == PKT_POSE) {
        for (int i = 0; i < n_pending; i++)
            if (pending[i].pkt.type == PKT_POSE) { pending[i].pkt = pkt; pending[i].sent = now; return; }
    }
    if (n_pending < 64) pending[n_pending++] = (msg_t){ pkt, now, 0 };
}

// Connection events up to now: everything waiting goes (unless it misses this one)
static void link_run(double now)
{
    while (next_event <= now) {
        int keep = 0;
        for (int i = 0; i < n_pending; i++) {
            msg_t m = pending[i];
            if (urand() < P.link_retry) { pending[keep++] = m; continue; }
            m.pkt.seq = tx_seq++;
            if (m.pkt.type == PKT_SWING) SWING_AGE_MS(&m.pkt) = (int16_t)(next_event + REMOTE_CLOCK_OFF_MS - m.pkt.remote_ms);
            // In order: the console's handling keeps the link's order
            static double last_arrive;
            m.arrive = fmax(last_arrive, next_event + 0.3 + 1.2 * urand());
            last_arrive = m.arrive;
            inflight[if_tail] = m;
            if_tail = (if_tail + 1) % LINK_MAX;
        }
        n_pending = keep;
        next_event += CONN_INTERVAL_MS;
    }
}

// ================================================================ remote
static imu_filter_t filt;
static swing_detect_t det;
static int pose_count;
static float last_raw[6];

static uint32_t remote_ms(double t) { return (uint32_t)llround(t + REMOTE_CLOCK_OFF_MS); }

static void remote_tick(double t)
{
    dq_t q;
    dv_t w, f;
    racket_motion(t, &q, &w, &f);
    dq_t q_bw = dq_mul(q, dq_conj(MOUNT));
    dv_t ab = dq_rot(dq_conj(q_bw), f), gb = dq_rot(dq_conj(q_bw), w);
    float raw[6] = { (float)(ab.x + P.accel_err[0] + P.accel_noise * grand()),
                     (float)(ab.y + P.accel_err[1] + P.accel_noise * grand()),
                     (float)(ab.z + P.accel_err[2] + P.accel_noise * grand()),
                     (float)(gb.x + P.gyro_bias[0] + P.gyro_noise * grand()),
                     (float)(gb.y + P.gyro_bias[1] + P.gyro_noise * grand()),
                     (float)(gb.z + P.gyro_bias[2] + P.gyro_noise * grand() + (t >= 3000 ? P.drift : 0)) };
    for (int i = 0; i < 3; i++) {
        if (raw[i] > 16) raw[i] = 16;
        if (raw[i] < -16) raw[i] = -16;
        if (raw[3 + i] > 2000) raw[3 + i] = 2000;
        if (raw[3 + i] < -2000) raw[3 + i] = -2000;
    }
    bool stuck = P.stuck_at >= 0 && t >= P.stuck_at * 1000 && t < (P.stuck_at + P.stuck_for) * 1000;
    if (stuck) {
        if (P.stuck_kind == 1) {
            float garbage[6] = { -14.6f, 0.4f, 0.3f, 1816.3f, -40, 12 };
            memcpy(raw, garbage, sizeof(raw));
        } else {
            memcpy(raw, last_raw, sizeof(raw));
        }
    } else {
        memcpy(last_raw, raw, sizeof(raw));
    }

    // remote.c's interrupt, from here
    imu_filter_update(&filt, raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], 0.001f);
    uint32_t now = remote_ms(t);
    // Stuck with garbage, the real remote's interrupt overran (1.3 ms of its
    // 1 ms) and the console got 0-3 packets a second: a pose every 500
    static double last_pose_t = -1e9;
    bool starved = stuck && P.stuck_kind == 1 && t - last_pose_t < 500;
    if (++pose_count >= 10 && filt.started && !starved) {
        pose_count = 0;
        last_pose_t = t;
        float max_gyro;
        uint16_t flags = imu_filter_take_flags(&filt, &max_gyro);
        if (swing_detect_active(&det)) flags |= POSE_SWING_ACTIVE;
        if (!P.stream) flags &= (uint16_t)~POSE_BIAS_VALID;
        tennis_pkt_t pkt;
        memset(&pkt, 0, sizeof(pkt));
        pkt.type = PKT_POSE;
        pkt.remote_ms = now;
        pose_pack(&pkt, filt.q.w, filt.q.x, filt.q.y, filt.q.z, max_gyro, flags);
        link_send(pkt, t);
    }
    float amag = sqrtf(raw[0] * raw[0] + raw[1] * raw[1] + raw[2] * raw[2]);
    swing_report_t r;
    if (swing_detect_update(&det, amag, raw[3], now, &r)) {
        tennis_pkt_t pkt;
        memset(&pkt, 0, sizeof(pkt));
        pkt.type = PKT_SWING;
        pkt.remote_ms = r.peak_ms;
        pkt.peak_dps = (int16_t)r.dps;
        pkt.duration_ms = r.duration_ms;
        pkt.aim_dps = (int16_t)r.gyro_x;
        pkt.peak_mg = r.peak_mg;
        link_send(pkt, t);
    }
    if (((long)llround(t)) % 2 == 0) {
        double row[IMU_W] = { t, sqrt(w.x * w.x + w.y * w.y + w.z * w.z), amag, face_of(q), det.state, stuck };
        push_row(&tr_imu, IMU_W, row);
    }
}

static void remote_button(uint8_t type, double t)
{
    tennis_pkt_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.type = type;
    pkt.remote_ms = remote_ms(t);
    link_send(pkt, t);
    double row[ACT_W] = { t, type == PKT_ALIGN ? 0 : 1, 0 };
    push_row(&tr_act, ACT_W, row);
}

// ================================================================ console
static sim_t sim;
static racket_track_t trk[2];
static racket_clock_t clk[2];
static bool is_controlled(int p) { return p == 0 && !both_auto; }
// The game's random numbers, which only the auto-player (P2) uses: two for
// each return, its pace then its aim. With aim_alt, a medium pace, and the
// aim alternately at P1's forehand (+x, their right) and backhand.
static float rand01(void)
{
    static int calls, side;
    if (n_paces && n_aims) {
        int c = calls++;
        return (float)(c % 2 == 0 ? paces[c / 2 % n_paces] : aims[c / 2 % n_aims]);
    }
    if (!P.aim_alt && !P.aim_side) return (float)urand();
    if (calls++ % 2 == 0) return 0.5f;
    if (P.aim_side) return P.aim_side == 1 ? 0.9f : 0.1f;
    float v = side ? 0.1f : 0.9f;   // x = -2.5 + 5 v: +2 m or -2 m
    side ^= 1;
    return v;
}

static swing_result_t last_result[2];
static int last_timing_ms[2];
static bool swung[2], last_from_racket[2];
static int last_racket_dps[2], last_face_deg[2];
static int n_balls;   // balls coming to P1, for the swing lists
static int n_side[2]; // ...forehands and backhands, with per_side

static void schedule_swing(double now)
{
    // A new ball takes the next entry of the lists; a re-plan of the same
    // ball (its contact moved) keeps its entry
    static double ball_hit_ms = -1;
    static int ball_i;
    int i;
    if (sim.last_hit_ms[1] == ball_hit_ms) {
        i = ball_i;
    } else {
        i = P.per_side ? n_side[sim.forehand[0] ? 0 : 1]++ : n_balls;
        n_balls++;
        ball_hit_ms = sim.last_hit_ms[1];
        ball_i = i;
    }
    double contact = sim.contact_at_ms[0];
    bool back = !sim.forehand[0];
    double timing = back && P.n_timing_b ? P.timing_b[i % P.n_timing_b] : P.timing[i % P.n_timing];
    double face = back && P.n_face_b ? P.face_b[i % P.n_face_b] : P.face[i % P.n_face];
    swing_t s = { true, contact + timing, P.sigma, P.peak[i % P.n_peak] * M_PI / 180,
                  sim.forehand[0] ? 1 : -1, face * M_PI / 180, contact };
    dq_t from = racket_at(now);
    double start = s.tp - swing_half(&s);
    if (start < now + 200) start = now + 200;   // too soon: the take-back is rushed
    q_rest = from;   // held until the take-back starts (not the startup pose: that jumped)
    sw = s;
    mv = (move_t){ true, now, start, from, swing_pose(&sw, s.tp - swing_half(&s)) };
    double row[SW_W] = { now, s.tp, P.peak[i % P.n_peak], face, s.s, contact };
    push_row(&tr_swing, SW_W, row);
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: emu <out_dir> [key=value ...]\n"); return 2; }
    const char *dir = argv[1];
    parse_args(argc, argv);
    rng ^= (unsigned long long)P.seed * 0x9E3779B97F4A7C15ull;
    srand(P.seed);

    R_FORE = dq_cols((dv_t){ 0, 0, 1 }, (dv_t){ 1, 0, 0 }, (dv_t){ 0, 1, 0 });
    R_BACK = dq_cols((dv_t){ 0, 0, 1 }, (dv_t){ -1, 0, 0 }, (dv_t){ 0, -1, 0 });
    // Aligning: the head pointed at the screen (+y), the face on edge to it
    R_POINT = dq_cols((dv_t){ 0, 0, 1 }, (dv_t){ 0, 1, 0 }, (dv_t){ -1, 0, 0 });
    quat_t m = RACKET_MOUNT_P1;
    MOUNT = (dq_t){ m.w, m.x, m.y, m.z };
    q_rest = R_POINT;
    // After the alignment, to a forehand take-back with the face square
    swing_t ready = { true, 0, P.sigma, P.peak[0] * M_PI / 180, 1, 0, 0 };
    mv = (move_t){ true, 2600, 4000, R_POINT, swing_pose(&ready, -swing_half(&ready)) };

    imu_filter_init(&filt);
    swing_detect_init(&det);
    initVGA();
    render_init();
    sim_init(&sim, is_controlled, rand01);
    racket_track_init(&trk[0], (quat_t)RACKET_MOUNT_P1);
    racket_track_init(&trk[1], (quat_t)RACKET_MOUNT_P2);

    char path[512];
    snprintf(path, sizeof(path), "%s/frames.z", dir);
    remove(path);
    FILE *fz = P.frames ? fopen(path, "wb") : NULL;
    if (P.frames && !fz) { perror(path); return 1; }
    static unsigned char frame[640 * 480 / 2], zout[640 * 480];
    buf_t frame_sizes = { 0 };

    const uint64_t step_us = (uint64_t)(DT_MS * 1000.0 + 0.5);
    uint64_t last_us = 0, acc_us = 0;
    double t_remote = 0;
    bool aligned_sent = false;
    double serve_at = -1, last_contact = -1;
    int n_frames = 0;
    for (int k = 0;; k++) {
        double fs = k * FRAME_US / 1000;   // this frame's start, ms
        if (fs > P.duration * 1000) break;
        uint64_t start = (uint64_t)llround(fs * 1000);

        // The remote, and the link, up to this frame
        for (; !both_auto && t_remote <= fs; t_remote += 1) {
            remote_tick(t_remote);
            link_run(t_remote);
        }
        if (!both_auto && !aligned_sent && fs >= 2000) { remote_button(PKT_ALIGN, fs); aligned_sent = true; }

        // What's arrived: inputs first, then poses (console.c's order)
        float frame_gyro[2] = { 0, 0 };
        for (int pass = 0; pass < 2; pass++) {
            for (int i = if_head; i != if_tail; i = (i + 1) % LINK_MAX) {
                msg_t *m2 = &inflight[i];
                if (m2->arrive > fs) continue;
                const tennis_pkt_t *pk = &m2->pkt;
                uint64_t rx_us = (uint64_t)llround(m2->arrive * 1000);
                if (pass == 0 && pk->type == PKT_SWING) {
                    int16_t age = SWING_AGE_MS(pk);
                    if (age < 0 || age > 500) age = 0;
                    uint64_t peak_us = rx_us - (uint64_t)age * 1000;
                    float age_ms = last_us > peak_us ? (last_us - peak_us) / 1000.0f : 0;
                    sim_on_swing(&sim, 0, pk->peak_dps, pk->aim_dps, age_ms);
                    double row[PKT_W] = { (double)pk->remote_ms - REMOTE_CLOCK_OFF_MS, m2->arrive, pk->peak_dps,
                                          pk->peak_mg, pk->aim_dps, age };
                    push_row(&tr_pkt, PKT_W, row);
                } else if (pass == 0 && pk->type == PKT_BUTTON) {
                    sim_on_button(&sim, 0);
                } else if (pass == 0 && pk->type == PKT_ALIGN) {
                    align_result_t a = racket_track_align(&trk[0]);
                    double row[ACT_W] = { m2->arrive, 2, a };
                    push_row(&tr_act, ACT_W, row);
                } else if (pass == 1 && pk->type == PKT_POSE) {
                    float q[4], max_gyro;
                    uint16_t flags;
                    pose_unpack(pk, q, &max_gyro, &flags);
                    racket_track_pose(&trk[0], (quat_t){ q[0], q[1], q[2], q[3] }, flags, max_gyro,
                                      (uint32_t)(rx_us / 1000));
                    if (max_gyro > frame_gyro[0]) frame_gyro[0] = max_gyro;
                    racket_sample_t rs;
                    bool ok = racket_stream_sample(&clk[0], &trk[0], flags, max_gyro, pk->remote_ms, rx_us,
                                                   sim.time_ms, last_us - acc_us, &rs);
                    if (ok) sim_on_racket(&sim, 0, &rs);
                    double row[POSE_W] = { m2->arrive, (double)pk->remote_ms - REMOTE_CLOCK_OFF_MS, flags, max_gyro,
                                           ok ? rs.t_ms : NAN, ok ? rs.face_deg : NAN };
                    push_row(&tr_pose, POSE_W, row);
                }
            }
        }
        while (if_head != if_tail && inflight[if_head].arrive <= fs) if_head = (if_head + 1) % LINK_MAX;
        for (int p = 0; p < 2; p++) racket_clock_creep(&clk[p], start - last_us);

        // The game
        acc_us += start - last_us;
        float dt_s = (start - last_us) / 1e6f;
        last_us = start;
        while (acc_us >= step_us) {
            sim_step(&sim);
            acc_us -= step_us;
            game_event_t ev[SIM_MAX_EVENTS];
            int n = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
            for (int i = 0; i < n; i++) {
                double row[EV_W] = { sim.time_ms, ev[i].type, ev[i].player, ev[i].result };
                push_row(&tr_ev, EV_W, row);
                if (ev[i].type == EV_SWING) {
                    int p = ev[i].player;
                    last_result[p] = ev[i].result;
                    last_timing_ms[p] = (int)lroundf(ev[i].timing_ms);
                    swung[p] = true;
                    last_from_racket[p] = ev[i].from_racket;
                    last_racket_dps[p] = (int)lroundf(ev[i].peak_dps);
                    last_face_deg[p] = isnan(ev[i].face_deg) ? HUD_NO_FACE : (int)lroundf(ev[i].face_deg);
                }
            }
        }

        // P1: a swing for each ball coming to them; serve when it's theirs
        bool in_swing = sw.on && fabs(fs - sw.tp) <= swing_half(&sw);
        if (!both_auto && sim.state == GS_RALLY && sim.has_plan[0] && sim.contact_at_ms[0] != last_contact && !in_swing) {
            last_contact = sim.contact_at_ms[0];
            schedule_swing(fs);
        }
        if (!both_auto && sim.state == GS_SERVE_WAIT && sim.server == 0) {
            if (serve_at < 0) serve_at = fs + (fs < 4500 ? 4500 - fs : 1000);
            if (fs >= serve_at) { remote_button(PKT_BUTTON, fs); serve_at = 1e18; }
        } else {
            serve_at = -1;
        }

        // Racket tracking and the drawing
        racket_override_t rk[2];
        for (int p = 0; p < 2; p++) {
            rk[p].speed_dps = frame_gyro[p] > 0 ? frame_gyro[p] : trk[p].max_gyro_dps;
            qvec_t d, n;
            rk[p].weight = racket_track_update(&trk[p], p, (uint32_t)(start / 1000), dt_s, &d, &n);
            rk[p].dir = (vec3_t){ d.x, d.y, d.z };
            rk[p].normal = (vec3_t){ n.x, n.y, n.z };
        }
        hud_status_t hud;
        memset(&hud, 0, sizeof(hud));
        hud.connected[0] = !both_auto;
        hud.link[0] = both_auto ? "auto" : "emulated";
        hud.link[1] = "auto";
        for (int p = 0; p < 2; p++) {
            hud.last_swing_dps[p] = last_racket_dps[p];
            hud.last_result[p] = last_result[p];
            hud.last_timing_ms[p] = last_timing_ms[p];
            hud.swung[p] = swung[p];
            hud.from_racket[p] = last_from_racket[p];
            hud.racket_dps[p] = last_racket_dps[p];
            hud.face_deg[p] = last_face_deg[p];
        }
        render_frame(&sim, &hud, rk, dt_s);
        bool keep = !P.frames || k % P.frame_every == 0;   // a frame row for the trace (and an image)
        if (P.frames && keep) {
            for (int y = 0; y < 480; y++)
                for (int x = 0; x < 640; x += 2)
                    frame[(y * 640 + x) / 2] = (unsigned char)((readPixel(x, y) & 15) << 4 | (readPixel(x + 1, y) & 15));
            // Each frame on its own, so the page can decode any one when it's shown
            uLongf zn = sizeof(zout);
            compress2(zout, &zn, frame, sizeof(frame), 6);
            fwrite(zout, 1, zn, fz);
            push(&frame_sizes, (double)zn);
        }
        if (keep) n_frames++;

        racket_pose_t rp;
        vec3_t head;
        float w;
        render_last_racket(0, &rp, &head, &w);
        vec3_t ball = sim_ball_drawn(&sim);
        float tracked_face;
        bool have_face = racket_track_face_deg(&trk[0], &tracked_face);
        double fr[FR_W] = { fs, sim.time_ms, ball.x, ball.y, ball.z, head.x, head.y, head.z, w,
                            sim.has_plan[0] ? sim.contact_at_ms[0] : NAN, sim.state, sim.last_hitter,
                            have_face ? tracked_face : NAN, face_of(racket_at(fs)) };
        if (keep) push_row(&tr_frame, FR_W, fr);

        // A new judgment of P1's swing: how far the drawn racket was from the ball as it turned around
        static double seen_judge = -1;
        const sim_judge_t *j = &sim.judge[0];
        // (a hit decided early is recorded when it's played)
        if (j->valid && j->at_ms != seen_judge && (j->result != SWING_HIT || !isnan(j->shot_ms))) {
            seen_judge = j->at_ms;
            // Where the drawn strings face (the face toward the net), deg right of it for P1 (facing +y)
            vec3_t nn = rp.normal;
            if (nn.y < 0) { nn.x = -nn.x; nn.y = -nn.y; }
            double drawn_face = atan2(nn.x, nn.y) * 180 / M_PI;
            bool hit = j->result == SWING_HIT;
            double dist = hit ? sqrt((head.x - j->ball.x) * (head.x - j->ball.x) + (head.y - j->ball.y) * (head.y - j->ball.y) +
                                     (head.z - j->ball.z) * (head.z - j->ball.z)) : NAN;
            double row[J_W] = { j->at_ms, j->moment_ms, j->contact_ms, j->result, j->from_racket, j->predicted,
                                j->timing_ms, j->speed_dps, j->face_deg, hit ? j->strength : NAN, j->right_deg,
                                hit ? j->face_term_deg : NAN, hit ? j->timing_term_deg : NAN, j->past_m,
                                j->land_x, j->land_y, dist, hit ? j->ball.x : NAN, hit ? j->ball.y : NAN,
                                hit ? j->ball.z : NAN, hit ? j->shot_ms : NAN,
                                hit ? drawn_face : NAN, hit ? atan2(sim.vel.x, sim.vel.y) * 180 / M_PI : NAN };
            push_row(&tr_judge, J_W, row);
        }
    }
    if (fz) fclose(fz);

    snprintf(path, sizeof(path), "%s/trace.json", dir);
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); return 1; }
    fprintf(f, "{\"frames\":%d,\"frame_ms\":%.4f,\n", n_frames, FRAME_US / 1000 * (P.frames ? P.frame_every : 1));
    fprintf(f, "\"params\":{\"duration\":%g,\"seed\":%d,\"sigma\":%g,\"radius\":%g,\"gyro_noise\":%g,"
               "\"accel_noise\":%g,\"drift\":%g,\"stuck_at\":%g,\"stuck_for\":%g,\"stuck_kind\":%d,\"link_retry\":%g,\"stream\":%d,"
               "\"aim_alt\":%d,\"per_side\":%d,",
            P.duration, P.seed, P.sigma, P.radius, P.gyro_noise, P.accel_noise, P.drift, P.stuck_at, P.stuck_for,
            P.stuck_kind, P.link_retry, P.stream, P.aim_alt, P.per_side);
    const char *ln[3] = { "timing", "peak", "face" };
    double *lv[3] = { P.timing, P.peak, P.face };
    int lc[3] = { P.n_timing, P.n_peak, P.n_face };
    for (int i = 0; i < 3; i++) {
        fprintf(f, "\"%s\":[", ln[i]);
        for (int k = 0; k < lc[i]; k++) { if (k) fputc(',', f); jnum(f, lv[i][k]); }
        fputs("],", f);
    }
    fprintf(f, "\"gyro_bias\":[%g,%g,%g],\"accel_err\":[%g,%g,%g]},\n", P.gyro_bias[0], P.gyro_bias[1],
            P.gyro_bias[2], P.accel_err[0], P.accel_err[1], P.accel_err[2]);
    fprintf(f, "\"consts\":{\"hit_min_dps\":%g,\"racket_fast_dps\":%g,\"hit_window_ms\":%g,\"volley_window_ms\":%g,"
               "\"window_center_ms\":%g,\"face_gain\":%g,\"face_max_deg\":%g,\"face_curve_k\":%g,\"timing_angle_deg\":%g,"
               "\"predict_ms\":%g,\"accel_start_g\":%g,\"accel_end_g\":%g,\"accel_fast_g\":%g,\"half_w_singles\":%g},\n",
            HIT_MIN_DPS, RACKET_FAST_DPS, HIT_WINDOW_MS, VOLLEY_HIT_WINDOW_MS, HIT_WINDOW_CENTER_MS, FACE_AIM_GAIN,
            FACE_MAX_DEG, FACE_CURVE_K, RACKET_TIMING_ANGLE_DEG, RACKET_PREDICT_MS, ACCEL_START_G, ACCEL_END_G, ACCEL_FAST_G,
            HALF_W_SINGLES);
    write_rows(f, "frame_sizes", "bytes", &frame_sizes, 1, false);
    write_rows(f, "imu", IMU_COLS, &tr_imu, IMU_W, false);
    write_rows(f, "poses", POSE_COLS, &tr_pose, POSE_W, false);
    write_rows(f, "packets", PKT_COLS, &tr_pkt, PKT_W, false);
    write_rows(f, "swings", SW_COLS, &tr_swing, SW_W, false);
    write_rows(f, "frame", FR_COLS, &tr_frame, FR_W, false);
    write_rows(f, "judges", J_COLS, &tr_judge, J_W, false);
    write_rows(f, "events", EV_COLS, &tr_ev, EV_W, false);
    write_rows(f, "actions", ACT_COLS, &tr_act, ACT_W, true);
    fputs("}\n", f);
    fclose(f);
    printf("emu: %d frames, %zu judgments, %zu swings -> %s\n", n_frames, tr_judge.n / J_W, tr_swing.n / SW_W, dir);
    return 0;
}
// ################### END AI-GENERATED CODE ###################
