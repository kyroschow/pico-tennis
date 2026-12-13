/**
 * ECE 5730 Final Project: a remote's poses as racket samples for the game
 * (sim_on_racket): each pose timed on the console's clock and the game's,
 * with the racket's turn rate and where its strings face.
 *
 * Plain C, no SDK: used by the console's frame loop (console.c) and by the
 * laptop emulator (firmware/test/emu.c).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-12-09, moving the pose timing out of console.c's frame loop unchanged.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef RACKET_STREAM_H
#define RACKET_STREAM_H

#include <stdbool.h>
#include <stdint.h>
#include "racket_track.h"
#include "sim.h"

// A remote's clock against this one: this clock minus the remote's, at the
// fastest delivery seen (us)
typedef struct {
    int64_t off_us;
    bool    ok;
} racket_clock_t;

// The time on this clock (us) of a pose's IMU sample: the remote's clock plus
// the offset of the fastest delivery. A jump of over a second is a restarted
// remote: start over.
int64_t racket_clock_time_us(racket_clock_t *c, uint32_t remote_ms, uint64_t rx_us);
// Once a frame: the offset creeps up 1 ms a second (the fastest delivery
// pulls it back down), so it follows clocks that drift apart
void racket_clock_creep(racket_clock_t *c, uint64_t elapsed_us);
// A pose (already given to the tracker t) as a racket sample, or false if its
// remote's data isn't usable (no gyro bias yet, or the IMU is down). The
// game's clock reads game_ms at this clock's game_us.
bool racket_stream_sample(racket_clock_t *c, const racket_track_t *t, uint16_t flags, float max_gyro_dps,
                          uint32_t remote_ms, uint64_t rx_us, double game_ms, uint64_t game_us,
                          racket_sample_t *out);

#endif
// ################### END AI-GENERATED CODE ###################
