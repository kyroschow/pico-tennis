/**
 * ECE 5730 Final Project: how each remote's board sits in its racket handle.
 *
 * Racket frame: x across the face, y along the handle toward the head, z out
 * of the FRONT face (mark it with tape; a forehand hits with the front). Each
 * entry is the quaternion that turns racket axes into board axes. Identity
 * means the board's y points toward the head and its z out of the front face.
 *
 * To measure one: plug the remote into the laptop and run
 *   python3 tools/mount_cal.py /dev/cu.usbmodemXXXX
 * It asks for two still poses (head up; lying front face up) and prints the
 * line to paste here. Redo it whenever a board is remounted.
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-19.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef RACKET_MOUNT_H
#define RACKET_MOUNT_H

// { w, x, y, z } per player (index 0 = player 1)
#define RACKET_MOUNT_P1 { 1.0f, 0.0f, 0.0f, 0.0f }
#define RACKET_MOUNT_P2 { 1.0f, 0.0f, 0.0f, 0.0f }

#endif
// ################### END AI-GENERATED CODE ###################
