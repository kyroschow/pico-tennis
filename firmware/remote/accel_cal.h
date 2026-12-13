/**
 * ECE 5730 Final Project: each remote's accelerometer calibration.
 *
 * The MPU6050's accelerometer has a zero offset and a scale error per axis
 * (P1's read 1.175 g lying still, almost all of it on Z). remote.c corrects
 * every sample before the orientation filter and the swing detector:
 *
 *   a = (raw - offset) * scale     (g, board axes)
 *
 * The IMU dashboard stream ($I lines) stays raw, so this can be measured
 * again: plug the remote in and run
 *   python3 tools/accel_cal.py /dev/cu.usbmodemXXXX
 * then hold the racket still in each of six orientations (each board axis up,
 * then down). It prints the lines to paste here.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-12-09.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef ACCEL_CAL_H
#define ACCEL_CAL_H

// { x, y, z } per player
// P1, measured 2026-12-09 (six poses; earlier still readings from 0.878 to
// 1.175 g come out at 0.994-1.002 g)
#define ACCEL_OFFSET_P1 { 0.0609f, -0.0237f, -0.1549f }
#define ACCEL_SCALE_P1  { 1.0026f, 1.0040f, 0.9727f }
// P2: not measured yet (no correction)
#define ACCEL_OFFSET_P2 { 0.0f, 0.0f, 0.0f }
#define ACCEL_SCALE_P2  { 1.0f, 1.0f, 1.0f }

#endif
// ################### END AI-GENERATED CODE ###################
