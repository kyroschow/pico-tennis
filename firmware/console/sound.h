/**
 * ECE 5730 Final Project: console sound effects through the MCP4822 DAC.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-10-31 while setting up the project skeleton.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef SOUND_H
#define SOUND_H

// One entry per effect in sound.c's effect table
typedef enum {
    SFX_HIT,     // racket hits the ball
    SFX_BOUNCE,  // ball bounces on the court
    SFX_NET,     // ball hits the net ("boing")
    SFX_CHEER,   // crowd noise when a point is won
    SFX_COUNT
} sfx_t;

// Set up the SPI DAC and start the DDS timer interrupt on the calling core
void sound_init(void);

// Start an effect. Safe from either core or an ISR. An effect with lower
// priority than the one playing is ignored.
void sound_play(sfx_t effect);

#endif
// ################### END AI-GENERATED CODE ###################
