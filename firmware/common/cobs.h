/**
 * ECE 5730 Final Project: COBS framing and CRC-16 for the console <-> web
 * page link (see web_proto.h).
 */

/*
AI-GENERATED CODE LABELLING

This whole file was written by Claude Code (Anthropic, Claude Opus 5.5) on
2026-11-12, following PLAN.md.
*/

// ################## BEGIN AI-GENERATED CODE ##################
#ifndef COBS_H
#define COBS_H

#include <stdint.h>
#include <stddef.h>

// Encode len bytes (len <= 254). Writes len + 1 bytes, none of them zero; the
// caller appends the 0x00 delimiter. Returns the encoded length.
size_t cobs_encode(const uint8_t *in, size_t len, uint8_t *out);

// Decode len bytes (without the delimiter) into out, which must hold len
// bytes. Returns the decoded length, or 0 if the input is malformed (no valid
// envelope is shorter than 4 bytes, so 0 is never a valid result).
size_t cobs_decode(const uint8_t *in, size_t len, uint8_t *out);

// CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, no final XOR.
// crc16_ccitt("123456789", 9) == 0x29B1
uint16_t crc16_ccitt(const uint8_t *p, size_t n);

#endif
// ################### END AI-GENERATED CODE ###################
