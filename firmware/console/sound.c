/**
 * ECE 5730 Final Project: console sound effects through the MCP4822 DAC.
 * Based on the Lab 1 birdsong DDS (Hunter Adams' timer-interrupt DDS demo).
 *
 * HARDWARE CONNECTIONS
 *  - GPIO 5 ---> DAC CS
 *  - GPIO 6 ---> DAC SCK
 *  - GPIO 7 ---> DAC SDI (MOSI)
 *  - DAC VoutB ---> 3.5mm audio jack
 *  - GPIO 2 ---> ISR timing, for the oscilloscope
 *
 * RESOURCES USED
 *  - SPI0, timer alarm 0 (interrupt runs on the core that calls sound_init)
 */

/*
AI-GENERATED CODE LABELLING

Regions between the BEGIN/END AI-GENERATED CODE banners were written by
Claude Code (Anthropic, Claude Opus 5.5) on 2026-10-31 while setting up the
project skeleton.

Code OUTSIDE the banners is the Lab 1 DDS/DAC code: the DDS and DAC
parameters, the SPI pins, the alarm ISR structure and the alarm and SPI
setup, moved into this file.
*/

#include <stdio.h>
#include <math.h>
#include "pico/stdlib.h"
#include "hardware/irq.h"
#include "hardware/spi.h"
#include "hardware/timer.h"
#include "sound.h"

// Low-level alarm infrastructure we'll be using
#define ALARM_NUM 0
#define ALARM_IRQ timer_hardware_alarm_get_irq_num(timer_hw, ALARM_NUM)

// DDS parameters
#define two32 4294967296.0 // 2^32
#define Fs 50000
#define DELAY 20 // 1/Fs (in microseconds)

// SPI data
uint16_t DAC_data; // output value;

// DAC parameters
//  A-channel, 1x, active
#define DAC_config_chan_A 0b0011000000000000
// B-channel, 1x, active
#define DAC_config_chan_B 0b1011000000000000

// SPI configurations
#define PIN_MISO 4
#define PIN_CS 5
#define PIN_SCK 6
#define PIN_MOSI 7
#define SPI_PORT spi0

// GPIO for timing the ISR
#define ISR_GPIO 2

// DDS sine table
#define sine_table_size 256
volatile int sin_table[sine_table_size];

// ################## BEGIN AI-GENERATED CODE ##################
// Each effect is a frequency sweep (or noise) under a linear attack/decay
// envelope. Tune these by ear.
typedef struct {
    float f_start, f_end; // Hz, swept linearly over the effect
    float duration;       // seconds
    float attack;         // seconds of linear rise; the rest is linear decay
    int   noise;          // 1: white noise instead of the sine (f_* ignored)
    int   volume;         // 0-256
    int   priority;       // a higher-priority effect can't be cut off by a lower one
} sfx_def_t;

static const sfx_def_t sfx_defs[SFX_COUNT] = {
    [SFX_HIT]    = { 1200, 500, 0.06f, 0.002f, 0, 256, 2 },
    [SFX_BOUNCE] = {  350, 200, 0.05f, 0.002f, 0, 200, 1 },
    [SFX_NET]    = {  160,  90, 0.50f, 0.005f, 0, 256, 2 },
    [SFX_CHEER]  = {    0,   0, 1.80f, 0.300f, 1, 160, 3 },
};

// The same table converted to per-sample integer steps, so the ISR does no
// floating point
typedef struct {
    unsigned int incr_start;
    int incr_step;
    int samples, attack_samples;
    int env_up, env_down; // envelope steps, envelope is Q16 (65536 = full)
} sfx_run_t;
static sfx_run_t sfx_run[SFX_COUNT];

// Playback state, owned by the ISR
static volatile unsigned int phase_accum, phase_incr;
static int incr_step, samples_left, attack_left, env, env_up, env_down, noise, volume;
static volatile int playing_priority = -1; // -1 when silent
static unsigned int lfsr = 0x12345678;

// Set by sound_play(), picked up by the ISR at its next sample
static volatile int pending = -1;

static void start_effect(int id)
{
    const sfx_run_t *r = &sfx_run[id];
    phase_incr = r->incr_start;
    incr_step = r->incr_step;
    samples_left = r->samples;
    attack_left = r->attack_samples;
    env = 0;
    env_up = r->env_up;
    env_down = r->env_down;
    noise = sfx_defs[id].noise;
    volume = sfx_defs[id].volume;
    playing_priority = sfx_defs[id].priority;
}

void sound_play(sfx_t effect)
{
    if (effect >= SFX_COUNT) return;
    if (sfx_defs[effect].priority < playing_priority) return;
    pending = effect;
}
// ################### END AI-GENERATED CODE ###################

// Alarm ISR
static void alarm_irq(void)
{

	// Assert a GPIO when we enter the interrupt
	gpio_put(ISR_GPIO, 1);

	// Clear the alarm irq
	hw_clear_bits(&timer_hw->intr, 1u << ALARM_NUM);

	// Reset the alarm register
	timer_hw->alarm[ALARM_NUM] = timer_hw->timerawl + DELAY;

	// ################## BEGIN AI-GENERATED CODE ##################
	int id = pending;
	if (id >= 0) {
		pending = -1;
		start_effect(id);
	}

	if (samples_left > 0) {
		samples_left--;

		// DDS phase and sine table lookup, or a xorshift noise sample
		int s;
		if (noise) {
			lfsr ^= lfsr << 13;
			lfsr ^= lfsr >> 17;
			lfsr ^= lfsr << 5;
			s = (int)(lfsr & 0xfff) - 2048;
		} else {
			phase_accum += phase_incr;
			phase_incr += incr_step;
			s = sin_table[phase_accum >> 24];
		}

		// Linear attack, then linear decay to zero at the end of the effect
		if (attack_left > 0) {
			attack_left--;
			env += env_up;
			if (env > 65536) env = 65536;
		} else {
			env -= env_down;
			if (env < 0) env = 0;
		}

		// s is +/-2047, env>>4 is 0-4096, volume is 0-256
		s = (((s * (env >> 4)) >> 12) * volume) >> 8;
		DAC_data = (DAC_config_chan_B | ((s + 2048) & 0xfff));
		if (samples_left == 0) playing_priority = -1;
	} else {
		// Silent: hold the DAC at mid-scale
		DAC_data = (DAC_config_chan_B | 2048);
	}
	// ################### END AI-GENERATED CODE ###################

	// Perform an SPI transaction
	spi_write16_blocking(SPI_PORT, &DAC_data, 1);

	// De-assert the GPIO when we leave the interrupt
	gpio_put(ISR_GPIO, 0);
}

void sound_init(void)
{
	// Initialize SPI channel (channel, baud rate set to 20MHz)
	spi_init(SPI_PORT, 20000000);
	// Format (channel, data bits per transfer, polarity, phase, order)
	spi_set_format(SPI_PORT, 16, 0, 0, 0);

	// Map SPI signals to GPIO ports
	gpio_set_function(PIN_MISO, GPIO_FUNC_SPI);
	gpio_set_function(PIN_SCK, GPIO_FUNC_SPI);
	gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);
	gpio_set_function(PIN_CS, GPIO_FUNC_SPI);

	// Setup the ISR-timing GPIO
	gpio_init(ISR_GPIO);
	gpio_set_dir(ISR_GPIO, GPIO_OUT);
	gpio_put(ISR_GPIO, 0);

	// Build the sine table
	for (int ii = 0; ii < sine_table_size; ii++) {
		sin_table[ii] = (int)(2047 * sin((float)ii * 6.283 / (float)sine_table_size));
	}

	// ################## BEGIN AI-GENERATED CODE ##################
	// Convert the effect table to integer per-sample steps
	for (int i = 0; i < SFX_COUNT; i++) {
		const sfx_def_t *d = &sfx_defs[i];
		sfx_run_t *r = &sfx_run[i];
		r->samples = (int)(d->duration * Fs);
		r->attack_samples = (int)(d->attack * Fs);
		if (r->attack_samples < 1) r->attack_samples = 1;
		int decay_samples = r->samples - r->attack_samples;
		if (decay_samples < 1) decay_samples = 1;
		r->env_up = 65536 / r->attack_samples + 1;
		r->env_down = 65536 / decay_samples + 1;
		double incr_end = d->f_end * two32 / Fs;
		r->incr_start = (unsigned int)(d->f_start * two32 / Fs);
		r->incr_step = (int)((incr_end - (double)r->incr_start) / r->samples);
	}

	// Fail loudly if something else (e.g. the WiFi driver) already owns alarm 0
	hardware_alarm_claim(ALARM_NUM);
	// ################### END AI-GENERATED CODE ###################

	// Enable the interrupt for the alarm (we're using Alarm 0)
	hw_set_bits(&timer_hw->inte, 1u << ALARM_NUM);
	// Associate an interrupt handler with the ALARM_IRQ
	irq_set_exclusive_handler(ALARM_IRQ, alarm_irq);
	// Enable the alarm interrupt
	irq_set_enabled(ALARM_IRQ, true);
	// Write the lower 32 bits of the target time to the alarm register, arming it.
	timer_hw->alarm[ALARM_NUM] = timer_hw->timerawl + DELAY;
}
