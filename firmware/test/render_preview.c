/**
 * ECE 5730 Final Project: renders console frames on the laptop, to check the
 * drawing (render.c) without a VGA monitor. Plays a seeded auto rally with
 * the real game and the real VGA drawing code (vga16_graphics_v3.c, built
 * against the stand-in headers in host_vga/), and writes chosen frames as PPM
 * images.
 *
 *   firmware/test/run.sh preview <out_dir>
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#include <stdio.h>
#include <stdlib.h>
#include "VGA/vga16_graphics_v3.h"
#include "render.h"
#include "sim.h"

static unsigned int seed = 7;
static float mulberry32(void)
{
    seed += 0x6d2b79f5u;
    unsigned int t = seed;
    t = (t ^ (t >> 15)) * (1u | t);
    t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
    return (float)((t ^ (t >> 14)) / 4294967296.0);
}

static bool controlled = false;
static int controlled_p = 0;
static bool is_controlled(int p) { return controlled && p == controlled_p; }

// The 4-bit color is R, B, G-hi, G-lo (GPIO 21..18)
static void write_ppm(const char *dir, int n)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/frame_%04d.ppm", dir, n);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "P6\n640 480\n255\n");
    for (int y = 0; y < 480; y++) for (int x = 0; x < 640; x++) {
        int c = readPixel(x, y);
        unsigned char rgb[3] = { (c & 8) ? 255 : 0, (unsigned char)((c & 3) * 85), (c & 4) ? 255 : 0 };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    initVGA();
    render_init();
    static sim_t sim;
    sim_init(&sim, is_controlled, mulberry32);
    hud_status_t hud = { .link = { "connected", "searching" } };
    // Frames to keep: waiting to serve, the serve in flight, rally shots
    // from both ends, and a point won
    const int keep[] = { 40, 100, 124, 200, 218, 265, 330, 400, 700, 0 };
    int k = 0;
    game_event_t ev[SIM_MAX_EVENTS];
    for (int i = 1; i <= 2400 && keep[k]; i++) {
        sim_step(&sim);
        int n = sim_take_events(&sim, ev, SIM_MAX_EVENTS);
        render_frame(&sim, &hud, NULL, 1.0f / 60);
        if (i == keep[k]) { write_ppm(dir, i); k++; }
    }
    // A point: player 2 has a remote but never swings, so P1's serve wins it
    seed = 3;
    controlled_p = 1;
    controlled = true;
    hud.connected[1] = true;
    sim_init(&sim, is_controlled, mulberry32);
    for (int i = 1; i <= 600; i++) {
        sim_step(&sim);
        sim.n_events = 0;
        render_frame(&sim, &hud, NULL, 1.0f / 60);
        if (sim.state == GS_POINT_OVER && sim.state_time_ms + 500 <= sim.time_ms) { write_ppm(dir, 9000 + i); break; }
    }
    // A remote-controlled server waiting to serve (the HUD prompt)
    controlled_p = 0;
    hud.connected[1] = false;
    controlled = true;
    hud.connected[0] = true;
    hud.last_swing_dps[0] = 1236;
    hud.last_swing_mg[0] = 6450;
    hud.swung[0] = true;
    hud.last_result[0] = SWING_LATE;
    hud.last_timing_ms[0] = 180;
    // P2's last swing judged from the racket stream
    hud.swung[1] = true;
    hud.from_racket[1] = true;
    hud.racket_dps[1] = 1180;
    hud.last_result[1] = SWING_HIT;
    hud.last_timing_ms[1] = -12;
    hud.face_deg[1] = 8;
    sim_init(&sim, is_controlled, mulberry32);
    for (int i = 0; i < 90; i++) { sim_step(&sim); sim.n_events = 0; render_frame(&sim, &hud, NULL, 1.0f / 60); }
    write_ppm(dir, 9999);
    // Racket tracking: P1's racket held up and toward the net, face to the
    // left; P2's pointing to their right with the face up
    racket_override_t held[2] = {
        { 1, { 0, 0.7f, 0.714f }, { -1, 0, 0 } },
        { 1, { -1, 0, 0 }, { 0, 0, 1 } },
    };
    for (int i = 0; i < 20; i++) render_frame(&sim, &hud, held, 1.0f / 60);
    write_ppm(dir, 9998);
    return 0;
}
// ################### END AI-GENERATED CODE ###################
